// White Tiger Studios 2024

#include "Characters/GOTAPlayerCharacter.h"

#include "Abilities/GAS/GOTAStatusEffects.h"
#include "Arenas/Duel/DuelGameState.h"
#include "GameFramework/GameStateBase.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/GOTAHeroBodyAnimSet.h"
#include "Characters/GOTAHeroBodyComponent.h"
#include "Characters/GOTARetargetAnimInstance.h"
#include "Characters/StatsComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/GOTACombatantObserver.h"
#include "Components/ProgressBar.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UObject/Stack.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogGOTANetGuard, Log, All);

namespace GOTANetGuard
{
	static const FName ParryAttack(TEXT("SR_ParryAttack"));
	static const FName OnBlocked(TEXT("SR_OnBlocked"));

	static bool ReadBool(const UObject* Obj, FName Name)
	{
		const FBoolProperty* P = Obj ? FindFProperty<FBoolProperty>(Obj->GetClass(), Name) : nullptr;
		return P && P->GetPropertyValue_InContainer(Obj);
	}
}

AGOTAPlayerCharacter::AGOTAPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
}

void AGOTAPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Server: remember when this pawn was last defending, so a riposte request that arrives one round trip
	// after the block is still honoured.
	if (HasAuthority() && IsDefendingNow())
	{
		LastDefendingTime = GetWorld()->GetTimeSeconds();
	}
	NeutralizeUnsafeGlobalSlowMo();
}

void AGOTAPlayerCharacter::NeutralizeUnsafeGlobalSlowMo()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Standalone)
	{
		return; // solo: keep BP_Player's authored feel
	}
	const float Dil = UGameplayStatics::GetGlobalTimeDilation(World);
	if (FMath::IsNearlyEqual(Dil, 1.f))
	{
		return;
	}
	// The pawn keeps simulating at full speed. Feedback is a local camera pulse.
	CustomTimeDilation = 1.f;
	if (IsLocallyControlled() && Dil < 1.f)
	{
		ApplyLocalParrySlow(Dil);
	}
	UGameplayStatics::SetGlobalTimeDilation(World, 1.f);
	if (!bLoggedGlobalSlowMoClamp)
	{
		bLoggedGlobalSlowMoClamp = true;
		UE_LOG(LogGOTANetGuard, Warning,
			TEXT("%s: clamped SetGlobalTimeDilation in multiplayer (pawn CustomTimeDilation=%.2f)"),
			*GetName(), CustomTimeDilation);
	}
}

bool AGOTAPlayerCharacter::IsDefendingNow() const
{
	const UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(this);
	return GOTANetGuard::ReadBool(DS, TEXT("IsBlocking")) || GOTANetGuard::ReadBool(this, TEXT("IsWithinParryWindow"));
}

