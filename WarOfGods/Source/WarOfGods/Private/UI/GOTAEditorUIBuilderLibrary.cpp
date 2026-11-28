// White Tiger Studios 2024

#include "UI/GOTAEditorUIBuilderLibrary.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ContentWidget.h"
#include "Components/PanelWidget.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"
#include "EdGraphUtilities.h"
#include "Misc/FileHelper.h"
#include "Engine/Blueprint.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EdGraph/EdGraph.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "EdGraph/EdGraphNode.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Builders/CubeBuilder.h"
#include "GameFramework/Volume.h"
#include "Components/BrushComponent.h"
#include "NavMesh/RecastNavMesh.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_MacroInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogGOTAEditorUI, Log, All);

bool UGOTAEditorUIBuilderLibrary::ResetWidgetTree(UObject* WidgetBlueprint)
{
	UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(WidgetBlueprint);
	if (!WBP || !WBP->WidgetTree)
	{
		return false;
	}
	WBP->Modify();
	TArray<UWidget*> All;
	WBP->WidgetTree->GetAllWidgets(All);
	for (UWidget* Widget : All)
	{
		// Rename out of the way so names can be reused by the rebuild.
		Widget->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
	}
	WBP->WidgetTree->RootWidget = nullptr;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WBP);
	return true;
}

UWidget* UGOTAEditorUIBuilderLibrary::FindWidget(UObject* WidgetBlueprint, FName WidgetName)
{
	const UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(WidgetBlueprint);
	return (WBP && WBP->WidgetTree) ? WBP->WidgetTree->FindWidget(WidgetName) : nullptr;
}

UWidget* UGOTAEditorUIBuilderLibrary::AddWidget(UObject* WidgetBlueprint, UClass* WidgetClass, FName WidgetName, FName ParentName)
{
	UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(WidgetBlueprint);
	if (!WBP || !WBP->WidgetTree || !WidgetClass || !WidgetClass->IsChildOf(UWidget::StaticClass()))
	{
		UE_LOG(LogGOTAEditorUI, Error, TEXT("AddWidget: invalid args (%s, %s)"), *GetNameSafe(WidgetBlueprint), *GetNameSafe(WidgetClass));
		return nullptr;
	}
	if (WBP->WidgetTree->FindWidget(WidgetName))
	{
		UE_LOG(LogGOTAEditorUI, Error, TEXT("AddWidget: duplicate name %s in %s"), *WidgetName.ToString(), *WBP->GetName());
		return nullptr;
	}

	UWidget* Widget = WBP->WidgetTree->ConstructWidget<UWidget>(WidgetClass, WidgetName);
	if (!Widget)
	{
		return nullptr;
	}
	Widget->bIsVariable = true;
	Widget->SetFlags(RF_Transactional);

	if (ParentName.IsNone())
	{
		WBP->WidgetTree->RootWidget = Widget;
		return Widget;
	}

	UWidget* Parent = WBP->WidgetTree->FindWidget(ParentName);
	if (UPanelWidget* Panel = Cast<UPanelWidget>(Parent))
	{
		if (!Panel->CanAddMoreChildren())
		{
			UE_LOG(LogGOTAEditorUI, Error, TEXT("AddWidget: %s cannot take more children"), *ParentName.ToString());
			return nullptr;
		}
		Panel->AddChild(Widget);
		return Widget;
	}
	UE_LOG(LogGOTAEditorUI, Error, TEXT("AddWidget: parent %s is not a panel"), *ParentName.ToString());
	return nullptr;
}

bool UGOTAEditorUIBuilderLibrary::CompileWidgetBlueprint(UObject* WidgetBlueprint)
{
	UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(WidgetBlueprint);
	if (!WBP)
	{
		return false;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WBP);
	FKismetEditorUtilities::CompileBlueprint(WBP);
	const bool bOk = WBP->Status != BS_Error;
	UE_LOG(LogGOTAEditorUI, Log, TEXT("Compiled %s: %s"), *WBP->GetName(), bOk ? TEXT("OK") : TEXT("ERROR"));
	return bOk;
}

