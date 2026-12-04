// White Tiger Studios 2024

#include "Abilities/GOTAHeroAbilityComponent.h"
#include "Abilities/GAS/GOTAAbilitySystemComponent.h"
#include "Abilities/GAS/GOTACombatAttributeSet.h"
#include "Abilities/GAS/GOTAEffectDelivery.h"
#include "Abilities/GAS/GOTAElements.h"
#include "Abilities/GAS/GOTAStatusEffects.h"
#include "Abilities/GAS/GOTAGameplayTags.h"
#include "Abilities/GOTAAbilityTypes.h"
#include "Abilities/GOTAIronFragmentComponent.h"
#include "Abilities/GOTAIronDominion.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimMontage.h"
#include "Arenas/Duel/DuelGameState.h"
#include "Arenas/Duel/GOTADuelCombat.h"
#include "BrainComponent.h"
#include "Characters/GOTAHeroBodyComponent.h"
#include "Characters/GOTAHeroDefinition.h"
#include "Characters/GOTAHeroRegistry.h"
#include "Characters/StatsComponent.h"
#include "Combat/GOTACombatLive.h"
#include "Combat/GOTACombatantObserver.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UI/GOTAPlayerCameraManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GOTAHeroAbilityComponent)

DEFINE_LOG_CATEGORY_STATIC(LogGOTAAbility, Log, All);

static TAutoConsoleVariable<int32> CVarGOTAElementStatus(TEXT("gota.GAS.ElementStatus"), 1,
	TEXT("1 = abilities inflict their element's status (Molten Strike ignites). 0 = damage only: the rollback switch, and the non-Burning baseline for performance runs."));
static TAutoConsoleVariable<int32> CVarGOTAAbilityAnimDebug(TEXT("gota.Ability.AnimDebug"), 0, TEXT("1 = log when hero ability body montages end."));

namespace GOTAAbilityAssets
{
	// Status overlays (Tools/GOTA_BuildHeroAbilities.py). Missing assets simply mean no overlay.
	static const TCHAR* OverlayUnbreakable = TEXT("/Game/Heroes/Abilities/Materials/M_GOTA_Overlay_Unbreakable.M_GOTA_Overlay_Unbreakable");
	static const TCHAR* OverlayVeiled = TEXT("/Game/Heroes/Abilities/Materials/M_GOTA_Overlay_Veiled.M_GOTA_Overlay_Veiled");
	static const TCHAR* OverlayDread = TEXT("/Game/Heroes/Abilities/Materials/M_GOTA_Overlay_Dread.M_GOTA_Overlay_Dread");
	static const TCHAR* OverlaySlowed = TEXT("/Game/Heroes/Abilities/Materials/M_GOTA_Overlay_Slowed.M_GOTA_Overlay_Slowed");
	static const TCHAR* DeniedSound = TEXT("/Game/Audio/UI/S_GOTA_UI_Error.S_GOTA_UI_Error");
	static const FName BodySlot(TEXT("DefaultSlot"));
}

UGOTAHeroAbilityComponent::UGOTAHeroAbilityComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.f; // charge / multi-hit timing needs every frame on the server
	SetIsReplicatedByDefault(true);
}

UGOTAHeroAbilityComponent* UGOTAHeroAbilityComponent::ApplyToPawn(APawn* Pawn, FName InHeroId)
{
	if (!Pawn || !Pawn->HasAuthority() || InHeroId.IsNone())
	{
		return nullptr;
	}
	const UGameInstance* GI = Pawn->GetGameInstance();
	const UGOTAHeroRegistry* Registry = GI ? GI->GetSubsystem<UGOTAHeroRegistry>() : nullptr;
	const UGOTAHeroDefinition* Hero = Registry ? Registry->FindHero(InHeroId) : nullptr;
	if (!Hero || Hero->AbilitySet.IsNull())
	{
		return nullptr;
	}
	UGOTAHeroAbilityComponent* Comp = Pawn->FindComponentByClass<UGOTAHeroAbilityComponent>();
	if (!Comp)
	{
		Comp = NewObject<UGOTAHeroAbilityComponent>(Pawn, TEXT("GOTAHeroAbilities"));
		Comp->RegisterComponent();
		Pawn->AddInstanceComponent(Comp);
	}
	Comp->HeroId = InHeroId;
	Comp->LoadAbilitySet();
	UE_LOG(LogGOTAAbility, Log, TEXT("Abilities for %s on %s: %d"), *InHeroId.ToString(), *GetNameSafe(Pawn), Comp->GetNumAbilities());
	return Comp;
}

void UGOTAHeroAbilityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, HeroId);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, CooldownEnd);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, ActiveSlot);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, ActiveStatus);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, StatusEnd);
	DOREPLIFETIME(UGOTAHeroAbilityComponent, StatusMagnitude);
	DOREPLIFETIME_CONDITION(UGOTAHeroAbilityComponent, ArsenalPreview, COND_OwnerOnly);
}

void UGOTAHeroAbilityComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!HeroId.IsNone() && !AbilitySet)
	{
		LoadAbilitySet();
	}
	TryBindLocalInput();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		GOTAGAS::OnStatusDamage.AddUObject(this, &UGOTAHeroAbilityComponent::IgnoreHealthLoss);
	}
}

void UGOTAHeroAbilityComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	GOTAGAS::OnStatusDamage.RemoveAll(this);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ResetAbilities(false);
	}
	if (bInputBound)
	{
		const APawn* Pawn = Cast<APawn>(GetOwner());
		APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		if (PC && PC->InputComponent)
		{
			PC->InputComponent->KeyBindings.RemoveAll([this](const FInputKeyBinding& B) { return B.KeyDelegate.IsBoundToObject(this); });
		}
		bInputBound = false;
	}
	Super::EndPlay(Reason);
}

void UGOTAHeroAbilityComponent::LoadAbilitySet()
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const UGOTAHeroRegistry* Registry = GI ? GI->GetSubsystem<UGOTAHeroRegistry>() : nullptr;
	const UGOTAHeroDefinition* Hero = Registry ? Registry->FindHero(HeroId) : nullptr;
	AbilitySet = Hero ? Hero->AbilitySet.LoadSynchronous() : nullptr;
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		CooldownEnd.Init(0.f, GetNumAbilities());
		// Ayla's iron fragments come with her set (nothing for a set without them).
		UGOTAIronFragmentComponent::ApplyForSet(Cast<APawn>(GetOwner()), AbilitySet);
	}
	// Preload presentation so the first cast doesn't hitch, and keep it referenced (soft pointers
	// alone don't stop garbage collection from unloading the assets again).
	PreloadedAssets.Reset();
	for (int32 i = 0; i < GetNumAbilities(); ++i)
	{
		const FGOTAAbilityDef& Def = AbilitySet->Abilities[i];
		PreloadedAssets.Add(Def.Animation.LoadSynchronous());
		PreloadedAssets.Add(Def.CastFX.LoadSynchronous());
		PreloadedAssets.Add(Def.ImpactFX.LoadSynchronous());
		PreloadedAssets.Add(Def.CastSound.LoadSynchronous());
		PreloadedAssets.Add(Def.ImpactSound.LoadSynchronous());
		PreloadedAssets.Add(Def.ProjectileFX.LoadSynchronous());
		PreloadedAssets.Add(Def.GuardFX.LoadSynchronous());
		PreloadedAssets.Add(Def.NearForm.Animation.LoadSynchronous());
		PreloadedAssets.Add(Def.FarForm.Animation.LoadSynchronous());
		PreloadedAssets.Add(Def.ZoneShellMesh.LoadSynchronous());
		PreloadedAssets.Add(Def.ZoneShellMaterial.LoadSynchronous());
		if (Def.ZoneDuration > 0.f || Def.Kind == EGOTAAbilityKind::IronDominion)
		{
			// A zone's ground marks (decal, flames), so its first cast never loads them on any screen.
			TArray<FSoftObjectPath> ZoneAssets;
			AGOTAEffectDelivery::AddPresentationAssets(ZoneAssets);
			for (const FSoftObjectPath& Path : ZoneAssets)
			{
				PreloadedAssets.Add(Path.TryLoad());
			}
		}
	}
	if (AbilitySet && AbilitySet->MaxIronFragments > 0)
	{
		PreloadedAssets.Add(AbilitySet->IronFragmentMesh.LoadSynchronous()); // the orbit, the perimeter and Iron Dominion's shards
		PreloadedAssets.Add(AbilitySet->IronFragmentMaterial.LoadSynchronous());
	}
}

void UGOTAHeroAbilityComponent::OnRep_HeroId()
{
	LoadAbilitySet();
}

int32 UGOTAHeroAbilityComponent::GetNumAbilities() const
{
	return AbilitySet ? AbilitySet->Abilities.Num() : 0;
}

const FGOTAAbilityDef* UGOTAHeroAbilityComponent::GetAbility(int32 Slot) const
{
	return (AbilitySet && AbilitySet->Abilities.IsValidIndex(Slot)) ? &AbilitySet->Abilities[Slot] : nullptr;
}

double UGOTAHeroAbilityComponent::ServerNow() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

float UGOTAHeroAbilityComponent::GetCooldownRemaining(int32 Slot) const
{
	return CooldownEnd.IsValidIndex(Slot) ? FMath::Max(0.f, CooldownEnd[Slot] - static_cast<float>(ServerNow())) : 0.f;
}

float UGOTAHeroAbilityComponent::GetStatusRemaining() const
{
	return ActiveStatus == EGOTAStatus::None ? 0.f : FMath::Max(0.f, StatusEnd - static_cast<float>(ServerNow()));
}

UStatsComponent* UGOTAHeroAbilityComponent::GetStats() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UStatsComponent>() : nullptr;
}

bool UGOTAHeroAbilityComponent::IsSlotReady(int32 Slot) const
{
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	if (!Def || IsBusy() || GetCooldownRemaining(Slot) > 0.f)
	{
		return false;
	}
	if (Def->MomentumCost > 0.f)
	{
		float Have = 0.f;
		if (GetOwner()->HasAuthority())
		{
			const UStatsComponent* Stats = GetStats();
			Have = Stats ? Stats->GetDivineMomentum() : 0.f;
		}
		else if (const UGOTADuelFighterComponent* Fighter = GetOwner()->FindComponentByClass<UGOTADuelFighterComponent>())
		{
			Have = Fighter->GetMomentum(); // replicated mirror for the HUD
		}
		if (Have + KINDA_SMALL_NUMBER < Def->MomentumCost)
		{
			return false;
		}
	}
	if (Def->FragmentCostMin > 0)
	{
		// Replicated count: the same number the server checks.
		const UGOTAIronFragmentComponent* Iron = GetOwner()->FindComponentByClass<UGOTAIronFragmentComponent>();
		if (!Iron || Iron->GetFragments() < Def->FragmentCostMin)
		{
			return false;
		}
	}
	return true;
}

bool UGOTAHeroAbilityComponent::IsGuarding() const
{
	// The Blueprint's block state on this machine (authoritative on the server): IsBlocking from the guard's Block notify,
	// or the parry window, which opens with it. Same check as AGOTAPlayerCharacter; block input and timing are untouched.
	const UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(GetOwner());
	return (DS && FGOTABlueprintCombat::GetBool(DS, TEXT("IsBlocking"))) || FGOTABlueprintCombat::GetBool(GetOwner(), TEXT("IsWithinParryWindow"));
}

bool UGOTAHeroAbilityComponent::IsRoundLive() const
{
	return GOTACombatLive::IsCombatLive(GetWorld());
}

bool UGOTAHeroAbilityComponent::IsOwnerDead() const
{
	return UGOTACombatantObserver::IsCombatantDefeated(GetOwner());
}

APawn* UGOTAHeroAbilityComponent::GetOpponentPawn() const
{
	const UGOTADuelFighterComponent* Fighter = GetOwner() ? GetOwner()->FindComponentByClass<UGOTADuelFighterComponent>() : nullptr;
	APawn* Opp = Fighter ? Fighter->GetOpponent() : nullptr;
	if (IsValid(Opp) && !UGOTACombatantObserver::IsCombatantDefeated(Opp))
	{
		return Opp;
	}
	return GOTACombatLive::FindCombatTarget(Cast<APawn>(GetOwner()));
}

float UGOTAHeroAbilityComponent::GetOutgoingDamageScale() const
{
	// Dread is a gameplay effect on the OutgoingDamageMultiplier attribute. The legacy slot term only matters if
	// Dread is ever handed back to the slot; the strongest penalty wins, so the two are never multiplied.
	const bool bSlotDread = ActiveStatus == EGOTAStatus::Dread && GetStatusRemaining() > 0.f;
	const float SlotScale = bSlotDread ? FMath::Clamp(1.f - StatusMagnitude * 0.5f, 0.2f, 1.f) : 1.f;
	const UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(GetOwner());
	const float GasScale = ASC ? ASC->GetOutgoingDamageMultiplier() : 1.f; // Empowered can raise it above 1
	return bSlotDread ? FMath::Min(SlotScale, GasScale) : GasScale;
}

bool UGOTAHeroAbilityComponent::IsUntargetable() const
{
	return (ActiveStatus == EGOTAStatus::Veiled && GetStatusRemaining() > 0.f) || GOTAGAS::HasStatus(GetOwner(), EGOTAStatus::Veiled);
}

bool UGOTAHeroAbilityComponent::IsUnbreakable(float* OutMagnitude) const
{
	if (ActiveStatus == EGOTAStatus::Unbreakable && GetStatusRemaining() > 0.f)
	{
		if (OutMagnitude) { *OutMagnitude = StatusMagnitude; }
		return true;
	}
	if (GOTAGAS::HasStatus(GetOwner(), EGOTAStatus::Unbreakable))
	{
		if (OutMagnitude) { *OutMagnitude = GOTAGAS::GetStatusMagnitude(GetOwner(), EGOTAStatus::Unbreakable); }
		return true;
	}
	return false;
}