void AGOTAPlayerCharacter::LogBlockRpc(bool bStart)
{
	// Diagnostic only (Checkpoint 3.6): a remote owner's block request as the server receives it, before it runs. Shows
	// whether the server is already guarding and how far into its block montage it is, so a late SR_EndBlock that ends
	// a newer block (or a press the Blueprint's gate ignores) can be read from the log.
	const double RealNow = FPlatformTime::Seconds();
	const UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(this);
	float BlockPos = -1.f;
	if (const UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
	{
		for (const FAnimMontageInstance* Inst : Anim->MontageInstances)
		{
			if (Inst && Inst->IsActive() && Inst->Montage && Inst->Montage->GetName() == TEXT("Montage_Shield_Block"))
			{
				BlockPos = Inst->GetPosition();
			}
		}
	}
	UE_LOG(LogGOTANetGuard, Log, TEXT("BLOCK RPC %s %s: server IsBlocking=%d, block montage %s, %.2fs since the last SR_StartBlock"), *GetName(),
		bStart ? TEXT("SR_StartBlock") : TEXT("SR_EndBlock"), GOTANetGuard::ReadBool(DS, TEXT("IsBlocking")) ? 1 : 0,
		BlockPos >= 0.f ? *FString::Printf(TEXT("at %.2fs"), BlockPos) : TEXT("none"), LastBlockRpcAt > 0.0 ? RealNow - LastBlockRpcAt : -1.0);
	if (bStart)
	{
		LastBlockRpcAt = RealNow;
	}
}

AActor* AGOTAPlayerCharacter::ReadActorParam(const UFunction* Function, void* Parms)
{
	for (TFieldIterator<FProperty> P(Function); P && P->HasAnyPropertyFlags(CPF_Parm); ++P)
	{
		if (const FObjectPropertyBase* O = CastField<FObjectPropertyBase>(*P))
		{
			return Cast<AActor>(O->GetObjectPropertyValue_InContainer(Parms));
		}
	}
	return nullptr;
}

bool AGOTAPlayerCharacter::ValidateServerRPC(const UFunction* Function, void* Parms)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const FName Name = Function->GetFName();
	static const FName CombatActions[] = { TEXT("SR_MeleeAttack"), TEXT("SR_ShootMagicSpell"), TEXT("SR_StartBlock"), GOTANetGuard::ParryAttack, GOTANetGuard::OnBlocked };
	bool bCombatAction = false;
	for (const FName& A : CombatActions)
	{
		bCombatAction |= Name == A;
	}
	if (bCombatAction && UGOTACombatantObserver::IsCombatantDefeated(this))
	{
		return false; // the dead cannot attack, block or parry
	}
	if (bCombatAction && GOTAGAS::IsIncapacitated(this))
	{
		UE_LOG(LogGOTANetGuard, Log, TEXT("%s: %s refused (incapacitated)"), *GetName(), *Name.ToString());
		return false; // Stunned / Frozen: no attack, spell, block or parry
	}
	const bool bDefending = IsDefendingNow() || Now - LastDefendingTime <= ParryGraceSeconds;
	if (Name == GOTANetGuard::ParryAttack || Name == GOTANetGuard::OnBlocked)
	{
		AActor* Target = ReadActorParam(Function, Parms);
		const float Range = Name == GOTANetGuard::ParryAttack ? ParryRiposteRange : BlockedCauserRange;
		if (!IsValid(Target) || Target == this || UGOTACombatantObserver::IsCombatantDefeated(Target)
			|| FVector::Dist(Target->GetActorLocation(), GetActorLocation()) > Range || !bDefending)
		{
			return false;
		}
		if (Name == GOTANetGuard::ParryAttack)
		{
			if (Now - LastRiposteTime < ParryRiposteCooldown)
			{
				return false;
			}
			LastRiposteTime = Now;
		}
	}
	return true;
}

void AGOTAPlayerCharacter::ProcessEvent(UFunction* Function, void* Parms)
{
	if (Function && Function->HasAnyFunctionFlags(FUNC_NetServer) && HasAuthority() && GetWorld() && GetWorld()->IsGameWorld()
		&& Function->GetName().StartsWith(TEXT("SR_")) && !ValidateServerRPC(Function, Parms))
	{
		++RejectedRPCs;
		UE_LOG(LogGOTANetGuard, Warning, TEXT("%s: rejected %s (failed server validation, %d rejected so far)"), *GetName(), *Function->GetName(), RejectedRPCs);
		return;
	}
	// On the authority (listen host, standalone, an AI-driven hero) MeleeAttack & co. call the MC_ multicast directly and
	// never pass through SR_. A Blueprint's own internal calls do not reach ProcessEvent (the player's input is locked by
	// DisableInput instead); calls into these events from C++ (AI code, test drivers) do, and are refused here.
	if (Function && HasAuthority() && GetWorld() && GetWorld()->IsGameWorld() && GOTAGAS::IsIncapacitated(this))
	{
		static const FName LockedActions[] = { TEXT("MeleeAttack"), TEXT("ShootMagicSpell"), TEXT("StartBlock"), TEXT("ParryAttack"),
			TEXT("MC_MeleeAttack"), TEXT("MC_ShootMagicSpell"), TEXT("MC_StartBlock"), TEXT("MC_ParryAttack") };
		for (const FName& A : LockedActions)
		{
			if (Function->GetFName() == A)
			{
				UE_LOG(LogGOTANetGuard, Log, TEXT("%s: %s refused (incapacitated)"), *GetName(), *A.ToString());
				return;
			}
		}
	}
	if (Function && HasAuthority() && Function->HasAnyFunctionFlags(FUNC_NetServer) && GetWorld() && GetWorld()->IsGameWorld())
	{
		static const FName StartBlockRpc(TEXT("SR_StartBlock"));
		static const FName EndBlockRpc(TEXT("SR_EndBlock"));
		if (Function->GetFName() == StartBlockRpc || Function->GetFName() == EndBlockRpc)
		{
			LogBlockRpc(Function->GetFName() == StartBlockRpc);
		}
	}
	Super::ProcessEvent(Function, Parms);
}

