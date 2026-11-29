// White Tiger Studios 2024
//
// Editor-only, one-off and idempotent: the author-approved (2026-11-29) Blueprint-to-C++ report of a blocked hit's
// damage. In BPC_DamageSystem::TakeDamage, on the BlockDamage branch only, set a new float variable
// GOTA_LastBlockedDamage from the incoming S_DamageInfo amount immediately before "Call On Blocked", so the C++ block
// handler (UGOTADuelFighterComponent::HandleBlocked) can read the real, unmitigated damage. Nothing else in the graph
// changes: the delegate's signature, block, parry and animation timing are untouched.
//
// gota.Dev.PatchBlockedDamage [apply]: without "apply", logs what it would do and changes nothing.

#if WITH_EDITOR

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "FileHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogGOTABPPatch, Log, All);

namespace GOTABlueprintPatch
{
	static const FName VarName(TEXT("GOTA_LastBlockedDamage"));

	static FString PinList(const UEdGraphNode* Node, EEdGraphPinDirection Dir)
	{
		FString S;
		for (const UEdGraphPin* P : Node->Pins)
		{
			if (P && P->Direction == Dir)
			{
				S += FString::Printf(TEXT(" %s:%s"), *P->PinName.ToString(), *P->PinType.PinCategory.ToString());
			}
		}
		return S;
	}