float UGOTAHeroAbilityComponent::GetIncomingDamageScale() const
{
	// Unbreakable reduces ALL incoming damage the same way (see TickServer: refund through the
	// Blueprint's own Heal), so ability damage is not scaled twice here.
	return 1.f;
}

FString UGOTAHeroAbilityComponent::DescribeState() const
{
	FString S = FString::Printf(TEXT("hero=%s active=%d status=%s(%.1fs) cd=["), *HeroId.ToString(), ActiveSlot,
		*StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(ActiveStatus)), GetStatusRemaining());
	for (int32 i = 0; i < GetNumAbilities(); ++i)
	{
		S += FString::Printf(TEXT("%s%s:%.1f"), i ? TEXT(" ") : TEXT(""), *GetAbility(i)->AbilityId.ToString(), GetCooldownRemaining(i));
	}
	S += TEXT("]");
	if (const UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(GetOwner()))
	{
		S += FString::Printf(TEXT(" gas=[%s] walkx=%.2f"), *ASC->DescribeStatusEffects(), ASC->GetMoveSpeedMultiplier());
	}
	const FString Overdrive = DescribeOverdrive();
	if (!Overdrive.IsEmpty())
	{
		S += TEXT(" ") + Overdrive;
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		const FString Dominion = AGOTAIronDominionZone::Describe(Cast<APawn>(GetOwner()));
		if (!Dominion.IsEmpty())
		{
			S += TEXT(" ") + Dominion;
		}
	}
	return S;
}

FString UGOTAHeroAbilityComponent::DescribeOverdrive() const
{
	const double Now = ServerNow();
	if (OverdriveEnd > 0.0)
	{
		return FString::Printf(TEXT("overdrive=%.1f"), FMath::Max(0.0, OverdriveEnd - Now));
	}
	if (BurnoutEnd > 0.0)
	{
		return FString::Printf(TEXT("burnout=%.1f"), FMath::Max(0.0, BurnoutEnd - Now));
	}
	return FString();
}

// ============================================================================ input

void UGOTAHeroAbilityComponent::TryBindLocalInput()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (bInputBound || !PC || !PC->IsLocalController() || !PC->InputComponent)
	{
		return;
	}
	// BP_Player already uses 0/1/2 (stances), F, Tab, LeftAlt and the mouse; Q is the Divine Counter.
	struct FBind { FKey Key; int32 Slot; };
	const FBind Binds[] = {
		{ EKeys::E, 0 }, { EKeys::R, 1 }, { EKeys::C, 2 }, { EKeys::V, 3 },
		{ EKeys::Gamepad_DPad_Left, 0 }, { EKeys::Gamepad_DPad_Up, 1 }, { EKeys::Gamepad_DPad_Right, 2 }, { EKeys::Gamepad_DPad_Down, 3 },
	};
	for (const FBind& B : Binds)
	{
		FInputKeyBinding Binding(FInputChord(B.Key), IE_Pressed);
		const int32 Slot = B.Slot;
		Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Slot]() { RequestActivate(Slot); });
		PC->InputComponent->KeyBindings.Add(Binding);
	}
	bInputBound = true;
}

void UGOTAHeroAbilityComponent::RequestActivate(int32 Slot)
{
	if (!GetAbility(Slot))
	{
		return;
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ActivateServer(Slot);
	}
	else
	{
		Server_Activate(static_cast<uint8>(Slot));
	}
}

void UGOTAHeroAbilityComponent::Server_Activate_Implementation(uint8 Slot)
{
	ActivateServer(Slot);
}

void UGOTAHeroAbilityComponent::Client_Denied_Implementation(uint8 Slot, EGOTAAbilityDenied Reason)
{
	LastDenied = Reason;
	LastDeniedTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (USoundBase* S = LoadObject<USoundBase>(nullptr, GOTAAbilityAssets::DeniedSound, nullptr, LOAD_NoWarn))
	{
		UGameplayStatics::PlaySound2D(this, S, 0.5f);
	}
}

// ============================================================================ server: validate + activate

EGOTAAbilityDenied UGOTAHeroAbilityComponent::ValidateServer(int32 Slot, APawn*& OutTarget) const
{
	OutTarget = nullptr;
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Def || !Owner)
	{
		return EGOTAAbilityDenied::Invalid;
	}
	if (!IsRoundLive() || IsOwnerDead())
	{
		return EGOTAAbilityDenied::NotLive;
	}
	if (GOTAGAS::IsIncapacitated(Owner) && !Def->bUsableWhileIncapacitated)
	{
		return EGOTAAbilityDenied::Incapacitated; // only a break-free ability (Void Shield) works while stunned or frozen
	}
	if (IsBusy())
	{
		return EGOTAAbilityDenied::Busy;
	}
	if (GetCooldownRemaining(Slot) > 0.f)
	{
		return EGOTAAbilityDenied::Cooldown;
	}
	const UStatsComponent* Stats = GetStats();
	if (Def->MomentumCost > 0.f && (!Stats || Stats->GetDivineMomentum() + KINDA_SMALL_NUMBER < Def->MomentumCost))
	{
		return EGOTAAbilityDenied::Momentum;
	}
	if (Def->FragmentCostMin > 0 && !IsIronFree())
	{
		const UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>();
		if (!Iron || Iron->GetFragments() < Def->FragmentCostMin)
		{
			return EGOTAAbilityDenied::Fragments; // nothing spent, no cooldown
		}
	}
	APawn* Opp = GetOpponentPawn();
	const UGOTAHeroAbilityComponent* OppAbilities = Opp ? Opp->FindComponentByClass<UGOTAHeroAbilityComponent>() : nullptr;
	const bool bOppTargetable = Opp && !(OppAbilities && OppAbilities->IsUntargetable());
	switch (Def->Kind)
	{
	case EGOTAAbilityKind::Pull:
	{
		// Targeted: needs a visible, targetable enemy in range.
		if (!bOppTargetable)
		{
			return EGOTAAbilityDenied::NoTarget;
		}
		if (FVector::Dist(Opp->GetActorLocation(), Owner->GetActorLocation()) > Def->Range)
		{
			return EGOTAAbilityDenied::OutOfRange;
		}
		if (!HasLineOfSight(Owner, Opp))
		{
			return EGOTAAbilityDenied::NoLineOfSight;
		}
		OutTarget = Opp;
		break;
	}
	case EGOTAAbilityKind::Teleport:
	{
		// Teleports behind the enemy when one is in range; otherwise forward. Destination checked at resolve too.
		if (bOppTargetable && FVector::Dist(Opp->GetActorLocation(), Owner->GetActorLocation()) <= Def->Range && HasLineOfSight(Owner, Opp))
		{
			OutTarget = Opp;
		}
		FVector Dest;
		FRotator Rot;
		if (!FindTeleportDestination(OutTarget, Def->Range, Dest, Rot))
		{
			return EGOTAAbilityDenied::NoSafeDestination;
		}
		break;
	}
	case EGOTAAbilityKind::Overdrive:
		if (OverdriveEnd > 0.0 || BurnoutEnd > 0.0)
		{
			return EGOTAAbilityDenied::Cooldown; // its cooldown counts from Burnout's end (a reset cooldown does not skip it)
		}
		break; // self: no target
	case EGOTAAbilityKind::IronArsenal:
	{
		// The form, its target and its cost, all from the server's own state. Refused: nothing spent, no cooldown.
		EGOTAAbilityDenied ArsenalDenied = EGOTAAbilityDenied::None;
		EvaluateArsenal(*Def, bArsenalNear, OutTarget, ArsenalDenied);
		if (ArsenalDenied != EGOTAAbilityDenied::None)
		{
			return ArsenalDenied;
		}
		break;
	}
	default:
		OutTarget = bOppTargetable ? Opp : nullptr;
		break;
	}
	return EGOTAAbilityDenied::None;
}

EGOTAArsenalForm UGOTAHeroAbilityComponent::EvaluateArsenal(const FGOTAAbilityDef& Def, bool bNear, APawn*& OutTarget, EGOTAAbilityDenied& OutDenied) const
{
	OutTarget = nullptr;
	OutDenied = EGOTAAbilityDenied::None;
	const APawn* Owner = Cast<APawn>(GetOwner());
	const UGOTAIronFragmentComponent* Iron = Owner ? Owner->FindComponentByClass<UGOTAIronFragmentComponent>() : nullptr;
	// Inside her own active Iron Dominion every form is free.
	const int32 Have = IsIronFree() ? TNumericLimits<int32>::Max() : Iron ? Iron->GetFragments() : 0;
	if (!Owner)
	{
		OutDenied = EGOTAAbilityDenied::Invalid;
		return EGOTAArsenalForm::None;
	}
	if (IsGuarding())
	{
		// Guard decides Shield; it needs no target.
		if (Have < Def.GuardFragmentCost)
		{
			OutDenied = EGOTAAbilityDenied::Fragments;
		}
		return EGOTAArsenalForm::Shield;
	}
	APawn* Opp = GetOpponentPawn();
	if (!Opp || !GOTAGAS::CanAffect(Owner, Opp)) // hostile, living, not an ally, not Veiled
	{
		OutDenied = EGOTAAbilityDenied::NoTarget;
		return EGOTAArsenalForm::None;
	}
	const float Dist = FVector::Dist2D(Opp->GetActorLocation(), Owner->GetActorLocation());
	if (Dist > Def.FarForm.Range)
	{
		OutDenied = EGOTAAbilityDenied::OutOfRange;
		return EGOTAArsenalForm::None;
	}
	if (!HasLineOfSight(Owner, Opp))
	{
		OutDenied = EGOTAAbilityDenied::NoLineOfSight;
		return EGOTAArsenalForm::None;
	}
	// Distance decides, with hysteresis: from Striker, Spear only past the boundary plus the margin; from Spear, Striker
	// only inside it minus the margin. A target hovering at 3 m does not flicker between forms.
	const bool bNowNear = bNear ? Dist <= Def.FormSwitchDistance + Def.FormHysteresis : Dist < Def.FormSwitchDistance - Def.FormHysteresis;
	const EGOTAArsenalForm Form = bNowNear ? EGOTAArsenalForm::Striker : EGOTAArsenalForm::Spear;
	if (Have < (bNowNear ? Def.NearForm.FragmentCost : Def.FarForm.FragmentCost))
	{
		OutDenied = EGOTAAbilityDenied::Fragments;
	}
	OutTarget = Opp;
	return Form;
}