namespace
{
	/** The pawn a W_PlayerHUD was created for (its PlayerRef), if it names one. */
	const APawn* HudPlayerRef(const UUserWidget* Widget)
	{
		const FObjectProperty* Prop = Widget ? FindFProperty<FObjectProperty>(Widget->GetClass(), TEXT("PlayerRef")) : nullptr;
		const UObject* Obj = Prop ? Prop->GetObjectPropertyValue_InContainer(Widget) : nullptr;
		if (const AController* Controller = Cast<AController>(Obj))
		{
			return Controller->GetPawn();
		}
		return Cast<APawn>(Obj);
	}

	float SafeHealthFraction(const UUserWidget* Widget)
	{
		if (!Widget)
		{
			return 0.f;
		}
		const APawn* Pawn = nullptr;
		if (const FObjectProperty* Prop = FindFProperty<FObjectProperty>(Widget->GetClass(), TEXT("PlayerRef")))
		{
			if (UObject* Obj = Prop->GetObjectPropertyValue_InContainer(Widget))
			{
				if (const APawn* AsPawn = Cast<APawn>(Obj))
				{
					Pawn = AsPawn;
				}
				else if (const AController* Controller = Cast<AController>(Obj))
				{
					Pawn = Controller->GetPawn();
				}
			}
		}
		if (!IsValid(Pawn))
		{
			if (const APlayerController* PC = Widget->GetOwningPlayer())
			{
				Pawn = PC->GetPawn();
			}
		}
		if (!IsValid(Pawn))
		{
			return 0.f;
		}
		// A shield is over-health in the Blueprint; the health bar shows real health and the shield has its own bar.
		const GOTAGAS::FDisplayVitals Vitals = GOTAGAS::ReadDisplayVitals(Pawn);
		if (Vitals.MaxHealth > KINDA_SMALL_NUMBER)
		{
			return Vitals.GetHealthFraction();
		}
		const UStatsComponent* Stats = Pawn->FindComponentByClass<UStatsComponent>();
		const float Max = Stats ? Stats->GetMaxHealth() : 0.f;
		if (Max <= KINDA_SMALL_NUMBER)
		{
			return 0.f;
		}
		return FMath::Clamp(Stats->GetHealth() / Max, 0.f, 1.f);
	}

	FNativeFuncPtr OriginalSetDilation = nullptr;
	bool bInDilationGuard = false;
	bool bPercentIsDouble = false;

	void ExecSafeGetPercent(UObject* Context, FFrame& Stack, void* Result)
	{
		P_FINISH;
		if (Result)
		{
			const double Fraction = SafeHealthFraction(Cast<UUserWidget>(Context));
			if (bPercentIsDouble)
			{
				*static_cast<double*>(Result) = Fraction;
			}
			else
			{
				*static_cast<float*>(Result) = static_cast<float>(Fraction);
			}
		}
	}