	static void Patch(const TArray<FString>& Args)
	{
		const bool bApply = Args.Num() > 0 && Args[0].Equals(TEXT("apply"), ESearchCase::IgnoreCase);
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, TEXT("/Game/DamageSystem/BPC_DamageSystem.BPC_DamageSystem"));
		if (!BP)
		{
			UE_LOG(LogGOTABPPatch, Error, TEXT("PATCH no BPC_DamageSystem"));
			return;
		}
		UEdGraph* Graph = nullptr;
		for (UEdGraph* G : BP->FunctionGraphs)
		{
			if (G && G->GetFName() == TEXT("TakeDamage"))
			{
				Graph = G;
			}
		}
		UK2Node_CallDelegate* CallBlocked = nullptr;
		UK2Node_BreakStruct* Break = nullptr;
		UK2Node_VariableSet* Existing = nullptr;
		for (UEdGraphNode* N : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
		{
			if (UK2Node_CallDelegate* D = Cast<UK2Node_CallDelegate>(N); D && D->GetPropertyName() == TEXT("OnBlocked"))
			{
				CallBlocked = D;
			}
			if (UK2Node_BreakStruct* B = Cast<UK2Node_BreakStruct>(N); B && B->StructType && B->StructType->GetName().Contains(TEXT("DamageInfo")))
			{
				Break = B;
			}
			if (UK2Node_VariableSet* V = Cast<UK2Node_VariableSet>(N); V && V->GetVarName() == VarName)
			{
				Existing = V;
			}
		}
		if (!Graph || !CallBlocked || !Break)
		{
			UE_LOG(LogGOTABPPatch, Error, TEXT("PATCH graph=%d call-on-blocked=%d break=%d: not patched"), Graph != nullptr, CallBlocked != nullptr, Break != nullptr);
			return;
		}
		UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH break %s outputs:%s"), *Break->StructType->GetName(), *PinList(Break, EGPD_Output));
		UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH call-on-blocked inputs:%s"), *PinList(CallBlocked, EGPD_Input));
		// The damage amount: a numeric output of the break whose name starts with Amount or Damage.
		UEdGraphPin* Amount = nullptr;
		for (UEdGraphPin* P : Break->Pins)
		{
			const FString Name = P ? P->PinName.ToString() : FString();
			if (P && P->Direction == EGPD_Output && (Name.StartsWith(TEXT("Amount")) || Name.StartsWith(TEXT("Damage_")) || Name.Equals(TEXT("Damage")))
				&& (P->PinType.PinCategory == UEdGraphSchema_K2::PC_Real || P->PinType.PinCategory == UEdGraphSchema_K2::PC_Float
					|| P->PinType.PinCategory == UEdGraphSchema_K2::PC_Int))
			{
				Amount = P;
			}
		}
		UEdGraphPin* CallExec = CallBlocked->GetExecPin();
		UEdGraphPin* Source = (CallExec && CallExec->LinkedTo.Num() == 1) ? CallExec->LinkedTo[0] : nullptr;
		UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH amount pin=%s (%s), call-on-blocked fed by %s.%s, variable exists=%d, set node exists=%d"),
			Amount ? *Amount->PinName.ToString() : TEXT("NONE"), Amount ? *Amount->PinType.PinCategory.ToString() : TEXT("-"),
			Source ? *Source->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).ToString() : TEXT("?"), Source ? *Source->PinName.ToString() : TEXT("?"),
			FBlueprintEditorUtils::FindNewVariableIndex(BP, VarName) != INDEX_NONE, Existing != nullptr);
		if (Existing)
		{
			UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH already applied: nothing to do"));
			return;
		}
		if (!Amount || !Source)
		{
			UE_LOG(LogGOTABPPatch, Error, TEXT("PATCH cannot place the set node safely: not patched"));
			return;
		}
		if (!bApply)
		{
			UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH dry run: would add float %s (default -1) and set it from %s before Call On Blocked"), *VarName.ToString(), *Amount->PinName.ToString());
			return;
		}

		// 1. The variable: a plain float, default -1 ("no blocked hit reported"), not replicated, not exposed.
		if (FBlueprintEditorUtils::FindNewVariableIndex(BP, VarName) == INDEX_NONE)
		{
			FEdGraphPinType Real;
			Real.PinCategory = UEdGraphSchema_K2::PC_Real;
			Real.PinSubCategory = UEdGraphSchema_K2::PC_Double;
			FBlueprintEditorUtils::AddMemberVariable(BP, VarName, Real, TEXT("-1.0"));
			FBlueprintEditorUtils::SetBlueprintVariableCategory(BP, VarName, nullptr, FText::FromString(TEXT("GOTA")));
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(BP, VarName, nullptr, TEXT("tooltip"),
				TEXT("GOTA (C++ reads it): the raw damage of the hit being blocked, set just before OnBlocked fires. -1 when none."));
		}
		// 2. The set node between the BlockDamage exec and Call On Blocked.
		FGraphNodeCreator<UK2Node_VariableSet> Creator(*Graph);
		UK2Node_VariableSet* Set = Creator.CreateNode();
		Set->VariableReference.SetSelfMember(VarName);
		Set->NodePosX = CallBlocked->NodePosX - 260;
		Set->NodePosY = CallBlocked->NodePosY + 160;
		Creator.Finalize();
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Source->BreakLinkTo(CallExec);
		const bool bIn = Schema->TryCreateConnection(Source, Set->GetExecPin());
		const bool bOut = Schema->TryCreateConnection(Set->GetThenPin(), CallExec);
		UEdGraphPin* Value = Set->FindPin(VarName);
		const bool bValue = Value && Schema->TryCreateConnection(Amount, Value);
		UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH wired exec-in=%d exec-out=%d value=%d"), bIn, bOut, bValue);
		if (!bIn || !bOut || !bValue)
		{
			UE_LOG(LogGOTABPPatch, Error, TEXT("PATCH wiring failed: NOT saved (reload the asset to discard)"));
			return;
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);
		if (BP->Status == BS_Error)
		{
			UE_LOG(LogGOTABPPatch, Error, TEXT("PATCH compile error: NOT saved"));
			return;
		}
		const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages({ BP->GetPackage() }, false);
		UE_LOG(LogGOTABPPatch, Log, TEXT("PATCH applied and compiled (status %d), saved=%d"), static_cast<int32>(BP->Status), bSaved ? 1 : 0);
	}

	static FAutoConsoleCommand CmdPatch(TEXT("gota.Dev.PatchBlockedDamage"),
		TEXT("Editor, one-off: report a blocked hit's damage from BPC_DamageSystem::TakeDamage to C++. [apply]; without it, a dry run."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Patch));
}

#endif // WITH_EDITOR