void UGOTAHeroAbilityComponent::ActivateServer(int32 Slot)
{
	APawn* Target = nullptr;
	const EGOTAAbilityDenied Denied = ValidateServer(Slot, Target);
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	APawn* Owner = Cast<APawn>(GetOwner());
	if (Denied != EGOTAAbilityDenied::None || !Def || !Owner)
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s denied (%s)"), *GetNameSafe(Owner), Def ? *Def->AbilityId.ToString() : TEXT("?"),
			*StaticEnum<EGOTAAbilityDenied>()->GetNameStringByValue(static_cast<int64>(Denied)));
		if (Owner && Owner->IsPlayerControlled())
		{
			Client_Denied(static_cast<uint8>(Slot), Denied);
		}
		return;
	}
	if (Def->MomentumCost > 0.f)
	{
		UStatsComponent* Stats = GetStats();
		if (!Stats || !Stats->ConsumeDivineMomentum(Def->MomentumCost))
		{
			Client_Denied(static_cast<uint8>(Slot), EGOTAAbilityDenied::Momentum);
			return;
		}
	}
	// Iron abilities. Thousand Blades: the form is the server's own guard state at activation and every fragment is
	// spent. Living Arsenal: the form validated above (guard, then distance), at its fixed cost.
	const bool bBlades = Def->Kind == EGOTAAbilityKind::IronBlades;
	const bool bArsenal = Def->Kind == EGOTAAbilityKind::IronArsenal;
	const bool bIron = bBlades || bArsenal;
	CastForm = EGOTAArsenalForm::None;
	if (bArsenal)
	{
		EGOTAAbilityDenied Unused = EGOTAAbilityDenied::None;
		CastForm = EvaluateArsenal(*Def, bArsenalNear, Target, Unused);
		if (CastForm == EGOTAArsenalForm::Striker || CastForm == EGOTAArsenalForm::Spear)
		{
			bArsenalNear = CastForm == EGOTAArsenalForm::Striker;
		}
	}
	bGuardCast = (bBlades && IsGuarding()) || CastForm == EGOTAArsenalForm::Shield;
	const FGOTAAbilityForm* Form = CastForm == EGOTAArsenalForm::Striker ? &Def->NearForm : CastForm == EGOTAArsenalForm::Spear ? &Def->FarForm : nullptr;
	CastFragments = 0;
	// Iron Dominion: inside her own active dome, Thousand Blades and Living Arsenal cost nothing (the volley and the
	// perimeter use her full cap) and Living Arsenal's cooldown is scaled. Decided here, from the server's positions.
	const AGOTAIronDominionZone* FreeDome = bIron ? AGOTAIronDominionZone::FindActiveCovering(Owner) : nullptr;
	if (Def->FragmentCostMin > 0 && FreeDome)
	{
		UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>();
		CastFragments = bArsenal ? (Form ? Form->FragmentCost : Def->GuardFragmentCost) : (Iron ? Iron->GetMaxFragments() : 0);
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s free inside Iron Dominion (%d fragment(s), none spent)"), *GetNameSafe(Owner), *Def->AbilityId.ToString(), CastFragments);
	}
	else if (Def->FragmentCostMin > 0)
	{
		UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>();
		const int32 Cost = bArsenal ? (Form ? Form->FragmentCost : Def->GuardFragmentCost) : (Iron ? Iron->GetFragments() : 0);
		const FString Why = bArsenal ? StaticEnum<EGOTAArsenalForm>()->GetNameStringByValue(static_cast<int64>(CastForm))
			: FString(bGuardCast ? TEXT("Perimeter") : TEXT("Volley"));
		if (!Iron || Cost < Def->FragmentCostMin || !Iron->Spend(Cost, *Why))
		{
			Client_Denied(static_cast<uint8>(Slot), EGOTAAbilityDenied::Fragments);
			bGuardCast = false;
			CastForm = EGOTAArsenalForm::None;
			return;
		}
		CastFragments = Cost;
	}
	if (bBlades && !bGuardCast)
	{
		Target = PickIronBladesTarget(*Def); // may be none: the volley flies straight ahead
	}
	else if (bIron && bGuardCast)
	{
		Target = nullptr; // a guard form is on herself
	}

	bMovingCast = Def->Kind == EGOTAAbilityKind::Overdrive;
	if (bMovingCast)
	{
		Target = nullptr; // on herself
	}
	const double Now = ServerNow();
	// Overdrive's cooldown starts when its Burnout ends: its duration and Burnout come first.
	float Cooldown = (bGuardCast && Def->GuardCooldown > 0.f) ? Def->GuardCooldown
		: bMovingCast ? Def->Cooldown + Def->StatusDuration + Def->BurnoutDuration : Def->Cooldown;
	if (bArsenal && FreeDome)
	{
		Cooldown *= FreeDome->GetArsenalCooldownScale();
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s cooldown x%.2f inside Iron Dominion -> %.1fs"), *GetNameSafe(Owner), *Def->AbilityId.ToString(),
			FreeDome->GetArsenalCooldownScale(), Cooldown);
	}
	CooldownEnd[Slot] = static_cast<float>(Now + Cooldown);
	ActiveSlot = Slot;
	CastTarget = Target;
	const float CastTime = bGuardCast ? Def->GuardCastTime : Form ? Form->CastTime : Def->CastTime;
	CastResolveTime = Now + CastTime;
	CastFinishTime = -1.0;
	CastHitInterval = Form ? Form->HitInterval : Def->HitInterval;
	CastRecovery = bGuardCast ? Def->GuardRecoveryTime : Form ? Form->RecoveryTime : Def->RecoveryTime;
	PendingHits = FMath::Max(1, Def->Kind == EGOTAAbilityKind::MultiHit ? Def->HitCount : (bBlades && !bGuardCast) ? CastFragments : Form ? Form->HitCount : 1);
	NextHitIndex = 0;
	NextHitTime = CastResolveTime;
	HealthAtCastStart = UGOTACombatantObserver::ReadVitals(Owner).Health;
	bCharging = false;
	ChargeHit.Reset();
	BladeAim = Owner->GetActorForwardVector();

	if (bGuardCast)
	{
		// A guard form keeps the Blueprint's guard exactly as it is: no facing, no movement stop, no Attacking/CanMove,
		// and nothing played on the character mesh (any montage there would interrupt Montage_Shield_Block and end it).
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s (%s, guard form%s) cast %.2fs fragments=%d cooldown %.1fs"), *GetNameSafe(Owner), *Def->AbilityId.ToString(),
			*StaticEnum<EGOTAAbilityKind>()->GetNameStringByValue(static_cast<int64>(Def->Kind)), bArsenal ? TEXT(" Shield") : TEXT(""), Def->GuardCastTime, CastFragments, Cooldown);
		Multicast_BeginCast(static_cast<uint8>(Slot), 1);
		return;
	}
	if (bMovingCast)
	{
		// Usable while moving: no facing, no root, no Attacking/CanMove, no AI pause, no body clip. Not interruptible.
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s (%s) cast %.2fs while moving, cooldown %.1fs (%.1fs after Burnout)"), *GetNameSafe(Owner), *Def->AbilityId.ToString(),
			*StaticEnum<EGOTAAbilityKind>()->GetNameStringByValue(static_cast<int64>(Def->Kind)), CastTime, Cooldown, Def->Cooldown);
		Multicast_BeginCast(static_cast<uint8>(Slot), 4);
		return;
	}

	// Face the target; root the caster for the wind-up (the readable tell).
	if (Target)
	{
		FRotator Face = (Target->GetActorLocation() - Owner->GetActorLocation()).Rotation();
		Face.Pitch = 0.f;
		Owner->SetActorRotation(Face);
		if (AController* C = Owner->GetController())
		{
			C->SetControlRotation(Face);
		}
	}
	FGOTABlueprintCombat::SetBool(Owner, TEXT("CanMove"), false);
	FGOTABlueprintCombat::SetBool(Owner, TEXT("Attacking"), true); // visible wind-up: the AI may react to it
	if (AAIController* AIC = Cast<AAIController>(Owner->GetController()))
	{
		AIC->StopMovement();
		if (UBrainComponent* Brain = AIC->GetBrainComponent())
		{
			Brain->PauseLogic(TEXT("GOTA ability"));
		}
	}
	if (ACharacter* Char = Cast<ACharacter>(Owner))
	{
		Char->GetCharacterMovement()->StopMovementImmediately();
	}
	const FString IronInfo = !bIron ? FString() : bArsenal
		? FString::Printf(TEXT(" form=%s dist=%.0f fragments=%d cooldown %.1fs"), *StaticEnum<EGOTAArsenalForm>()->GetNameStringByValue(static_cast<int64>(CastForm)),
			Target ? FVector::Dist2D(Target->GetActorLocation(), Owner->GetActorLocation()) : -1.f, CastFragments, Cooldown)
		: FString::Printf(TEXT(" fragments=%d cooldown %.1fs"), CastFragments, Cooldown);
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s (%s) cast %.2fs target=%s momentum-%.0f%s"), *GetNameSafe(Owner), *Def->AbilityId.ToString(),
		*StaticEnum<EGOTAAbilityKind>()->GetNameStringByValue(static_cast<int64>(Def->Kind)), CastTime, *GetNameSafe(Target), Def->MomentumCost, *IronInfo);
	Multicast_BeginCast(static_cast<uint8>(Slot), CastForm == EGOTAArsenalForm::Striker ? 2 : CastForm == EGOTAArsenalForm::Spear ? 3 : 0);
}

// ============================================================================ server: timeline

void UGOTAHeroAbilityComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bInputBound)
	{
		TryBindLocalInput();
	}
	ApplyMovementStatusLocally();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		TickServer(DeltaTime);
	}
}

void UGOTAHeroAbilityComponent::TickServer(float DeltaTime)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	const double Now = ServerNow();
	if (!Owner)
	{
		return;
	}

	// Status expiry + Unbreakable refund (through the Blueprint's own Heal: health keeps one authority).
	if (ActiveStatus != EGOTAStatus::None && Now >= StatusEnd)
	{
		ApplyStatus(EGOTAStatus::None, 0.f, 0.f, nullptr);
	}
	// Shield, incoming-damage correction for Blueprint hits, Unbreakable refund: one pass over this frame's health loss.
	TickDefense(Owner);
	TickOverdrive(Now);
	const float Health = UGOTACombatantObserver::ReadVitals(Owner).Health;
	const bool bUnbreakable = IsUnbreakable();

	// Frozen shatters on the first real hit (a status tick is not a hit: IgnoreHealthLoss discounts it).
	if (GOTAGAS::HasStatus(Owner, EGOTAStatus::Frozen))
	{
		const float HealthNow = UGOTACombatantObserver::ReadVitals(Owner).Health;
		if (FrozenTrackedHealth >= 0.f && HealthNow < FrozenTrackedHealth - 0.5f && HealthNow > 0.f)
		{
			if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(Owner))
			{
				UE_LOG(LogGOTAAbility, Log, TEXT("%s: Frozen shattered by a hit (%.1f -> %.1f)"), *GetNameSafe(Owner), FrozenTrackedHealth, HealthNow);
				ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(GOTATags::Status_Frozen));
			}
			FrozenTrackedHealth = -1.f;
		}
		else
		{
			FrozenTrackedHealth = HealthNow; // a heal raises the line too
		}
	}
	else
	{
		FrozenTrackedHealth = -1.f;
	}

	// AI momentum from landed hits. Only a duel fighter has momentum to gain: a plain Horde enemy that merely carries a
	// status skips this, and with it a combat-target search every frame.
	if (UGOTADuelFighterComponent* Fighter = Owner->IsPlayerControlled() ? nullptr : Owner->FindComponentByClass<UGOTADuelFighterComponent>())
	{
		if (APawn* Opp = GetOpponentPawn())
		{
			const float OppHealth = UGOTACombatantObserver::ReadVitals(Opp).Health;
			if (AITrackedOpponentHealth >= 0.f && OppHealth < AITrackedOpponentHealth - 0.5f && IsRoundLive())
			{
				Fighter->GrantMomentum(Fighter->HitLandedMomentum, TEXT("AI hit landed"));
			}
			AITrackedOpponentHealth = OppHealth;
		}
	}

	// Living Arsenal: what the next press would make, from the server's own state, for the owner's HUD. The hysteresis
	// memory follows it, so the preview and the cast agree.
	for (int32 i = 0; i < GetNumAbilities(); ++i)
	{
		const FGOTAAbilityDef& Arsenal = AbilitySet->Abilities[i];
		if (Arsenal.Kind != EGOTAAbilityKind::IronArsenal)
		{
			continue;
		}
		APawn* PreviewTarget = nullptr;
		EGOTAAbilityDenied PreviewDenied = EGOTAAbilityDenied::None;
		const EGOTAArsenalForm Next = EvaluateArsenal(Arsenal, bArsenalNear, PreviewTarget, PreviewDenied);
		if (Next == EGOTAArsenalForm::Striker || Next == EGOTAArsenalForm::Spear)
		{
			bArsenalNear = Next == EGOTAArsenalForm::Striker;
		}
		ArsenalPreview = Next;
		if (Next != LastLoggedPreview)
		{
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: ARSENAL next %s (target %s, dist %.0f)"), *GetNameSafe(Owner),
				*StaticEnum<EGOTAArsenalForm>()->GetNameStringByValue(static_cast<int64>(Next)), *GetNameSafe(PreviewTarget),
				PreviewTarget ? FVector::Dist2D(PreviewTarget->GetActorLocation(), Owner->GetActorLocation()) : -1.f);
			LastLoggedPreview = Next;
		}
		break;
	}

	if (ActiveSlot == INDEX_NONE)
	{
		TickAI(Now);
		return;
	}
	const FGOTAAbilityDef* Def = GetAbility(ActiveSlot);
	if (!Def || !IsRoundLive() || IsOwnerDead())
	{
		CancelCastServer(TEXT("round over"));
		return;
	}

	// Interrupt: hit during the wind-up (before the first resolve).
	if (Def->bInterruptible && !bGuardCast && !bMovingCast && NextHitIndex == 0 && Now < CastResolveTime && !bUnbreakable && !GOTAGAS::HasTag(Owner, GOTATags::Immunity_Interrupt)
		&& Health < HealthAtCastStart - 0.5f)
	{
		CancelCastServer(TEXT("interrupted"));
		return;
	}

	if (bCharging)
	{
		ACharacter* Char = Cast<ACharacter>(Owner);
		APawn* Opp = GetOpponentPawn();
		if (Opp && !ChargeHit.Contains(Opp))
		{
			const float Reach = (Char ? Char->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.f) + 90.f;
			if (FVector::Dist2D(Opp->GetActorLocation(), Owner->GetActorLocation()) <= Reach)
			{
				ChargeHit.Add(Opp);
				const bool bLanded = DealDamage(Opp, *Def, Def->Damage);
				if (bLanded)
				{
					Knockback(Opp, Def->Magnitude, 300.f);
				}
				Multicast_Impact(static_cast<uint8>(ActiveSlot), Opp->GetActorLocation(), Opp, 0);
				bCharging = false;
				if (Char)
				{
					Char->GetCharacterMovement()->StopMovementImmediately();
				}
			}
		}
		if (bCharging && Now >= ChargeEndTime)
		{
			LogMissedResolve(*Def);
			bCharging = false; // ran out of charge (missed)
			// Stop at the end of the dash ("up to Range"); otherwise the launch velocity slides the caster on.
			if (ACharacter* Dasher = Cast<ACharacter>(Owner))
			{
				Dasher->GetCharacterMovement()->StopMovementImmediately();
			}
			Multicast_Impact(static_cast<uint8>(ActiveSlot), Owner->GetActorLocation(), nullptr, 0);
		}
		if (!bCharging && CastFinishTime < 0.0)
		{
			CastFinishTime = Now + Def->RecoveryTime;
		}
	}
	else if (PendingHits > 0 && Now >= NextHitTime)
	{
		ResolveServer(ActiveSlot, NextHitIndex);
		++NextHitIndex;
		--PendingHits;
		NextHitTime = Now + CastHitInterval; // the ability's own, or its form's
		if (PendingHits == 0 && !bCharging)
		{
			CastFinishTime = Now + CastRecovery; // the ability's own, its form's, or its guard form's
		}
	}

	if (CastFinishTime >= 0.0 && Now >= CastFinishTime && !bCharging)
	{
		FinishCastServer(ActiveSlot);
	}
}

void UGOTAHeroAbilityComponent::SetShieldPoolValue(float Value)
{
	ShieldPool = FMath::Max(0.f, Value);
	if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(GetOwner()))
	{
		ASC->SetShieldPool(ShieldPool); // replicated for every HUD
		ASC->SetShieldBaseMaxHealth(ShieldPool > 0.f ? ShieldBaseMax : 0.f);
	}
}