	void ExecGuardedDilation(UObject* Context, FFrame& Stack, void* Result)
	{
		if (OriginalSetDilation)
		{
			OriginalSetDilation(Context, Stack, Result);
		}
		else
		{
			P_FINISH;
		}
		if (bInDilationGuard)
		{
			return;
		}
		bInDilationGuard = true;
		for (TObjectIterator<UWorld> It; It; ++It)
		{
			UWorld* World = *It;
			if (!World->IsGameWorld() || World->GetNetMode() == NM_Standalone)
			{
				continue;
			}
			const float Dil = UGameplayStatics::GetGlobalTimeDilation(World);
			if (Dil >= 1.f - KINDA_SMALL_NUMBER)
			{
				continue;
			}
			if (AWorldSettings* Settings = World->GetWorldSettings())
			{
				Settings->SetTimeDilation(1.f);
			}
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (AGOTAPlayerCharacter* Hero = Cast<AGOTAPlayerCharacter>(PC->GetPawn()))
				{
					Hero->ApplyLocalParrySlow(Dil);
				}
			}
		}
		bInDilationGuard = false;
	}
}

const TCHAR* AGOTAPlayerCharacter::DodgeCuePath = TEXT("/Game/Animations/Cosmetic/AM_GOTA_DodgeCue.AM_GOTA_DodgeCue");

void AGOTAPlayerCharacter::NotifyDodgePerformed()
{
	// The machine that ran the dodge: the owner sees it at once; a remote owner also tells the server.
	PlayDodgeCue(HasAuthority() ? TEXT("server") : TEXT("local"));
	if (!HasAuthority())
	{
		Server_DodgePerformed();
	}
}

void AGOTAPlayerCharacter::Server_DodgePerformed_Implementation()
{
	// Independent check of a remote owner's dodge, for its presentation only: alive, able to act, and not spammed.
	// BP_Player re-arms 1.0 s after a dodge (measured, ayla_dodge_rearm.txt); 0.5 s leaves 0.5 s for network jitter
	// between two back-to-back dodges (0.9 s left only 0.1 s). The RPC is unreliable, so it is never delivered twice;
	// this only stops a client sending cues faster than it can dodge. The dodge's gameplay never depends on it.
	// Measured in monotonic real time, not game time: the engine clamps each frame's game time to 0.4 s, so after a
	// server hitch (Checkpoint 3.6: 9 frames in 0.75 s) two cues 0.95 s apart counted as less than 0.5 s.
	const double RealNow = FPlatformTime::Seconds();
	const double WorldNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const bool bTooSoon = RealNow - LastDodgeCueAt < 0.5;
	if (UGOTACombatantObserver::IsCombatantDefeated(this) || GOTAGAS::IsIncapacitated(this) || bTooSoon)
	{
		UE_LOG(LogGOTANetGuard, Log, TEXT("DODGE CUE %s: remote dodge not shown (%s)%s"), *GetName(),
			UGOTACombatantObserver::IsCombatantDefeated(this) ? TEXT("defeated") : GOTAGAS::IsIncapacitated(this) ? TEXT("incapacitated") : TEXT("too soon"),
			bTooSoon ? *FString::Printf(TEXT(" %.2fs real, %.2fs game time since the last"), RealNow - LastDodgeCueAt, WorldNow - LastDodgeCueWorldAt) : TEXT(""));
		return;
	}
	if (LastDodgeCueAt > 0.0)
	{
		UE_LOG(LogGOTANetGuard, Log, TEXT("DODGE CUE %s: remote dodge accepted %.2fs real, %.2fs game time since the last"), *GetName(),
			RealNow - LastDodgeCueAt, WorldNow - LastDodgeCueWorldAt);
	}
	PlayDodgeCue(TEXT("server"));
}