int32 UGOTAEditorUIBuilderLibrary::ClearLevelScriptGraphs(UObject* WorldObject)
{
	UWorld* World = Cast<UWorld>(WorldObject);
	ULevel* Level = World ? World->PersistentLevel.Get() : nullptr;
	ULevelScriptBlueprint* Script = Level ? Level->GetLevelScriptBlueprint(true) : nullptr;
	if (!Script)
	{
		return 0;
	}
	Script->Modify();
	int32 Removed = 0;
	for (UEdGraph* Graph : Script->UbergraphPages)
	{
		if (!Graph)
		{
			continue;
		}
		const TArray<UEdGraphNode*> Nodes = Graph->Nodes;
		for (UEdGraphNode* Node : Nodes)
		{
			if (!Node)
			{
				continue;
			}
			UE_LOG(LogGOTAEditorUI, Log, TEXT("Level script node removed: %s"), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
			FBlueprintEditorUtils::RemoveNode(Script, Node, true);
			++Removed;
		}
	}
	FKismetEditorUtilities::CompileBlueprint(Script);
	Level->MarkPackageDirty();
	return Removed;
}

int32 UGOTAEditorUIBuilderLibrary::ExportBlueprintGraphs(UObject* BlueprintObject, const FString& OutDir)
{
	UBlueprint* BP = Cast<UBlueprint>(BlueprintObject);
	if (!BP)
	{
		return 0;
	}
	TArray<UEdGraph*> Graphs;
	BP->GetAllGraphs(Graphs);
	int32 Written = 0;
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph)
		{
			continue;
		}
		TSet<UObject*> Nodes;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			Nodes.Add(Node);
		}
		FString Text;
		FEdGraphUtilities::ExportNodesToText(Nodes, Text);
		const FString File = OutDir / FString::Printf(TEXT("%s__%s.txt"), *BP->GetName(), *Graph->GetName());
		if (FFileHelper::SaveStringToFile(Text, *File))
		{
			++Written;
		}
	}
	return Written;
}

UFont* UGOTAEditorUIBuilderLibrary::CreateCompositeFont(const FString& PackagePath, const FString& AssetName, const TMap<FName, UFontFace*>& Typefaces)
{
	const FString PackageName = PackagePath / AssetName;
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return nullptr;
	}
	UFont* Font = FindObject<UFont>(Package, *AssetName);
	if (!Font)
	{
		Font = NewObject<UFont>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Font);
	}
	Font->Modify();
	Font->FontCacheType = EFontCacheType::Runtime;
	FCompositeFont& Composite = Font->GetMutableInternalCompositeFont();
	Composite.DefaultTypeface.Fonts.Reset();
	for (const TPair<FName, UFontFace*>& Pair : Typefaces)
	{
		if (Pair.Value)
		{
			FTypefaceEntry& Entry = Composite.DefaultTypeface.Fonts.Emplace_GetRef(Pair.Key);
			Entry.Font = FFontData(Pair.Value);
		}
	}
	Font->PostEditChange();
	Package->MarkPackageDirty();
	return Font;
}
#endif

#if WITH_EDITOR
int32 UGOTAEditorUIBuilderLibrary::MakeServerEventsReliable(UObject* InBlueprint, const FString& Prefix)
{
	UBlueprint* Blueprint = Cast<UBlueprint>(InBlueprint);
	if (!Blueprint)
	{
		return -1;
	}
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	int32 Changed = 0;
	for (UEdGraph* Graph : Graphs)
	{
		TArray<UK2Node_CustomEvent*> Events;
		Graph->GetNodesOfClass(Events);
		for (UK2Node_CustomEvent* Event : Events)
		{
			if (Event && Event->CustomFunctionName.ToString().StartsWith(Prefix) && (Event->FunctionFlags & FUNC_NetServer)
				&& !(Event->FunctionFlags & FUNC_NetReliable))
			{
				Event->Modify();
				Event->FunctionFlags |= FUNC_NetReliable;
				UE_LOG(LogTemp, Log, TEXT("MakeServerEventsReliable %s: %s -> Reliable"), *GetNameSafe(Blueprint), *Event->CustomFunctionName.ToString());
				++Changed;
			}
		}
	}
	if (Changed > 0)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
	return Changed;
}

int32 UGOTAEditorUIBuilderLibrary::RemoveDeadFunctionCalls(UBlueprint* Blueprint, FName FunctionName)
{
	if (!Blueprint)
	{
		return -1;
	}
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	int32 Removed = 0;
	for (UEdGraph* Graph : Graphs)
	{
		TArray<UK2Node_CallFunction*> Calls;
		Graph->GetNodesOfClass(Calls);
		for (UK2Node_CallFunction* Call : Calls)
		{
			// Only calls that name this function AND no longer resolve to a real function.
			if (Call && Call->FunctionReference.GetMemberName() == FunctionName && !Call->GetTargetFunction())
			{
				FBlueprintEditorUtils::RemoveNode(Blueprint, Call, true);
				++Removed;
			}
		}
	}
	if (Removed > 0)
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		UPackage* Package = Blueprint->GetOutermost();
		Package->MarkPackageDirty();
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Package, Blueprint, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	}
	UE_LOG(LogTemp, Log, TEXT("RemoveDeadFunctionCalls %s %s: removed %d"), *GetNameSafe(Blueprint), *FunctionName.ToString(), Removed);
	return Removed;
}