void UGOTAHeroAbilityComponent::TickDefense(APawn* Owner)
{
	UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(Owner);
	if (!DS)
	{
		return;
	}
	const bool bAlive = !UGOTACombatantObserver::IsCombatantDefeated(Owner) && UGOTACombatantObserver::ReadVitals(Owner).Health > 0.f;

	// 1. Shield start, stronger refill, end. The pool is over-health in the Blueprint damage system: MaxHealth and
	// Health both rise by it, and MaxHealth falls as it is used, so heals can never refill it and a hit bigger than
	// shield + health still kills (the Blueprint's own rule).
	const bool bShielded = GOTAGAS::HasStatus(Owner, EGOTAStatus::Shielded);
	const float Granted = bShielded ? GOTAGAS::GetStatusMagnitude(Owner, EGOTAStatus::Shielded) : 0.f;
	if (bShielded && bAlive && (!bShieldActive || Granted > ShieldGranted + KINDA_SMALL_NUMBER))
	{
		const FGOTACombatantVitals V = UGOTACombatantObserver::ReadVitals(Owner);
		if (!bShieldActive)
		{
			ShieldBaseMax = V.MaxHealth;
		}
		const float Add = FMath::Max(0.f, Granted - ShieldPool);
		SetShieldPoolValue(Granted);
		ShieldGranted = Granted;
		bShieldActive = true;
		FGOTABlueprintCombat::SetNumber(DS, TEXT("MaxHealth"), ShieldBaseMax + ShieldPool);
		FGOTABlueprintCombat::SetNumber(DS, TEXT("Health"), V.Health + Add);
		if (DefenseTrackedHealth >= 0.f)
		{
			DefenseTrackedHealth += Add; // not a heal to correct for
		}
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: shield up %.1f (health %.1f/%.1f + shield)"), *GetNameSafe(Owner), ShieldPool, V.Health, ShieldBaseMax);
	}
	else if (!bShielded && bShieldActive)
	{
		// Expired, broken, cleared by death or reset: take the unused pool back off the Blueprint's health.
		const float Left = ShieldPool;
		if (bAlive)
		{
			const float H = UGOTACombatantObserver::ReadVitals(Owner).Health;
			FGOTABlueprintCombat::SetNumber(DS, TEXT("Health"), FMath::Max(1.f, H - Left));
			FGOTABlueprintCombat::SetNumber(DS, TEXT("MaxHealth"), ShieldBaseMax);
			if (DefenseTrackedHealth >= 0.f)
			{
				DefenseTrackedHealth -= FMath::Min(Left, H - 1.f);
			}
		}
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: shield ended with %.1f left%s"), *GetNameSafe(Owner), Left, bAlive ? TEXT("") : TEXT(" (defeated)"));
		bShieldActive = false;
		ShieldGranted = 0.f;
		SetShieldPoolValue(0.f);
	}

	// 2. This frame's health loss through every defence, in order: incoming multiplier (Blueprint hits only; C++ damage
	// arrived already scaled), shield, Unbreakable refund.
	const float HealthNow = UGOTACombatantObserver::ReadVitals(Owner).Health;
	// Overdrive's health cost is a price, not damage: no shield, Fortified or Unbreakable takes any of it.
	const float CostPart = (bAlive && DefenseTrackedHealth >= 0.f) ? FMath::Clamp(DefenseTrackedHealth - HealthNow, 0.f, PendingCostLoss) : 0.f;
	PendingCostLoss = 0.f;
	if (bAlive && DefenseTrackedHealth >= 0.f && HealthNow < DefenseTrackedHealth - CostPart - 0.01f)
	{
		const float Loss = DefenseTrackedHealth - CostPart - HealthNow;
		const float Prescaled = FMath::Min(Loss, PendingScaledLoss);
		const float BlueprintLoss = Loss - Prescaled;
		float Refund = 0.f;
		float Extra = 0.f;
		const float Incoming = GOTAGAS::GetIncomingDamageMultiplier(Owner);
		if (BlueprintLoss > 0.01f && Incoming < 0.999f)
		{
			Refund += BlueprintLoss * (1.f - Incoming);
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: incoming x%.2f on a Blueprint hit: %.1f -> %.1f (refund %.1f)"), *GetNameSafe(Owner), Incoming,
				BlueprintLoss, BlueprintLoss * Incoming, BlueprintLoss * (1.f - Incoming));
		}
		else if (BlueprintLoss > 0.01f && Incoming > 1.001f)
		{
			Extra = BlueprintLoss * (Incoming - 1.f);
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: incoming x%.2f on a Blueprint hit: %.1f -> %.1f (extra %.1f)"), *GetNameSafe(Owner), Incoming,
				BlueprintLoss, BlueprintLoss * Incoming, Extra);
			// Already final: not scaled again, not a hit (no stagger, no interrupt), credited to the last damager. Its health
			// loss is counted right here (shield, Unbreakable), and the tracked health below already includes it.
			const UStatsComponent* Stats = GetStats();
			const float Before = UGOTACombatantObserver::ReadVitals(Owner).Health;
			FGOTABlueprintCombat::ApplyDamage(Owner, Stats ? Stats->GetRecentDamager(1.f) : nullptr, Extra, false, false, TEXT("None"), false, false);
			Extra = FMath::Max(0.f, Before - UGOTACombatantObserver::ReadVitals(Owner).Health);
		}
		float Remaining = Loss - Refund + Extra;
		if (bShieldActive && ShieldPool > 0.f && Remaining > 0.f)
		{
			const float Absorbed = FMath::Min(ShieldPool, Remaining);
			const float Seen = Remaining;
			SetShieldPoolValue(ShieldPool - Absorbed);
			Remaining -= Absorbed;
			FGOTABlueprintCombat::SetNumber(DS, TEXT("MaxHealth"), ShieldBaseMax + ShieldPool);
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: shield absorbed %.1f of %.1f (%.1f left)"), *GetNameSafe(Owner), Absorbed, Seen, ShieldPool);
			if (ShieldPool <= 0.01f)
			{
				UE_LOG(LogGOTAAbility, Log, TEXT("%s: shield broken"), *GetNameSafe(Owner));
				if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(Owner))
				{
					FGameplayCueParameters BreakCue;
					BreakCue.Location = Owner->GetActorLocation();
					ASC->ExecuteGameplayCue(GOTATags::Cue_ShieldBroken, BreakCue);
					ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(GOTATags::Status_Shielded)); // ends next tick
				}
			}
		}
		float UnbreakableMagnitude = 0.f;
		if (Remaining > 0.01f && IsUnbreakable(&UnbreakableMagnitude))
		{
			const float UnbreakableRefund = Remaining * FMath::Clamp(UnbreakableMagnitude, 0.f, 0.9f);
			Refund += UnbreakableRefund;
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: Unbreakable absorbed %.1f of %.1f"), *GetNameSafe(Owner), UnbreakableRefund, Remaining);
		}
		if (Refund > 0.f)
		{
			FGOTABlueprintCombat::Call(DS, TEXT("Heal"), nullptr, FString(), Refund); // through the Blueprint's own Heal
		}
	}
	PendingScaledLoss = 0.f;
	DefenseTrackedHealth = bAlive ? UGOTACombatantObserver::ReadVitals(Owner).Health : -1.f;
	if (bShieldActive && bAlive)
	{
		if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(Owner))
		{
			ASC->SetShieldedHealth(DefenseTrackedHealth - ShieldPool); // what the health bar shows while shielded
		}
	}
}

void UGOTAHeroAbilityComponent::ResolveServer(int32 Slot, int32 HitIndex)
{
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	APawn* Owner = Cast<APawn>(GetOwner());
	ACharacter* Char = Cast<ACharacter>(Owner);
	if (!Def || !Owner)
	{
		return;
	}
	APawn* Target = CastTarget.Get();
	TArray<APawn*> Hit;
	FVector FxLoc = Owner->GetActorLocation() + Owner->GetActorForwardVector() * FMath::Min(Def->Range, 200.f);

	switch (Def->Kind)
	{
	case EGOTAAbilityKind::MeleeArc:
	case EGOTAAbilityKind::MultiHit:
	{
		// Keep facing the target between strikes (a fast combo tracks; a heavy cleave does not).
		if (Def->Kind == EGOTAAbilityKind::MultiHit && Target && GetOpponentPawn() == Target)
		{
			FRotator Face = (Target->GetActorLocation() - Owner->GetActorLocation()).Rotation();
			Face.Pitch = 0.f;
			Owner->SetActorRotation(Face);
		}
		// A striking ability's status (Mind Spike: Stunned) lands with the strike, on the last strike of a combo, and only
		// on enemies the damage actually reached (a blocked or veiled strike carries nothing).
		bStatusOnLand = Def->Status != EGOTAStatus::None && Def->StatusDuration > 0.f
			&& (Def->Kind == EGOTAAbilityKind::MeleeArc || HitIndex >= FMath::Max(1, Def->HitCount) - 1);
		DamageInArc(*Def, Def->Range, Def->ArcDegrees, 0.f, false, Hit);
		bStatusOnLand = false;
		if (Hit.Num() > 0)
		{
			FxLoc = Hit[0]->GetActorLocation();
		}
		break;
	}
	case EGOTAAbilityKind::AreaBurst:
	{
		DamageInArc(*Def, Def->Radius, 360.f, Def->Radius, true, Hit);
		for (APawn* P : Hit)
		{
			if (Def->Magnitude > 0.f)
			{
				Knockback(P, Def->Magnitude, 250.f);
			}
		}
		FxLoc = Owner->GetActorLocation() - FVector(0.f, 0.f, Char ? Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f);
		break;
	}
	case EGOTAAbilityKind::Aura:
	{
		DamageInArc(*Def, Def->Radius, 360.f, Def->Radius, true, Hit);
		for (APawn* P : Hit)
		{
			ApplyDefStatus(P, *Def, Owner);
		}
		FxLoc = Owner->GetActorLocation();
		// Milestone E: the area stays dangerous (World Burn). The zone carries the element only; its damage is the burn.
		if (Def->ZoneDuration > 0.f)
		{
			FGOTAEffectPayload ZonePayload;
			ZonePayload.Label = Def->AbilityId;
			ZonePayload.Element = Def->Element;
			GOTAGAS::SpawnZone(Owner, Owner->GetActorLocation(), ZonePayload, Def->Radius, Def->ZoneDuration, Def->ZoneInterval, Def->ImpactFX.LoadSynchronous(), Def->FXScale);
		}
		break;
	}
	case EGOTAAbilityKind::SelfGuard:
	{
		if (Def->bCleansesControl)
		{
			// Break free: crowd control and slows end now (the recovery immunity follows a hard CC as usual).
			if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(Owner))
			{
				FGameplayTagContainer Control;
				Control.AddTag(GOTATags::Status_Stunned);
				Control.AddTag(GOTATags::Status_Frozen);
				Control.AddTag(GOTATags::Status_Chilled);
				Control.AddTag(GOTATags::Status_Slowed);
				const int32 Removed = ASC->RemoveActiveEffectsWithGrantedTags(Control);
				UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s cleansed %d control effect(s)"), *GetNameSafe(Owner), *Def->AbilityId.ToString(), Removed);
			}
		}
		ApplyDefStatus(Cast<APawn>(Owner), *Def, Owner);
		FxLoc = Owner->GetActorLocation();
		break;
	}
	case EGOTAAbilityKind::Teleport:
	{
		FVector Dest;
		FRotator Rot;
		APawn* LiveTarget = (Target && GetOpponentPawn() == Target) ? Target : nullptr;
		if (FindTeleportDestination(LiveTarget, Def->Range, Dest, Rot))
		{
			const FVector From = Owner->GetActorLocation();
			Owner->TeleportTo(Dest, Rot, false, false);
			if (AController* C = Owner->GetController())
			{
				C->SetControlRotation(Rot);
			}
			Multicast_Impact(static_cast<uint8>(Slot), From, nullptr, 0); // departure puff
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: teleport %s -> %s"), *GetNameSafe(Owner), *From.ToCompactString(), *Dest.ToCompactString());
			if (Def->StatusDuration > 0.f && Def->Status != EGOTAStatus::None)
			{
				ApplyDefStatus(Owner, *Def, Owner);
			}
			if (Def->Damage > 0.f)
			{
				DamageInArc(*Def, Def->Radius > 0.f ? Def->Radius : 220.f, 360.f, 0.f, true, Hit);
			}
		}
		else
		{
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: teleport destination became invalid — no move"), *GetNameSafe(Owner));
		}
		FxLoc = Owner->GetActorLocation();
		break;
	}
	case EGOTAAbilityKind::Pull:
	{
		// Re-validate at resolve: the target may have moved behind cover or out of range during the cast.
		APawn* Opp = GetOpponentPawn();
		const UGOTAHeroAbilityComponent* OppAb = Opp ? Opp->FindComponentByClass<UGOTAHeroAbilityComponent>() : nullptr;
		if (Opp && Opp == Target && !(OppAb && OppAb->IsUntargetable())
			&& FVector::Dist(Opp->GetActorLocation(), Owner->GetActorLocation()) <= Def->Range * 1.15f && HasLineOfSight(Owner, Opp))
		{
			DealDamage(Opp, *Def, Def->Damage);
			if (ACharacter* Victim = Cast<ACharacter>(Opp))
			{
				FVector ToCaster = Owner->GetActorLocation() - Opp->GetActorLocation();
				ToCaster.Z = 0.f;
				const float Dist = ToCaster.Size();
				const FVector Dir = ToCaster.GetSafeNormal();
				// Speed scaled so the pull ends roughly in front of the caster, not inside it.
				const float Speed = FMath::Clamp((Dist - 230.f) * 1.9f, 0.f, Def->Magnitude);
				Victim->LaunchCharacter(Dir * Speed + FVector(0.f, 0.f, 220.f), true, true);
			}
			Hit.Add(Opp);
			FxLoc = Opp->GetActorLocation();
		}
		else
		{
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: pull target lost (range/LOS/untargetable) — fizzled"), *GetNameSafe(Owner));
		}
		break;
	}
	case EGOTAAbilityKind::IronBlades:
	{
		if (!bGuardCast)
		{
			FireIronBlade(*Def, HitIndex); // each blade is a delivery projectile: its own hit, block, dodge and impact
			return;
		}
		// Perimeter: one charge per spent fragment for GuardDuration, and Shielded against melee for the same time.
		if (UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>())
		{
			Iron->StartPerimeter(CastFragments, Def->GuardDuration, Def->GuardRadius);
		}
		if (Def->GuardShieldPerFragment > 0.f)
		{
			ApplyStatusTo(Owner, EGOTAStatus::Shielded, Def->GuardDuration, Def->GuardShieldPerFragment * CastFragments, Owner);
		}
		return;
	}
	case EGOTAAbilityKind::IronArsenal:
	{
		if (CastForm == EGOTAArsenalForm::Shield)
		{
			// Forged plate: the existing status on herself, and reflection on her plain blocks of melee for as long.
			if (Def->GuardStatus != EGOTAStatus::None)
			{
				ApplyStatusTo(Owner, Def->GuardStatus, Def->GuardDuration, Def->GuardStatusMagnitude, Owner);
			}
			if (UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>())
			{
				Iron->StartReflect(Def->GuardDuration, Def->GuardReflectFraction);
			}
			return;
		}
		ResolveArsenal(*Def, HitIndex);
		return;
	}
	case EGOTAAbilityKind::Overdrive:
		StartOverdrive(*Def, Slot);
		FxLoc = Owner->GetActorLocation();
		break;
	case EGOTAAbilityKind::IronDominion:
		StartDominion(*Def);
		FxLoc = Owner->GetActorLocation();
		break;
	case EGOTAAbilityKind::Charge:
	{
		FVector Dir = Owner->GetActorForwardVector();
		if (Target)
		{
			Dir = (Target->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
			Owner->SetActorRotation(Dir.Rotation());
		}
		ChargeDir = Dir;
		ChargeStart = Owner->GetActorLocation();
		bCharging = true;
		// Timed from the real launch: a frame stall can delay it past the scheduled resolve.
		ChargeEndTime = ServerNow() + Def->HitInterval;
		if (Char)
		{
			const float Speed = Def->Range / FMath::Max(Def->HitInterval, 0.1f);
			Char->LaunchCharacter(Dir * Speed, true, false);
		}
		// Charge impact is resolved per-frame in TickServer.
		Multicast_Impact(static_cast<uint8>(Slot), Owner->GetActorLocation(), nullptr, 255); // launch cue (255 = no impact kick)
		return;
	}
	}
	if (Hit.Num() == 0 && Def->Damage > 0.f
		&& (Def->Kind == EGOTAAbilityKind::MeleeArc || Def->Kind == EGOTAAbilityKind::MultiHit
			|| Def->Kind == EGOTAAbilityKind::AreaBurst || Def->Kind == EGOTAAbilityKind::Aura))
	{
		LogMissedResolve(*Def);
	}
	Multicast_Impact(static_cast<uint8>(Slot), FxLoc, Hit.Num() > 0 ? Hit[0] : nullptr, static_cast<uint8>(HitIndex));
}