bool AGOTAPlayerCharacter::PlayDodgeCue(const TCHAR* Why)
{
	// Only for a hero whose body maps the cue; every other hero's visible body is unchanged.
	const UGOTAHeroBodyComponent* Body = FindComponentByClass<UGOTAHeroBodyComponent>();
	const USkeletalMeshComponent* BodyMesh = Body ? Body->GetBodyMesh() : nullptr;
	const UGOTARetargetAnimInstance* BodyAnim = BodyMesh ? Cast<UGOTARetargetAnimInstance>(BodyMesh->GetAnimInstance()) : nullptr;
	const UGOTAHeroBodyAnimSet* Set = BodyAnim ? BodyAnim->AnimSet.Get() : nullptr;
	const FSoftObjectPath CuePath(DodgeCuePath);
	if (!Set || !Set->Actions.ContainsByPredicate([&](const FGOTABodyActionMap& M) { return M.SourceMontage.ToSoftObjectPath() == CuePath; }))
	{
		return false;
	}
	UAnimInstance* Frame = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!DodgeCue || !Frame)
	{
		UE_LOG(LogGOTANetGuard, Warning, TEXT("DODGE CUE %s: cue montage %s"), *GetName(), DodgeCue ? TEXT("has no frame to play on") : TEXT("not loaded"));
		return false;
	}
	LastDodgeCueAt = FPlatformTime::Seconds();
	LastDodgeCueWorldAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	// Its own slot group: an attack or block montage on the frame keeps running (and keeps its hit windows).
	UAnimMontage* Before = Frame->GetCurrentActiveMontage();
	Frame->Montage_Play(DodgeCue, 1.f);
	FString Kept;
	if (Before && Before != DodgeCue)
	{
		Kept = FString::Printf(TEXT(" (frame's %s %s)"), *Before->GetName(), Frame->Montage_IsPlaying(Before) ? TEXT("kept playing") : TEXT("STOPPED"));
	}
	UE_LOG(LogGOTANetGuard, Log, TEXT("DODGE CUE %s (%s, %s): %s%s"), *GetName(), Why, IsLocallyControlled() ? TEXT("owner") : TEXT("not owner"),
		*DodgeCue->GetName(), *Kept);
	return true;
}

void AGOTAPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	// Loaded with the pawn, never at the dodge (a load there would be a stall in the moment that matters).
	DodgeCue = LoadObject<UAnimMontage>(nullptr, DodgeCuePath, nullptr, LOAD_NoWarn);
	static bool bHudPatched = false;
	if (!bHudPatched)
	{
		if (UClass* HudClass = LoadObject<UClass>(nullptr, TEXT("/Game/Widgets/W_PlayerHUD.W_PlayerHUD_C")))
		{
			if (UFunction* GetPercent = HudClass->FindFunctionByName(TEXT("GetPercent")))
			{
				if (const FProperty* ReturnProp = GetPercent->GetReturnProperty())
				{
					bPercentIsDouble = ReturnProp->IsA<FDoubleProperty>();
				}
				GetPercent->SetNativeFunc(&ExecSafeGetPercent);
				GetPercent->FunctionFlags |= FUNC_Native;
				bHudPatched = true;
				UE_LOG(LogGOTANetGuard, Log, TEXT("W_PlayerHUD GetPercent now reads replicated stats and returns 0 when the pawn is missing"));
			}
		}
	}
	if (IsLocallyControlled())
	{
		BindLocalHud();
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		// BP_Player can add its HUD after a delay, on any screen, so check for a few seconds after each pawn appears.
		HudSweepsLeft = 20;
		GetWorldTimerManager().SetTimer(HudSweepTimer, this, &AGOTAPlayerCharacter::ReconcileScreenHuds, 0.5f, true, 0.25f);
	}
}

void AGOTAPlayerCharacter::ReconcileScreenHuds()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Mine = PC && PC->IsLocalController() ? PC->GetPawn() : nullptr;
	if (Mine)
	{
		const bool bDuel = World->GetGameState() && World->GetGameState()->IsA<ADuelGameState>();
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UUserWidget::StaticClass(), false);
		UUserWidget* Keep = nullptr;
		if (!bDuel)
		{
			for (UUserWidget* Widget : Widgets)
			{
				if (!Widget || !Widget->IsInViewport() || !Widget->GetClass()->GetName().StartsWith(TEXT("W_PlayerHUD")))
				{
					continue;
				}
				const APawn* Ref = HudPlayerRef(Widget);
				if (Ref == Mine || (!IsValid(Ref) && !Keep))
				{
					Keep = Widget;
				}
			}
		}
		for (UUserWidget* Widget : Widgets)
		{
			if (Widget && Widget != Keep && Widget->IsInViewport() && Widget->GetClass()->GetName().StartsWith(TEXT("W_PlayerHUD")))
			{
				UE_LOG(LogGOTANetGuard, Log, TEXT("HUD: removed extra %s (for %s) from %s's screen"), *Widget->GetName(), *GetNameSafe(HudPlayerRef(Widget)), *Mine->GetName());
				Widget->RemoveFromParent();
			}
		}
	}
	if (--HudSweepsLeft <= 0)
	{
		GetWorldTimerManager().ClearTimer(HudSweepTimer);
	}
}

void AGOTAPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindLocalHud();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RemoteHudRetry);
		World->GetTimerManager().ClearTimer(HudSweepTimer);
	}
	if (RemoteHud)
	{
		RemoteHud->RemoveFromParent();
		RemoteHud = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AGOTAPlayerCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	EnsureRemoteHud();
}

void AGOTAPlayerCharacter::EnsureRemoteHud()
{
	UWorld* World = GetWorld();
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!World || HasAuthority() || RemoteHud || !PC || !PC->IsLocalController())
	{
		return;
	}
	// The mode is only known once the GameState has arrived. Duel has its own health bars.
	const AGameStateBase* GameState = World->GetGameState();
	if (!GameState)
	{
		World->GetTimerManager().SetTimer(RemoteHudRetry, this, &AGOTAPlayerCharacter::EnsureRemoteHud, 0.25f, false);
		return;
	}
	if (GameState->IsA<ADuelGameState>())
	{
		return;
	}
	UClass* HudClass = LoadObject<UClass>(nullptr, TEXT("/Game/Widgets/W_PlayerHUD.W_PlayerHUD_C"));
	RemoteHud = HudClass ? CreateWidget<UUserWidget>(PC, HudClass) : nullptr;
	if (RemoteHud)
	{
		RemoteHud->AddToViewport();
		BindLocalHud();
	}
}

void AGOTAPlayerCharacter::RestoreParryCamera()
{
	bParryCameraActive = false;
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (APlayerCameraManager* Cam = PC->PlayerCameraManager)
		{
			Cam->SetFOV(SavedFOV);
		}
	}
}

void AGOTAPlayerCharacter::ApplyLocalParrySlow(float Dilation)
{
	// Dilation is the value the Blueprint asked the world to use. It is not applied to this pawn.
	(void)Dilation;
	CustomTimeDilation = 1.f;
	if (!IsLocallyControlled() || !GetWorld())
	{
		return;
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (APlayerCameraManager* Cam = PC->PlayerCameraManager)
		{
			if (!bParryCameraActive)
			{
				SavedFOV = Cam->GetFOVAngle();
				bParryCameraActive = true;
			}
			Cam->SetFOV(FMath::Max(SavedFOV * 0.9f, 50.f));
			TWeakObjectPtr<AGOTAPlayerCharacter> WeakThis(this);
			GetWorld()->GetTimerManager().SetTimer(LocalSlowMoHandle, FTimerDelegate::CreateLambda([WeakThis]()
			{
				if (AGOTAPlayerCharacter* Self = WeakThis.Get())
				{
					Self->RestoreParryCamera();
				}
			}), LocalParrySlowMoSeconds, false);
		}
	}
	if (!bLoggedGlobalSlowMoClamp)
	{
		bLoggedGlobalSlowMoClamp = true;
		UE_LOG(LogGOTANetGuard, Warning, TEXT("%s: parry feedback is local camera only (CustomTimeDilation=%.2f)"), *GetName(), CustomTimeDilation);
	}
}

void AGOTAPlayerCharacter::InstallGlobalDilationGuard()
{
	static bool bInstalled = false;
	if (bInstalled)
	{
		return;
	}
	UClass* Statics = FindObject<UClass>(nullptr, TEXT("/Script/Engine.GameplayStatics"));
	UFunction* Fn = Statics ? Statics->FindFunctionByName(TEXT("SetGlobalTimeDilation")) : nullptr;
	if (!Fn)
	{
		return;
	}
	OriginalSetDilation = Fn->GetNativeFunc();
	Fn->SetNativeFunc(&ExecGuardedDilation);
	bInstalled = true;
}