int32 UGOTAEditorUIBuilderLibrary::InsertCallAfterMacro(UBlueprint* Blueprint, FName EventName, FName MacroPin, UClass* FunctionClass, FName FunctionName)
{
	UFunction* Function = FunctionClass ? FunctionClass->FindFunctionByName(FunctionName) : nullptr;
	if (!Blueprint || !Function)
	{
		UE_LOG(LogTemp, Warning, TEXT("InsertCallAfterMacro: missing blueprint or function %s"), *FunctionName.ToString());
		return -1;
	}
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	for (UEdGraph* Graph : Graphs)
	{
		TArray<UK2Node_CustomEvent*> Events;
		Graph->GetNodesOfClass(Events);
		for (UK2Node_CustomEvent* Event : Events)
		{
			if (!Event || Event->CustomFunctionName != EventName)
			{
				continue;
			}
			UEdGraphPin* EventThen = Event->FindPin(UEdGraphSchema_K2::PN_Then);
			UK2Node_MacroInstance* Macro = EventThen && EventThen->LinkedTo.Num() == 1 ? Cast<UK2Node_MacroInstance>(EventThen->LinkedTo[0]->GetOwningNode()) : nullptr;
			UEdGraphPin* Out = Macro ? Macro->FindPin(MacroPin, EGPD_Output) : nullptr;
			if (!Out)
			{
				UE_LOG(LogTemp, Warning, TEXT("InsertCallAfterMacro: %s does not start with a macro that has output %s"), *EventName.ToString(), *MacroPin.ToString());
				return -2;
			}
			// Already inserted?
			if (Out->LinkedTo.Num() == 1)
			{
				if (const UK2Node_CallFunction* Existing = Cast<UK2Node_CallFunction>(Out->LinkedTo[0]->GetOwningNode());
					Existing && Existing->FunctionReference.GetMemberName() == FunctionName)
				{
					UE_LOG(LogTemp, Log, TEXT("InsertCallAfterMacro %s: %s already follows the macro"), *EventName.ToString(), *FunctionName.ToString());
					return 0;
				}
			}
			const TArray<UEdGraphPin*> Previous = Out->LinkedTo;
			Graph->Modify();
			UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(Graph);
			Call->CreateNewGuid();
			Call->SetFromFunction(Function);
			Call->NodePosX = Macro->NodePosX + 260;
			Call->NodePosY = Macro->NodePosY + 160;
			Graph->AddNode(Call, false, false);
			Call->PostPlacedNewNode();
			Call->AllocateDefaultPins();
			UEdGraphPin* CallExec = Call->GetExecPin();
			UEdGraphPin* CallThen = Call->GetThenPin();
			Out->BreakAllPinLinks();
			Out->MakeLinkTo(CallExec);
			for (UEdGraphPin* Next : Previous)
			{
				CallThen->MakeLinkTo(Next);
			}
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			UE_LOG(LogTemp, Log, TEXT("InsertCallAfterMacro %s: %s inserted after %s.%s (then %d node(s))"), *EventName.ToString(), *FunctionName.ToString(),
				*Macro->GetNodeTitle(ENodeTitleType::ListView).ToString(), *MacroPin.ToString(), Previous.Num());
			return 1;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("InsertCallAfterMacro: event %s not found"), *EventName.ToString());
	return -3;
}

UAnimMontage* UGOTAEditorUIBuilderLibrary::BuildCosmeticMontage(UAnimSequenceBase* Source, const FString& PackagePath, const FString& AssetName, FName SlotName,
	FName SlotGroup, float Length, float BlendIn, float BlendOut)
{
	USkeleton* Skeleton = Source ? Source->GetSkeleton() : nullptr;
	if (!Skeleton || Length <= 0.f)
	{
		return nullptr;
	}
	// The slot in a group of its own: a montage only stops montages of its own group.
	if (Skeleton->GetSlotGroupName(SlotName) != SlotGroup)
	{
		Skeleton->Modify();
		Skeleton->AddSlotGroupName(SlotGroup);
		Skeleton->SetSlotGroupName(SlotName, SlotGroup);
		UPackage* SkelPackage = Skeleton->GetOutermost();
		SkelPackage->MarkPackageDirty();
		FSavePackageArgs SkelArgs;
		SkelArgs.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(SkelPackage, Skeleton, *FPackageName::LongPackageNameToFilename(SkelPackage->GetName(), FPackageName::GetAssetPackageExtension()), SkelArgs);
	}
	const FString LongName = PackagePath / AssetName;
	UPackage* Package = CreatePackage(*LongName);
	UAnimMontage* Montage = FindObject<UAnimMontage>(Package, *AssetName);
	const bool bNew = Montage == nullptr;
	if (bNew)
	{
		Montage = NewObject<UAnimMontage>(Package, *AssetName, RF_Public | RF_Standalone);
	}
	Montage->Modify();
	Montage->SetSkeleton(Skeleton);
	const float SegmentLength = FMath::Min(Length, Source->GetPlayLength());
	Montage->SlotAnimTracks.Reset();
	FSlotAnimationTrack& Track = Montage->SlotAnimTracks.AddDefaulted_GetRef();
	Track.SlotName = SlotName;
	FAnimSegment Segment;
	Segment.SetAnimReference(Source, true);
	Segment.AnimStartTime = 0.f;
	Segment.AnimEndTime = SegmentLength;
	Segment.AnimPlayRate = 1.f;
	Segment.StartPos = 0.f;
	Segment.LoopingCount = 1;
	Track.AnimTrack.AnimSegments.Add(Segment);
	Montage->CompositeSections.Reset();
	FCompositeSection Section;
	Section.SectionName = TEXT("Default");
	Section.SetTime(0.f);
	Montage->CompositeSections.Add(Section);
	Montage->SetCompositeLength(SegmentLength);
	Montage->BlendIn.SetBlendTime(BlendIn);
	Montage->BlendOut.SetBlendTime(BlendOut);
	Montage->bEnableAutoBlendOut = true;
	Montage->PostEditChange();
	if (bNew)
	{
		FAssetRegistryModule::AssetCreated(Montage);
	}
	Package->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, Montage, *FPackageName::LongPackageNameToFilename(LongName, FPackageName::GetAssetPackageExtension()), Args);
	UE_LOG(LogTemp, Log, TEXT("BuildCosmeticMontage %s: %.2fs of %s, slot %s in group %s (blend %.2f/%.2f)"), *LongName, SegmentLength, *Source->GetName(),
		*SlotName.ToString(), *Skeleton->GetSlotGroupName(SlotName).ToString(), BlendIn, BlendOut);
	return Montage;
}