APawn* UGOTAHeroAbilityComponent::PickIronBladesTarget(const FGOTAAbilityDef& Def) const
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner)
	{
		return nullptr;
	}
	const FVector Origin = Owner->GetActorLocation();
	const FVector Fwd = Owner->GetActorForwardVector().GetSafeNormal2D();
	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Def.ArcDegrees, 1.f, 360.f) * 0.5f));
	APawn* Best = nullptr;
	bool bBestExposed = false;
	float BestDist = TNumericLimits<float>::Max();
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* P = *It;
		if (!GOTAGAS::CanAffect(Owner, P)) // hostile, living, not an ally, not Veiled
		{
			continue;
		}
		FVector To = P->GetActorLocation() - Origin;
		To.Z = 0.f;
		const float Dist = To.Size();
		if (Dist > Def.Range || (Dist > 1.f && FVector::DotProduct(To / Dist, Fwd) < CosHalf) || !HasLineOfSight(Owner, P))
		{
			continue;
		}
		const bool bExposed = GOTAGAS::HasStatus(P, EGOTAStatus::Vulnerable); // Iron Sense: an exposed target first
		if ((bExposed && !bBestExposed) || (bExposed == bBestExposed && Dist < BestDist))
		{
			Best = P;
			bBestExposed = bExposed;
			BestDist = Dist;
		}
	}
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s volley target %s%s"), *GetNameSafe(Owner), *Def.AbilityId.ToString(), *GetNameSafe(Best),
		Best ? (bBestExposed ? TEXT(" (exposed)") : TEXT("")) : TEXT(" (none: straight ahead)"));
	return Best;
}

void UGOTAHeroAbilityComponent::FireIronBlade(const FGOTAAbilityDef& Def, int32 HitIndex)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner)
	{
		return;
	}
	// Alternate the launch point left and right of her, a little ahead and at chest height.
	const FVector Side = Owner->GetActorRightVector() * ((HitIndex % 2 == 0) ? 35.f : -35.f);
	const FVector From = Owner->GetActorLocation() + Owner->GetActorForwardVector() * 50.f + Side + FVector(0.f, 0.f, 30.f);
	APawn* Target = CastTarget.Get();
	if (Target && GOTAGAS::CanAffect(Owner, Target))
	{
		BladeAim = (Target->GetActorLocation() - From).GetSafeNormal(); // each blade aims where the target is now
	}
	FGOTAEffectPayload Payload;
	Payload.Label = Def.AbilityId;
	Payload.Damage = Def.Damage;
	Payload.Element = Def.Element;
	Payload.bCanBeBlocked = Def.bCanBeBlocked;
	Payload.HitResponse = Def.HitResponse;
	Payload.bInterrupts = false; // no stagger: a stream of small blades must not stun-lock
	GOTAGAS::FireProjectile(Owner, From, BladeAim, Payload, Def.ProjectileSpeed, Def.ProjectileRadius, Def.Range,
		Def.ProjectileFX.LoadSynchronous(), Def.ImpactFX.LoadSynchronous(), Def.FXScale);
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s blade %d/%d at %s"), *GetNameSafe(Owner), *Def.AbilityId.ToString(), HitIndex + 1, CastFragments, *GetNameSafe(Target));
}

void UGOTAHeroAbilityComponent::ResolveArsenal(const FGOTAAbilityDef& Def, int32 HitIndex)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	const FGOTAAbilityForm& Form = CastForm == EGOTAArsenalForm::Spear ? Def.FarForm : Def.NearForm;
	if (!Owner || (CastForm != EGOTAArsenalForm::Striker && CastForm != EGOTAArsenalForm::Spear))
	{
		return;
	}
	APawn* Target = CastTarget.Get();
	if (Target && GOTAGAS::CanAffect(Owner, Target))
	{
		// Keep facing the target between strikes.
		FRotator Face = (Target->GetActorLocation() - Owner->GetActorLocation()).Rotation();
		Face.Pitch = 0.f;
		Owner->SetActorRotation(Face);
	}
	// This strike, through the ability's own damage path (DealDamage: scaling, element, attribution, momentum).
	FGOTAAbilityDef Strike = Def;
	Strike.Damage = Form.Damage;
	Strike.HitResponse = HitIndex >= Form.HitCount - 1 ? Def.HitResponse : Form.EarlyHitResponse;
	TArray<APawn*> Hit;
	const TCHAR* FormName = CastForm == EGOTAArsenalForm::Spear ? TEXT("Spear") : TEXT("Striker");
	if (CastForm == EGOTAArsenalForm::Striker)
	{
		DamageInArc(Strike, Form.Range, Form.ArcDegrees, 0.f, false, Hit);
	}
	else
	{
		// Spear: a line Form.Range long and Form.Width wide in front of her. It pierces an exposed target's block.
		const FVector Origin = Owner->GetActorLocation();
		const FVector Fwd = Owner->GetActorForwardVector().GetSafeNormal2D();
		for (TActorIterator<APawn> It(GetWorld()); It; ++It)
		{
			APawn* P = *It;
			if (!GOTAGAS::CanAffect(Owner, P))
			{
				continue;
			}
			const ACharacter* PC = Cast<ACharacter>(P);
			const float TargetRadius = PC ? PC->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.f;
			FVector To = P->GetActorLocation() - Origin;
			const float Vertical = FMath::Abs(To.Z);
			To.Z = 0.f;
			const float Along = FVector::DotProduct(To, Fwd);
			const float Lateral = (To - Fwd * Along).Size();
			if (Along < 0.f || Along > Form.Range + TargetRadius || Lateral > Form.Width * 0.5f + TargetRadius || Vertical > 250.f || !HasLineOfSight(Owner, P))
			{
				continue;
			}
			const bool bExposed = GOTAGAS::HasStatus(P, EGOTAStatus::Vulnerable);
			Strike.bCanBeBlocked = Def.bCanBeBlocked && !bExposed;
			const bool bLanded = DealDamage(P, Strike, Strike.Damage);
			if (bLanded && Form.Magnitude > 0.f)
			{
				Knockback(P, Form.Magnitude, 150.f);
			}
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s Spear %s %s at %.0f (landed=%d%s)"), *GetNameSafe(Owner), *Def.AbilityId.ToString(),
				bLanded ? TEXT("hits") : TEXT("reaches"), *GetNameSafe(P), Along, bLanded ? 1 : 0, bExposed ? TEXT(", exposed: block pierced") : TEXT(""));
			Hit.Add(P);
		}
	}
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s %s strike %d/%d hit %d"), *GetNameSafe(Owner), *Def.AbilityId.ToString(), FormName, HitIndex + 1, Form.HitCount, Hit.Num());
	const FVector FxLoc = Hit.Num() > 0 ? Hit[0]->GetActorLocation() : Owner->GetActorLocation() + Owner->GetActorForwardVector() * FMath::Min(Form.Range, 200.f);
	Multicast_Impact(static_cast<uint8>(ActiveSlot), FxLoc, Hit.Num() > 0 ? Hit[0] : nullptr, static_cast<uint8>(HitIndex));
}

// ============================================================================ server: Iron Dominion

bool UGOTAHeroAbilityComponent::IsIronFree() const
{
	return AGOTAIronDominionZone::FindActiveCovering(Cast<APawn>(GetOwner())) != nullptr;
}

void UGOTAHeroAbilityComponent::StartDominion(const FGOTAAbilityDef& Def)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner)
	{
		return;
	}
	// The existing zone: placed where she stands, harmless for its arm delay, then the dome's rules (AGOTAIronDominionZone).
	FGOTAEffectPayload Strike;
	Strike.Label = Def.AbilityId;
	Strike.Damage = Def.Damage;
	Strike.Element = Def.Element;
	Strike.bCanBeBlocked = Def.bCanBeBlocked;
	Strike.HitResponse = Def.HitResponse;
	Strike.bInterrupts = false; // no stagger, no interrupt: a strike every second must not lock anyone
	AGOTAIronDominionZone* Dome = Cast<AGOTAIronDominionZone>(GOTAGAS::SpawnZone(Owner, Owner->GetActorLocation(), Strike, Def.Radius, Def.ZoneDuration,
		Def.ZoneInterval, nullptr, Def.FXScale, Def.ImpactFX.Get(), Def.ZoneArmDelay, AGOTAIronDominionZone::StaticClass()));
	if (!Dome)
	{
		UE_LOG(LogGOTAAbility, Warning, TEXT("%s: %s could not place its dome"), *GetNameSafe(Owner), *Def.AbilityId.ToString());
		return;
	}
	AGOTAIronDominionZone::ExpireOthers(Owner, Dome);
	// Drawing: preloaded with the set on every peer (LoadAbilitySet), so Get() never loads anything here.
	Dome->ShellMesh = Def.ZoneShellMesh.Get();
	Dome->ShellMaterial = Def.ZoneShellMaterial.Get();
	Dome->ShardMesh = AbilitySet ? AbilitySet->IronFragmentMesh.Get() : nullptr;
	Dome->ShardMaterial = AbilitySet ? AbilitySet->IronFragmentMaterial.Get() : nullptr;
	// Exposure is Iron Sense's own (bosses get its boss value); the slow and the strike scale for bosses with the ability.
	const UGOTAIronFragmentComponent* Iron = Owner->FindComponentByClass<UGOTAIronFragmentComponent>();
	FGOTADominionRules Rules;
	Rules.Slow = Def.Status == EGOTAStatus::Slowed ? Def.Magnitude : 0.f;
	Rules.SlowBoss = Rules.Slow * Def.BossEffectScale;
	Rules.Expose = Def.BonusStatus == EGOTAStatus::Vulnerable ? Def.BonusMagnitude : 0.f;
	Rules.ExposeBoss = Rules.Expose > 0.f ? (Iron ? Iron->ExposeMagnitudeBoss : Rules.Expose * Def.BossEffectScale) : 0.f;
	Rules.BossDamageScale = Def.BossEffectScale;
	Rules.bCapturesProjectiles = Def.bCapturesProjectiles;
	Rules.ArsenalCooldownScale = Def.ArsenalCooldownScale;
	Dome->ConfigureDominion(Rules);
}

// ============================================================================ server: Cybernetic Overdrive

void UGOTAHeroAbilityComponent::StartOverdrive(const FGOTAAbilityDef& Def, int32 Slot)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner)
	{
		return;
	}
	const double Now = ServerNow();
	OverdriveSlot = Slot;
	OverdriveEnd = Now + Def.StatusDuration;
	BurnoutEnd = -1.0;
	// The price is a fraction of her own health as it is now; an active shield is over-health, not hers.
	const float Health = UGOTACombatantObserver::ReadVitals(Owner).Health;
	const float Own = Health - (bShieldActive ? ShieldPool : 0.f);
	PendingHealthCost = FMath::Max(0.f, Own * Def.HealthCostFraction);
	ApplyDefStatus(Owner, Def, Owner); // the existing statuses: Hasted and Empowered
	SetIronRegenScale(Def.FragmentRegenScale, TEXT("overdrive"));
	UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s up for %.1fs: %s x%.2f, %s x%.2f, fragment regeneration x%.1f; cost %.1f (%.0f%% of %.1f)"), *GetNameSafe(Owner),
		Def.StatusDuration, *StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(Def.Status)), Def.Magnitude,
		*StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(Def.BonusStatus)), Def.BonusMagnitude, Def.FragmentRegenScale,
		PendingHealthCost, Def.HealthCostFraction * 100.f, Own);
	if (!TryPayHealthCost())
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s cost waits: she cannot be damaged right now"), *GetNameSafe(Owner));
	}
}