void AGOTAPlayerCharacter::BindLocalHud()
{
	UnbindLocalHud();
	if (!IsLocallyControlled())
	{
		return;
	}
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}
	TArray<UUserWidget*> Widgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UUserWidget::StaticClass(), false);
	UUserWidget* Hud = nullptr;
	for (UUserWidget* Widget : Widgets)
	{
		if (Widget && Widget->GetClass()->GetName().StartsWith(TEXT("W_PlayerHUD")) && Widget->GetOwningPlayer() == PC)
		{
			const APawn* Ref = HudPlayerRef(Widget);
			if (!Ref || Ref == this)
			{
				Hud = Widget;
			}
		}
	}
	if (!Hud || !Hud->WidgetTree)
	{
		return;
	}
	HudBar = Cast<UProgressBar>(Hud->WidgetTree->FindWidget(TEXT("ProgressBar_0")));
	if (UStatsComponent* Stats = FindComponentByClass<UStatsComponent>())
	{
		HudStats = Stats;
		Stats->OnHealthChanged.AddDynamic(this, &AGOTAPlayerCharacter::HandleHudHealth);
		HandleHudHealth(Stats->GetHealth(), Stats->GetMaxHealth());
	}
}

void AGOTAPlayerCharacter::UnbindLocalHud()
{
	if (UStatsComponent* Stats = HudStats.Get())
	{
		Stats->OnHealthChanged.RemoveDynamic(this, &AGOTAPlayerCharacter::HandleHudHealth);
	}
	HudStats = nullptr;
	HudBar = nullptr;
}

float AGOTAPlayerCharacter::ReadHudHealthBar() const
{
	// Looked up each time: on a remote client the widget can appear after BeginPlay, so HudBar may never have been bound.
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return -1.f;
	}
	TArray<UUserWidget*> Widgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(const_cast<AGOTAPlayerCharacter*>(this), Widgets, UUserWidget::StaticClass(), false);
	UUserWidget* Hud = nullptr;
	int32 AnyHud = 0;
	for (UUserWidget* Widget : Widgets)
	{
		if (!Widget || !Widget->GetClass()->GetName().StartsWith(TEXT("W_PlayerHUD")))
		{
			continue;
		}
		++AnyHud;
		if (Widget->IsInViewport() && Widget->GetOwningPlayer() == PC)
		{
			const APawn* Ref = HudPlayerRef(Widget);
			if (IsValid(Ref) && Ref != this)
			{
				return -4.f;	// another player's HUD is on this screen
			}
			Hud = Widget;
		}
	}
	if (!Hud)
	{
		// -2: this player has no such HUD at all. -3: one exists but is not on this player's screen.
		return AnyHud > 0 ? -3.f : -2.f;
	}
	UFunction* GetPercent = Hud->FindFunction(TEXT("GetPercent"));
	const FProperty* ReturnProp = GetPercent ? GetPercent->GetReturnProperty() : nullptr;
	if (!ReturnProp)
	{
		return -1.f;
	}
	uint8* Params = static_cast<uint8*>(FMemory_Alloca(GetPercent->ParmsSize));
	FMemory::Memzero(Params, GetPercent->ParmsSize);
	Hud->ProcessEvent(GetPercent, Params);
	const void* Value = ReturnProp->ContainerPtrToValuePtr<void>(Params);
	return ReturnProp->IsA<FDoubleProperty>() ? static_cast<float>(*static_cast<const double*>(Value)) : *static_cast<const float*>(Value);
}

void AGOTAPlayerCharacter::HandleHudHealth(float NewValue, float MaxValue)
{
	if (UProgressBar* Bar = HudBar.Get())
	{
		const GOTAGAS::FDisplayVitals Vitals = GOTAGAS::ReadDisplayVitals(this);
		if (Vitals.MaxHealth > KINDA_SMALL_NUMBER)
		{
			Bar->SetPercent(Vitals.GetHealthFraction());
			return;
		}
		Bar->SetPercent(MaxValue > KINDA_SMALL_NUMBER ? FMath::Clamp(NewValue / MaxValue, 0.f, 1.f) : 0.f);
	}
}