bool UGOTAEditorUIBuilderLibrary::BuildEditorNavigation()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return false;
	}
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!NavSys)
	{
		// A freshly created level has no navigation system until something requests one.
		FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
		NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	}
	if (!NavSys)
	{
		UE_LOG(LogTemp, Warning, TEXT("BuildEditorNavigation: no navigation system"));
		return false;
	}
	// Unattended editors keep navigation build locks; release them for an explicit build.
	NavSys->RemoveNavigationBuildLock(0xFF, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
	NavSys->ReleaseInitialBuildingLock();
	NavSys->Build();
	int32 Tiles = 0;
	for (TActorIterator<ARecastNavMesh> It(World); It; ++It)
	{
		Tiles += It->GetNavMeshTilesCount();
	}
	UE_LOG(LogTemp, Log, TEXT("BuildEditorNavigation: %d navmesh tiles"), Tiles);
	return Tiles > 0;
}
#endif

#if WITH_EDITOR
AActor* UGOTAEditorUIBuilderLibrary::SpawnBoxVolume(TSubclassOf<AActor> VolumeClass, FVector Center, FVector Size, FRotator Rotation, FString Label)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || !VolumeClass || !VolumeClass->IsChildOf(AVolume::StaticClass()))
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVolume* Volume = World->SpawnActor<AVolume>(VolumeClass, Center, Rotation, Params);
	if (!Volume)
	{
		return nullptr;
	}
	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	Builder->X = Size.X;
	Builder->Y = Size.Y;
	Builder->Z = Size.Z;
	Builder->Build(World, Volume);
	Volume->GetBrushComponent()->RequestUpdateBrushCollision();
	Volume->PostEditChange();
	if (!Label.IsEmpty())
	{
		Volume->SetActorLabel(Label);
	}
	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		NavSys->OnNavigationBoundsUpdated(Cast<ANavMeshBoundsVolume>(Volume));
	}
	return Volume;
}
#endif