bool UGOTAHeroAbilityComponent::TryPayHealthCost()
{
	APawn* Owner = Cast<APawn>(GetOwner());
	UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(Owner);
	if (!Owner || PendingHealthCost <= 0.f)
	{
		return true;
	}
	if (!DS || FGOTABlueprintCombat::GetBool(DS, TEXT("IsInvincible")))
	{
		return false; // dodge i-frames or Veiled: taken the moment she can be damaged again
	}
	const float Before = UGOTACombatantObserver::ReadVitals(Owner).Health;
	const float Own = Before - (bShieldActive ? ShieldPool : 0.f);
	const float Cost = FMath::Min(PendingHealthCost, Own - 1.f); // never fatal: at least 1 health stays
	if (Cost <= 0.f)
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s cost waived: at %.1f health"), *GetNameSafe(Owner), Own);
		PendingHealthCost = 0.f;
		return true;
	}
	// Her own damage system, as a final amount: unblockable, no interrupt, no incoming multiplier. TakeDamage calls On Damage
	// Response (her hit reaction) when IsInterruptible || ShouldForceInterrupt; a price is not a hit, so for this one call
	// IsInterruptible is held false and then restored exactly. Nothing else of the damage system changes.
	const bool bWasInterruptible = FGOTABlueprintCombat::GetBool(DS, TEXT("IsInterruptible"));
	FGOTABlueprintCombat::SetBool(DS, TEXT("IsInterruptible"), false);
	FGOTABlueprintCombat::ApplyDamage(Owner, Owner, Cost, false, false, TEXT("None"), false, false);
	FGOTABlueprintCombat::SetBool(DS, TEXT("IsInterruptible"), bWasInterruptible);
	const float Took = FMath::Max(0.f, Before - UGOTACombatantObserver::ReadVitals(Owner).Health);
	if (Took <= 0.f)
	{
		return false;
	}
	PendingScaledLoss = FMath::Max(0.f, PendingScaledLoss - Took); // not a C++ hit for the defence pass either
	PendingCostLoss += Took;
	// Not a hit: no cast interrupt, no "hit landed" momentum for anyone, no frozen shatter (the status-tick rule).
	GOTAGAS::OnStatusDamage.Broadcast(Owner, Took);
	PendingHealthCost = 0.f;
	UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s pays %.1f health: %.1f -> %.1f"), *GetNameSafe(Owner), Took, Before, Before - Took);
	return true;
}

void UGOTAHeroAbilityComponent::TickOverdrive(double Now)
{
	if (OverdriveEnd < 0.0 && BurnoutEnd < 0.0)
	{
		return;
	}
	const FGOTAAbilityDef* Def = GetAbility(OverdriveSlot);
	if (!Def || !IsRoundLive() || IsOwnerDead())
	{
		EndOverdrive(!Def ? TEXT("ability set changed") : IsOwnerDead() ? TEXT("defeated") : TEXT("round over"));
		return;
	}
	if (PendingHealthCost > 0.f)
	{
		TryPayHealthCost();
	}
	APawn* Owner = Cast<APawn>(GetOwner());
	if (OverdriveEnd > 0.0 && Now >= OverdriveEnd)
	{
		// Burnout: always follows, for its full length, through the existing statuses.
		OverdriveEnd = -1.0;
		BurnoutEnd = Now + Def->BurnoutDuration;
		if (Def->BurnoutStatus != EGOTAStatus::None)
		{
			ApplyStatusTo(Owner, Def->BurnoutStatus, Def->BurnoutDuration, Def->BurnoutMagnitude, Owner);
		}
		if (Def->BurnoutBonusStatus != EGOTAStatus::None)
		{
			ApplyStatusTo(Owner, Def->BurnoutBonusStatus, Def->BurnoutDuration, Def->BurnoutBonusMagnitude, Owner);
		}
		SetIronRegenScale(0.f, TEXT("burnout"));
		UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s ends: Burnout %.1fs (%s x%.2f, %s x%.2f, no fragment regeneration)"), *GetNameSafe(Owner), Def->BurnoutDuration,
			*StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(Def->BurnoutStatus)), Def->BurnoutMagnitude,
			*StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(Def->BurnoutBonusStatus)), Def->BurnoutBonusMagnitude);
	}
	if (BurnoutEnd > 0.0 && Now >= BurnoutEnd)
	{
		BurnoutEnd = -1.0;
		SetIronRegenScale(1.f, TEXT("burnout over"));
		UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s Burnout over; cooldown %.1fs left"), *GetNameSafe(Owner), GetCooldownRemaining(OverdriveSlot));
		OverdriveSlot = INDEX_NONE;
		PendingHealthCost = 0.f;
	}
}

void UGOTAHeroAbilityComponent::EndOverdrive(const TCHAR* Why)
{
	if (OverdriveEnd < 0.0 && BurnoutEnd < 0.0)
	{
		return;
	}
	// Defeat, round end, reset: everything stops, nothing more is applied. Its statuses go with the fighter's others.
	UE_LOG(LogGOTAAbility, Log, TEXT("OVERDRIVE %s cleared (%s)%s"), *GetNameSafe(GetOwner()), Why, OverdriveEnd > 0.0 ? TEXT(" before Burnout") : TEXT(" during Burnout"));
	OverdriveEnd = BurnoutEnd = -1.0;
	OverdriveSlot = INDEX_NONE;
	PendingHealthCost = 0.f;
	SetIronRegenScale(1.f, Why);
}

void UGOTAHeroAbilityComponent::SetIronRegenScale(float Scale, const TCHAR* Why) const
{
	if (UGOTAIronFragmentComponent* Iron = GetOwner() ? GetOwner()->FindComponentByClass<UGOTAIronFragmentComponent>() : nullptr)
	{
		Iron->SetRegenScale(Scale, Why);
	}
}

void UGOTAHeroAbilityComponent::FinishCastServer(int32 Slot)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	const bool bWasGuard = bGuardCast || bMovingCast;
	bGuardCast = false;
	bMovingCast = false;
	CastFragments = 0;
	CastForm = EGOTAArsenalForm::None;
	if (Owner && bWasGuard)
	{
		// The guard form never touched the Blueprint's flags or movement and played nothing on the body slot (her guard
		// pose may be playing there), so there is nothing to blend out: leave everything exactly as the guard has it.
		ActiveSlot = INDEX_NONE;
		CastResolveTime = CastFinishTime = -1.0;
		PendingHits = 0;
		CastTarget.Reset();
		return;
	}
	if (Owner)
	{
		FGOTABlueprintCombat::SetBool(Owner, TEXT("CanMove"), true);
		FGOTABlueprintCombat::SetBool(Owner, TEXT("Attacking"), false);
		if (AAIController* AIC = Cast<AAIController>(Owner->GetController()))
		{
			if (UBrainComponent* Brain = AIC->GetBrainComponent())
			{
				Brain->ResumeLogic(TEXT("GOTA ability"));
			}
		}
	}
	if (ActiveSlot != INDEX_NONE)
	{
		Multicast_CastCancelled(static_cast<uint8>(ActiveSlot)); // blend the body animation out with control
	}
	ActiveSlot = INDEX_NONE;
	CastResolveTime = CastFinishTime = -1.0;
	PendingHits = 0;
	bCharging = false;
	CastTarget.Reset();
}

void UGOTAHeroAbilityComponent::CancelCastServer(const TCHAR* Why)
{
	if (ActiveSlot == INDEX_NONE)
	{
		return;
	}
	const int32 Slot = ActiveSlot;
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s cancelled (%s)"), *GetNameSafe(GetOwner()), GetAbility(Slot) ? *GetAbility(Slot)->AbilityId.ToString() : TEXT("?"), Why);
	FinishCastServer(Slot);
}

void UGOTAHeroAbilityComponent::ResetAbilities(bool bClearCooldowns)
{
	CancelCastServer(TEXT("reset"));
	EndOverdrive(TEXT("reset"));
	GOTAGAS::ClearDeliveries(GetWorld(), GetOwner()); // projectiles and zones never outlive the round
	ApplyStatus(EGOTAStatus::None, 0.f, 0.f, nullptr);
	if (UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(GetOwner()))
	{
		ASC->ClearStatusEffects();
	}
	if (bClearCooldowns)
	{
		for (float& C : CooldownEnd)
		{
			C = 0.f;
		}
	}
}

// ============================================================================ server: effects

int32 UGOTAHeroAbilityComponent::DamageInArc(const FGOTAAbilityDef& Def, float Range, float ArcDegrees, float Radius, bool bCenteredOnCaster, TArray<APawn*>& OutHit)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner)
	{
		return 0;
	}
	const FVector Origin = Owner->GetActorLocation();
	const FVector Fwd = Owner->GetActorForwardVector().GetSafeNormal2D();
	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(ArcDegrees, 1.f, 360.f) * 0.5f));
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* P = *It;
		if (P == Owner || !UGOTACombatantObserver::FindDamageSystem(P) || UGOTACombatantObserver::IsCombatantDefeated(P))
		{
			continue;
		}
		// Co-op: do not strike another player on the same team. Duel PvP uses a different TeamNumber per slot.
		if (Owner->IsPlayerControlled() && P->IsPlayerControlled())
		{
			auto TeamOf = [](const APawn* Pawn) -> int32
			{
				if (const FIntProperty* TeamProp = FindFProperty<FIntProperty>(Pawn->GetClass(), TEXT("TeamNumber")))
				{
					return TeamProp->GetPropertyValue_InContainer(Pawn);
				}
				return 0;
			};
			if (TeamOf(Owner) == TeamOf(P))
			{
				continue;
			}
		}
		const UGOTAHeroAbilityComponent* Other = P->FindComponentByClass<UGOTAHeroAbilityComponent>();
		if (Other && Other->IsUntargetable())
		{
			continue;
		}
		FVector To = P->GetActorLocation() - Origin;
		const float VerticalGap = FMath::Abs(To.Z);
		To.Z = 0.f;
		const ACharacter* PC = Cast<ACharacter>(P);
		const float TargetRadius = PC ? PC->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.f;
		if (To.Size() > Range + TargetRadius || VerticalGap > 250.f)
		{
			continue;
		}
		if (ArcDegrees < 359.f && To.Size() > TargetRadius && FVector::DotProduct(To.GetSafeNormal(), Fwd) < CosHalf)
		{
			continue;
		}
		if (!HasLineOfSight(Owner, P))
		{
			continue;
		}
		if (Def.Damage > 0.f)
		{
			DealDamage(P, Def, Def.Damage); // blocked hits still count for FX placement
		}
		OutHit.Add(P);
	}
	return OutHit.Num();
}

static int32 GOTAAbilityLandedCount = 0;
static int32 GOTAAbilityMissedCount = 0;

FGOTAAbilityResolveStats GOTAGetAbilityResolveStats()
{
	return { GOTAAbilityLandedCount, GOTAAbilityMissedCount };
}

void UGOTAHeroAbilityComponent::LogMissedResolve(const FGOTAAbilityDef& Def)
{
	++GOTAAbilityMissedCount;
	const APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner || !GetWorld())
	{
		return;
	}
	const APawn* Nearest = nullptr;
	float BestHoriz = TNumericLimits<float>::Max();
	float Vertical = 0.f;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		const APawn* P = *It;
		if (P == Owner || P->IsPlayerControlled() || !UGOTACombatantObserver::FindDamageSystem(P)
			|| UGOTACombatantObserver::IsCombatantDefeated(P))
		{
			continue;
		}
		const FVector Delta = P->GetActorLocation() - Owner->GetActorLocation();
		const float Horiz = FVector(Delta.X, Delta.Y, 0.f).Size();
		if (Horiz < BestHoriz)
		{
			BestHoriz = Horiz;
			Vertical = Delta.Z;
			Nearest = P;
		}
	}
	if (!Nearest || BestHoriz > 800.f)
	{
		return;
	}
	const bool bLos = HasLineOfSight(Owner, Nearest);
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s missed nearest=%s horiz=%.0f vert=%.0f los=%d"),
		*GetNameSafe(Owner), *Def.AbilityId.ToString(), *GetNameSafe(Nearest), BestHoriz, Vertical, bLos ? 1 : 0);
}

bool UGOTAHeroAbilityComponent::DealDamage(APawn* Victim, const FGOTAAbilityDef& Def, float Amount)
{
	if (!Victim || Amount <= 0.f)
	{
		return false;
	}
	// Outgoing (Empowered, Weakened, Dread) and the victim's resistance to this ability's element (status policy).
	const float ElementScale = GOTAGAS::GetElementDamageScale(Victim, Def.Element);
	const float Scaled = Amount * GetOutgoingDamageScale() * ElementScale;
	if (!FMath::IsNearlyEqual(ElementScale, 1.f))
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s element %s x%.2f on %s"), *GetNameSafe(GetOwner()), *Def.AbilityId.ToString(), *Def.Element.ToString(),
			ElementScale, *GetNameSafe(Victim));
	}
	// The victim's own BPC_DamageSystem applies (and may block) the hit: the single health authority.
	const bool bLanded = FGOTABlueprintCombat::ApplyDamage(Victim, GetOwner(), Scaled, Def.bCanBeBlocked, false, Def.HitResponse);
	++GOTAAbilityLandedCount;
	UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s hit %s for %.1f (landed=%d)"), *GetNameSafe(GetOwner()), *Def.AbilityId.ToString(), *GetNameSafe(Victim), Scaled, bLanded ? 1 : 0);
	if (bLanded)
	{
		if (UGOTADuelFighterComponent* Fighter = GetOwner()->FindComponentByClass<UGOTADuelFighterComponent>())
		{
			Fighter->GrantMomentum(Def.bUltimate ? 0.f : 2.f, TEXT("ability hit"));
		}
		// After the impact, never instead of it: a blocked or veiled hit does not ignite.
		ApplyElementStatus(Victim, Def);
		if (bStatusOnLand && !UGOTACombatantObserver::IsCombatantDefeated(Victim))
		{
			ApplyDefStatus(Victim, Def, GetOwner());
		}
		// Milestone D: steal Divine Momentum (as much as the victim has, up to MomentumSteal).
		if (Def.MomentumSteal > 0.f)
		{
			UStatsComponent* VictimStats = Victim->FindComponentByClass<UStatsComponent>();
			UStatsComponent* MyStats = GetStats();
			const float Taken = VictimStats ? FMath::Min(Def.MomentumSteal, VictimStats->GetDivineMomentum()) : 0.f;
			if (Taken > 0.f && MyStats && VictimStats->ConsumeDivineMomentum(Taken))
			{
				MyStats->AddDivineMomentum(Taken);
				UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s stole %.0f momentum from %s"), *GetNameSafe(GetOwner()), *Def.AbilityId.ToString(), Taken, *GetNameSafe(Victim));
			}
		}
	}
	return bLanded;
}

void UGOTAHeroAbilityComponent::ApplyElementStatus(APawn* Victim, const FGOTAAbilityDef& Def)
{
	if (!Def.bInflictsElementStatus || !Def.Element.IsValid() || CVarGOTAElementStatus.GetValueOnGameThread() == 0)
	{
		return;
	}
	// The element's interactions (thaw, extinguish, deep freeze) and status, through the one shared entry point.
	GOTAGAS::ApplyElementOnHit(Victim, Def.Element, GetOwner());
}

void UGOTAHeroAbilityComponent::ApplyStatusTo(APawn* Victim, EGOTAStatus Status, float Duration, float Magnitude, AActor* Source)
{
	if (!Victim || !Victim->HasAuthority())
	{
		return;
	}
	// Burning asks nothing of this component (no walk speed, no refund, no targeting rule), so a victim without one
	// is not given one: a burning Horde enemy carries its ability system and nothing that ticks every frame.
	if (Status == EGOTAStatus::Burning && Duration > 0.f && GOTAGAS::OwnsStatus(Status) && !Victim->FindComponentByClass<UGOTAHeroAbilityComponent>())
	{
		GOTAGAS::ApplyStatus(Victim, Status, Duration, Magnitude, Source);
		return;
	}
	if (UGOTAHeroAbilityComponent* Comp = EnsureOn(Victim))
	{
		Comp->ApplyStatus(Status, Duration, Magnitude, Source);
	}
}

UGOTAHeroAbilityComponent* UGOTAHeroAbilityComponent::EnsureOn(APawn* Pawn)
{
	UGOTAHeroAbilityComponent* Comp = Pawn ? Pawn->FindComponentByClass<UGOTAHeroAbilityComponent>() : nullptr;
	if (!Comp && Pawn && Pawn->HasAuthority())
	{
		Comp = NewObject<UGOTAHeroAbilityComponent>(Pawn, TEXT("GOTAHeroAbilities"));
		Comp->RegisterComponent();
	}
	return Comp;
}

void UGOTAHeroAbilityComponent::IgnoreHealthLoss(const APawn* Whose, float Amount)
{
	if (Whose == GetOwner())
	{
		if (HealthAtCastStart >= 0.f)
		{
			HealthAtCastStart -= Amount;
		}
		if (FrozenTrackedHealth >= 0.f)
		{
			FrozenTrackedHealth -= Amount; // a burn tick does not shatter ice
		}
	}
	else if (AITrackedOpponentHealth >= 0.f && Whose == GetOpponentPawn())
	{
		AITrackedOpponentHealth -= Amount;
	}
}

void UGOTAHeroAbilityComponent::Knockback(APawn* Victim, float Speed, float Up)
{
	ACharacter* Char = Cast<ACharacter>(Victim);
	if (!Char || Speed <= 0.f)
	{
		return;
	}
	FVector Dir = Victim->GetActorLocation() - GetOwner()->GetActorLocation();
	Dir.Z = 0.f;
	Char->LaunchCharacter(Dir.GetSafeNormal() * Speed + FVector(0.f, 0.f, Up), true, true);
}

bool UGOTAHeroAbilityComponent::HasLineOfSight(const AActor* A, const AActor* B) const
{
	if (!A || !B || !GetWorld())
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(GOTAAbilityLOS), false, A);
	Params.AddIgnoredActor(B);
	TArray<AActor*> Attached;
	A->GetAttachedActors(Attached);
	B->GetAttachedActors(Attached, false);
	Params.AddIgnoredActors(Attached);
	const FVector From = A->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	const FVector To = B->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	// Walls and arena geometry only: fighters, weapons and bodies never count as cover.
	return !GetWorld()->LineTraceTestByChannel(From, To, ECC_WorldStatic, Params);
}

static void TeleportDebug(const TCHAR* Why, const FVector& C)
{
	if (CVarGOTAAbilityAnimDebug.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("teleport candidate %s rejected: %s"), *C.ToCompactString(), Why);
	}
}

bool UGOTAHeroAbilityComponent::FindTeleportDestination(APawn* Target, float Range, FVector& OutLocation, FRotator& OutRotation) const
{
	APawn* Owner = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return false;
	}
	const FVector From = Owner->GetActorLocation();
	TArray<FVector> Candidates;
	if (Target)
	{
		const FVector T = Target->GetActorLocation();
		FVector Away = (T - From).GetSafeNormal2D();
		if (Away.IsNearlyZero())
		{
			Away = Target->GetActorForwardVector();
		}
		const FVector Side = FVector::CrossProduct(Away, FVector::UpVector);
		Candidates.Add(T + Away * 150.f);                 // behind the target
		Candidates.Add(T + (Away + Side).GetSafeNormal() * 150.f);
		Candidates.Add(T + (Away - Side).GetSafeNormal() * 150.f);
		Candidates.Add(T + Side * 160.f);
		Candidates.Add(T - Side * 160.f);
	}
	else
	{
		const FVector Fwd = Owner->GetActorForwardVector().GetSafeNormal2D();
		Candidates.Add(From + Fwd * Range * 0.7f);
		Candidates.Add(From + Fwd * Range * 0.45f);
	}
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	for (FVector C : Candidates)
	{
		if (FVector::Dist2D(C, From) > Range + 200.f)
		{
			{ TeleportDebug(TEXT("too far"), C); continue; }
		}
		// Must be on walkable navmesh (stays inside the arena), reachable by sight, and collision-free.
		if (Nav)
		{
			FNavLocation Projected;
			if (!Nav->ProjectPointToNavigation(C, Projected, FVector(120.f, 120.f, 300.f)))
			{
				{ TeleportDebug(TEXT("off navmesh"), C); continue; }
			}
			const ACharacter* OwnerChar = Cast<ACharacter>(Owner);
			C = Projected.Location + FVector(0.f, 0.f, OwnerChar ? OwnerChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f : 92.f);
		}
		if (FMath::Abs(C.Z - From.Z) > 220.f)
		{
			{ TeleportDebug(TEXT("height"), C); continue; }
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(GOTATeleportLOS), false, Owner);
		if (Target)
		{
			Params.AddIgnoredActor(Target);
		}
		if (World->LineTraceTestByChannel(From + FVector(0, 0, 40), C + FVector(0, 0, 40), ECC_WorldStatic, Params))
		{
			{ TeleportDebug(TEXT("wall in the way"), C); continue; } // no teleporting through walls
		}
		FRotator Rot = Target ? (Target->GetActorLocation() - C).Rotation() : Owner->GetActorRotation();
		Rot.Pitch = 0.f;
		FVector Spot = C;
		if (!World->FindTeleportSpot(Owner, Spot, Rot) || FVector::Dist2D(Spot, C) >= 120.f)
		{
			TeleportDebug(TEXT("no collision-free spot"), C);
		}
		else
		{
			OutLocation = Spot;
			OutRotation = Rot;
			return true;
		}
	}
	return false;
}

void UGOTAHeroAbilityComponent::ApplyDefStatus(APawn* Victim, const FGOTAAbilityDef& Def, AActor* Source)
{
	if (!Victim)
	{
		return;
	}
	// Opponents without an ability component still get the status: this component is the one that ticks walk speed.
	if (Def.Status != EGOTAStatus::None && Def.StatusDuration > 0.f)
	{
		ApplyStatusTo(Victim, Def.Status, Def.StatusDuration, Def.Magnitude, Source);
	}
	// Milestone D: a second status on the same target, through the same entry point and rules.
	if (Def.BonusStatus != EGOTAStatus::None && Def.BonusStatusDuration > 0.f)
	{
		ApplyStatusTo(Victim, Def.BonusStatus, Def.BonusStatusDuration, Def.BonusMagnitude, Source);
	}
}

void UGOTAHeroAbilityComponent::ApplyStatus(EGOTAStatus Status, float Duration, float Magnitude, AActor* Source)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}
	// GAS-owned statuses (Slowed) are gameplay effects and never touch this slot, so they coexist with it.
	if (Duration > 0.f && GOTAGAS::OwnsStatus(Status))
	{
		GOTAGAS::ApplyStatus(Cast<APawn>(Owner), Status, Duration, Magnitude, Source);
		return;
	}
	UActorComponent* DS = UGOTACombatantObserver::FindDamageSystem(Owner);
	// Undo the previous status' Blueprint flags.
	if (ActiveStatus == EGOTAStatus::Veiled && DS)
	{
		FGOTABlueprintCombat::SetBool(DS, TEXT("IsInvincible"), false);
	}
	if (ActiveStatus == EGOTAStatus::Unbreakable && DS)
	{
		FGOTABlueprintCombat::SetBool(DS, TEXT("IsInterruptible"), true);
	}
	ActiveStatus = Duration > 0.f ? Status : EGOTAStatus::None;
	StatusEnd = ActiveStatus == EGOTAStatus::None ? 0.f : static_cast<float>(ServerNow() + Duration);
	StatusMagnitude = ActiveStatus == EGOTAStatus::None ? 0.f : Magnitude;
	StatusTrackedHealth = -1.f;
	if (ActiveStatus == EGOTAStatus::Veiled && DS)
	{
		FGOTABlueprintCombat::SetBool(DS, TEXT("IsInvincible"), true);
	}
	if (ActiveStatus == EGOTAStatus::Unbreakable && DS)
	{
		FGOTABlueprintCombat::SetBool(DS, TEXT("IsInterruptible"), false); // hyper armour
		StatusTrackedHealth = UGOTACombatantObserver::ReadVitals(Owner).Health;
	}
	if (Status != EGOTAStatus::None || Duration > 0.f)
	{
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: status %s %.1fs x%.2f (from %s)"), *GetNameSafe(Owner),
			*StaticEnum<EGOTAStatus>()->GetNameStringByValue(static_cast<int64>(ActiveStatus)), Duration, Magnitude, *GetNameSafe(Source));
	}
	OnRep_Status();
}

void UGOTAHeroAbilityComponent::OnRep_Status()
{
	// Visible status: one overlay material on the body, picked by priority from GAS tags and this slot. Cosmetic only.
	GOTAGAS::RefreshStatusOverlay(GetOwner());
}

void UGOTAHeroAbilityComponent::ApplyMovementStatusLocally()
{
	// Dread and Slowed scale movement speed. Applied on every peer (server + owning client) so prediction agrees.
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	if (!Move)
	{
		return;
	}
	// Two sources: the legacy slot and the GAS MoveSpeedMultiplier attribute (Slowed, Dread; already "strongest penalty
	// wins" inside GAS). The strongest of the two applies. This component is the only MaxWalkSpeed writer.
	const bool bSlotSlows = (ActiveStatus == EGOTAStatus::Dread || ActiveStatus == EGOTAStatus::Slowed) && GetStatusRemaining() > 0.f;
	const float SlotScale = bSlotSlows ? FMath::Clamp(1.f - StatusMagnitude, 0.2f, 1.f) : 1.f;
	const UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(GetOwner());
	const float GasScale = ASC ? ASC->GetMoveSpeedMultiplier() : 1.f;
	// Hard crowd control holds the fighter still; slows never go below x0.2. The tag replicates to every peer, so the
	// server and the owning client agree.
	const bool bLocked = GOTAGAS::IsIncapacitated(GetOwner());
	// Hasted can raise it above 1 (the attribute's range is [0.2, 3]).
	const float SpeedScale = bLocked ? 0.f
		: FMath::Clamp(bSlotSlows ? FMath::Min(SlotScale, GasScale) : GasScale, 0.2f, UGOTACombatAttributeSet::MaxMultiplier);
	const bool bSlowsMovement = !FMath::IsNearlyEqual(SpeedScale, 1.f, 0.001f); // any change from the base: slow, haste or held
	if (bSlowsMovement)
	{
		// Capture the base once; if something else (a Blueprint stance change...) wrote MaxWalkSpeed since our last
		// write, that value is the new base. Only movement speed is touched.
		const bool bStartingSlow = BaseWalkSpeed < 0.f;
		if (bStartingSlow || !FMath::IsNearlyEqual(Move->MaxWalkSpeed, AppliedWalkSpeed, 0.5f))
		{
			BaseWalkSpeed = Move->MaxWalkSpeed;
		}
		AppliedWalkSpeed = BaseWalkSpeed * SpeedScale;
		Move->MaxWalkSpeed = AppliedWalkSpeed;
		if (bStartingSlow || !FMath::IsNearlyEqual(SpeedScale, LastLoggedSpeedScale, 0.01f))
		{
			LastLoggedSpeedScale = SpeedScale;
			UE_LOG(LogGOTAAbility, Log, TEXT("%s: GAS move scale=%.2f walk %.0f -> %.0f (slot x%.2f gas x%.2f)"),
				*GetNameSafe(GetOwner()), SpeedScale, BaseWalkSpeed, AppliedWalkSpeed, SlotScale, GasScale);
		}
	}
	else if (BaseWalkSpeed >= 0.f)
	{
		// Restore the latest base, unless something else already set a new speed after our last write.
		if (FMath::IsNearlyEqual(Move->MaxWalkSpeed, AppliedWalkSpeed, 0.5f))
		{
			Move->MaxWalkSpeed = BaseWalkSpeed;
		}
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: GAS move restored walk %.0f"), *GetNameSafe(GetOwner()), Move->MaxWalkSpeed);
		BaseWalkSpeed = -1.f;
		AppliedWalkSpeed = -1.f;
		LastLoggedSpeedScale = 1.f;
	}
	// Status ran out locally before the server's replication caught up: drop the overlay now.
	if (ActiveStatus != EGOTAStatus::None && GetStatusRemaining() <= 0.f && !GetOwner()->HasAuthority() && !bStatusVisualExpired)
	{
		bStatusVisualExpired = true;
		const EGOTAStatus Saved = ActiveStatus;
		ActiveStatus = EGOTAStatus::None;
		OnRep_Status();
		ActiveStatus = Saved;
	}
	else if (GetStatusRemaining() > 0.f)
	{
		bStatusVisualExpired = false;
	}
}

// ============================================================================ AI

void UGOTAHeroAbilityComponent::TickAI(double Now)
{
	APawn* Owner = Cast<APawn>(GetOwner());
	if (!Owner || Owner->IsPlayerControlled() || !Cast<AAIController>(Owner->GetController()) || !bAIEnabled || !AbilitySet)
	{
		return;
	}
	if (Now < NextAIDecisionTime || !IsRoundLive() || IsOwnerDead())
	{
		return;
	}
	NextAIDecisionTime = Now + 0.4;
	if (ForcedAISlot != INDEX_NONE)
	{
		const int32 Slot = ForcedAISlot;
		ForcedAISlot = INDEX_NONE;
		LastAIUseTime = Now;
		ActivateServer(Slot);
		return;
	}
	if (Now - LastAIUseTime < AbilitySet->AIGlobalGap)
	{
		return; // anti-spam: same rules, but the AI paces itself
	}
	APawn* Opp = GetOpponentPawn();
	if (!Opp || FGOTABlueprintCombat::GetBool(Owner, TEXT("Attacking")))
	{
		return; // don't interrupt the Blueprint's own attack
	}
	const float Dist = FVector::Dist(Opp->GetActorLocation(), Owner->GetActorLocation());
	const bool bSight = HasLineOfSight(Owner, Opp);
	const FGOTACombatantVitals Own = UGOTACombatantObserver::ReadVitals(Owner);
	const float OwnFrac = Own.GetFraction();
	const bool bOppAttacking = FGOTABlueprintCombat::GetBool(Opp, TEXT("Attacking"));

	int32 Best = INDEX_NONE;
	float BestScore = 0.f;
	for (int32 i = 0; i < GetNumAbilities(); ++i)
	{
		const FGOTAAbilityDef& Def = AbilitySet->Abilities[i];
		if (Def.AIPriority <= 0.f || !IsSlotReady(i))
		{
			continue;
		}
		if (Def.MomentumCost > 0.f)
		{
			const UStatsComponent* Stats = GetStats();
			if (!Stats || Stats->GetDivineMomentum() < Def.MomentumCost)
			{
				continue;
			}
		}
		if (Dist < Def.AIMinDistance || Dist > Def.AIMaxDistance || OwnFrac > Def.AIMaxOwnHealthFraction)
		{
			continue;
		}
		if (Def.Kind != EGOTAAbilityKind::SelfGuard && !bSight)
		{
			continue;
		}
		float Score = Def.AIPriority * FMath::FRandRange(0.75f, 1.25f);
		if (Def.Kind == EGOTAAbilityKind::SelfGuard && bOppAttacking)
		{
			Score *= 1.8f; // react to a visible wind-up
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = i;
		}
	}
	if (Best != INDEX_NONE && FMath::FRand() < 0.6f)
	{
		LastAIUseTime = Now;
		UE_LOG(LogGOTAAbility, Log, TEXT("AI %s chooses %s (dist %.0f, hp %.0f%%)"), *GetNameSafe(Owner), *AbilitySet->Abilities[Best].AbilityId.ToString(), Dist, OwnFrac * 100.f);
		ActivateServer(Best);
	}
}

void UGOTAHeroAbilityComponent::DebugAIUse(int32 Slot)
{
	ForcedAISlot = Slot;
	NextAIDecisionTime = 0.0;
}

// ============================================================================ presentation (all peers)

void UGOTAHeroAbilityComponent::Multicast_BeginCast_Implementation(uint8 Slot, uint8 Form)
{
	LastCastSlot = Slot;
	if (ADuelGameState* GS = GetWorld() ? GetWorld()->GetGameState<ADuelGameState>() : nullptr)
	{
		GS->OnDuelCombatCue.Broadcast(EGOTADuelCue::AbilityUsed, GetOwner(), nullptr);
	}
	PlayCastPresentation(Slot, Form);
}

bool UGOTAHeroAbilityComponent::PlayPresentation(int32 Slot, AActor* Target, float ImpactDelay)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetAbility(Slot))
	{
		return false;
	}
	Multicast_Presentation(static_cast<uint8>(Slot), Target, ImpactDelay);
	return true;
}

void UGOTAHeroAbilityComponent::Multicast_Presentation_Implementation(uint8 Slot, AActor* Target, float ImpactDelay)
{
	PlayCastPresentation(Slot);
	if (GetNetMode() == NM_DedicatedServer || !GetWorld())
	{
		return;
	}
	TWeakObjectPtr<AActor> WeakTarget = Target;
	FTimerHandle Handle;
	GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Slot, WeakTarget]()
	{
		if (AActor* T = WeakTarget.Get())
		{
			PlayImpactPresentation(Slot, T->GetActorLocation(), T);
		}
	}), FMath::Max(ImpactDelay, 0.01f), false);
}

void UGOTAHeroAbilityComponent::Multicast_Impact_Implementation(uint8 Slot, FVector_NetQuantize Location, AActor* Target, uint8 HitIndex)
{
	PlayImpactPresentation(Slot, Location, HitIndex == 255 ? nullptr : Target);
}

void UGOTAHeroAbilityComponent::Multicast_CastCancelled_Implementation(uint8 Slot)
{
	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	const UGOTAHeroBodyComponent* BodyComp = Char ? Char->FindComponentByClass<UGOTAHeroBodyComponent>() : nullptr;
	USkeletalMeshComponent* Body = BodyComp ? BodyComp->GetBodyMesh() : nullptr;
	if (UAnimInstance* Anim = Body ? Body->GetAnimInstance() : nullptr)
	{
		Anim->StopSlotAnimation(0.15f, GOTAAbilityAssets::BodySlot);
	}
}

static void SpawnTimedFX(UWorld* World, UParticleSystem* PS, const FVector& Loc, const FRotator& Rot, float Scale, float Lifetime, USceneComponent* AttachTo = nullptr)
{
	if (!World || !PS || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UParticleSystemComponent* PSC = AttachTo
		? UGameplayStatics::SpawnEmitterAttached(PS, AttachTo, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, FVector(Scale), EAttachLocation::SnapToTarget, true)
		: UGameplayStatics::SpawnEmitterAtLocation(World, PS, Loc, Rot, FVector(Scale), true);
	if (PSC && Lifetime > 0.f)
	{
		FTimerHandle Handle;
		TWeakObjectPtr<UParticleSystemComponent> Weak = PSC;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(PSC, [Weak]()
		{
			if (Weak.IsValid())
			{
				Weak->DestroyComponent();
			}
		}), Lifetime, false);
	}
}

void UGOTAHeroAbilityComponent::PlayCastPresentation(int32 Slot, uint8 Form)
{
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	if (!Def || !Char || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (Form == 1)
	{
		// A guard form keeps her guard pose: no body animation, only its own effect and the cast sound.
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s guard form shown (%s)"), *GetNameSafe(Char), *Def->AbilityId.ToString(),
			GetOwner()->HasAuthority() ? TEXT("server") : TEXT("remote"));
		SpawnTimedFX(GetWorld(), Def->GuardFX.LoadSynchronous(), Char->GetActorLocation(), Char->GetActorRotation(), Def->FXScale, Def->FXLifetime, Char->GetRootComponent());
		GOTAGAS::PlayWorldSound(this, Def->CastSound.Get(), Char->GetActorLocation());
		return;
	}
	if (Form == 4)
	{
		// A cast while moving (Overdrive): no body clip, which would fight her locomotion; its effect and sound only.
		UE_LOG(LogGOTAAbility, Log, TEXT("%s: %s moving cast shown (%s)"), *GetNameSafe(Char), *Def->AbilityId.ToString(),
			GetOwner()->HasAuthority() ? TEXT("server") : TEXT("remote"));
		SpawnTimedFX(GetWorld(), Def->CastFX.LoadSynchronous(), Char->GetActorLocation(), Char->GetActorRotation(), Def->FXScale, Def->FXLifetime, Char->GetRootComponent());
		GOTAGAS::PlayWorldSound(this, Def->CastSound.Get(), Char->GetActorLocation());
		return;
	}
	// Hero-specific animation on the visible body (montage slot on top of the retargeted pose).
	const UGOTAHeroBodyComponent* BodyComp = Char->FindComponentByClass<UGOTAHeroBodyComponent>();
	USkeletalMeshComponent* Body = BodyComp ? BodyComp->GetBodyMesh() : nullptr;
	// Living Arsenal's Striker (2) and Spear (3) play their own clip at their own rate.
	const FGOTAAbilityForm* ShownForm = Form == 2 ? &Def->NearForm : Form == 3 ? &Def->FarForm : nullptr;
	const TSoftObjectPtr<UAnimSequenceBase>& Clip = (ShownForm && !ShownForm->Animation.IsNull()) ? ShownForm->Animation : Def->Animation;
	const float ClipRate = (ShownForm && !ShownForm->Animation.IsNull()) ? ShownForm->AnimPlayRate : Def->AnimPlayRate;
	UAnimSequenceBase* Seq = Clip.Get();
	if (!Seq && !Clip.IsNull())
	{
		Seq = Clip.LoadSynchronous();
	}
	if (Body && Seq)
	{
		if (UAnimInstance* Anim = Body->GetAnimInstance())
		{
			UAnimMontage* M = Anim->PlaySlotAnimationAsDynamicMontage(Seq, GOTAAbilityAssets::BodySlot, 0.08f, 0.2f, FMath::Max(ClipRate, 0.1f), 1, -1.f, ShownForm ? 0.f : Def->AnimStartTime);
			UE_LOG(LogGOTAAbility, Verbose, TEXT("%s: body plays %s (%s, %.2fs)"), *GetNameSafe(Char), *GetNameSafe(Seq), M ? TEXT("ok") : TEXT("FAILED"), Seq->GetPlayLength());
			if (!M)
			{
				UE_LOG(LogGOTAAbility, Warning, TEXT("%s: could not play %s on the body"), *GetNameSafe(Char), *GetNameSafe(Seq));
			}
			else if (CVarGOTAAbilityAnimDebug.GetValueOnGameThread() != 0)
			{
				const double Start = GetWorld()->GetTimeSeconds();
				FOnMontageEnded Ended = FOnMontageEnded::CreateWeakLambda(this, [this, Start, Seq](UAnimMontage*, bool bInterrupted)
				{
					UE_LOG(LogGOTAAbility, Log, TEXT("body montage %s ended after %.2fs (interrupted=%d)"), *GetNameSafe(Seq), GetWorld()->GetTimeSeconds() - Start, bInterrupted ? 1 : 0);
				});
				Anim->Montage_SetEndDelegate(Ended, M);
			}
		}
	}
	SpawnTimedFX(GetWorld(), Def->CastFX.Get(), Char->GetActorLocation(), Char->GetActorRotation(), Def->FXScale, Def->FXLifetime, Char->GetRootComponent());
	GOTAGAS::PlayWorldSound(this, Def->CastSound.Get(), Char->GetActorLocation()); // F4: shared falloff and limit
}

void UGOTAHeroAbilityComponent::PlayImpactPresentation(int32 Slot, const FVector& Location, AActor* Target)
{
	const FGOTAAbilityDef* Def = GetAbility(Slot);
	UWorld* World = GetWorld();
	if (!Def || !World || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	SpawnTimedFX(World, Def->ImpactFX.Get(), Location, GetOwner()->GetActorRotation(), Def->FXScale, Def->FXLifetime);
	GOTAGAS::PlayWorldSound(this, Def->ImpactSound.Get(), Location, 0.8f);
	if (Def->ImpactKick > 0.f && (Target || Def->Kind == EGOTAAbilityKind::AreaBurst || Def->Kind == EGOTAAbilityKind::Aura))
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalController() && (PC->GetPawn() == GetOwner() || PC->GetPawn() == Target
				|| (PC->GetPawn() && FVector::Dist(PC->GetPawn()->GetActorLocation(), Location) < 1200.f)))
			{
				if (AGOTAPlayerCameraManager* Cam = Cast<AGOTAPlayerCameraManager>(PC->PlayerCameraManager))
				{
					Cam->AddImpactKick(Def->ImpactKick);
				}
			}
		}
	}
}
