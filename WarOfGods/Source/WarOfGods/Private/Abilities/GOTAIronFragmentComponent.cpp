// White Tiger Studios 2024

#include "Abilities/GOTAIronFragmentComponent.h"
#include "Abilities/GAS/GOTAEffectDelivery.h"
#include "Abilities/GOTAAbilityTypes.h"
#include "Abilities/GOTAHeroAbilityComponent.h"
#include "Arenas/Duel/GOTADuelCombat.h"
#include "Arenas/Horde/HordeGameState.h"
#include "Bosses/GOTABossComponent.h"
#include "Combat/GOTACombatLive.h"
#include "Combat/GOTACombatantObserver.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "Net/UnrealNetwork.h"
#include "Story/GOTAStoryGameState.h"
#include UE_INLINE_GENERATED_CPP_BY_NAME(GOTAIronFragmentComponent)

DEFINE_LOG_CATEGORY_STATIC(LogGOTAIron, Log, All);

namespace
{
	const TCHAR* DefenseName(EGOTAIronDefense Kind)
	{
		switch (Kind)
		{
		case EGOTAIronDefense::Block: return TEXT("block");
		case EGOTAIronDefense::Parry: return TEXT("parry");
		default: return TEXT("perfect dodge");
		}
	}
}

UGOTAIronFragmentComponent::UGOTAIronFragmentComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.f; // the orbit is drawn every frame; the server work is cheap
	SetIsReplicatedByDefault(true);
}

UGOTAIronFragmentComponent* UGOTAIronFragmentComponent::ApplyForSet(APawn* Pawn, const UGOTAAbilitySet* Set)
{
	if (!Pawn || !Pawn->HasAuthority() || !Set || Set->MaxIronFragments <= 0)
	{
		return nullptr;
	}
	UGOTAIronFragmentComponent* Comp = Pawn->FindComponentByClass<UGOTAIronFragmentComponent>();
	if (!Comp)
	{
		Comp = NewObject<UGOTAIronFragmentComponent>(Pawn, TEXT("GOTAIronFragments"));
		Comp->RegisterComponent();
		Pawn->AddInstanceComponent(Comp);
	}
	Comp->MaxFragments = Set->MaxIronFragments;
	Comp->Fragments = FMath::Clamp(Comp->Fragments, 0, Comp->MaxFragments);
	UE_LOG(LogGOTAIron, Log, TEXT("IRON %s: fragments enabled, cap %d"), *GetNameSafe(Pawn), Comp->MaxFragments);
	return Comp;
}

void UGOTAIronFragmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UGOTAIronFragmentComponent, Fragments);
	DOREPLIFETIME(UGOTAIronFragmentComponent, MaxFragments);
	DOREPLIFETIME(UGOTAIronFragmentComponent, PerimeterCharges);
	DOREPLIFETIME(UGOTAIronFragmentComponent, PerimeterRadius);
}

void UGOTAIronFragmentComponent::StartPerimeter(int32 Charges, float Duration, float Radius)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Charges <= 0)
	{
		return;
	}
	PerimeterCharges = Charges;
	PerimeterRadius = Radius;
	PerimeterEndsAt = GetWorld()->GetTimeSeconds() + Duration;
	UE_LOG(LogGOTAIron, Log, TEXT("IRON PERIMETER %s up: %d charge(s), %.0f cm, %.1fs"), *GetNameSafe(GetOwner()), Charges, Radius, Duration);
}

void UGOTAIronFragmentComponent::EndPerimeter(const TCHAR* Why)
{
	if (PerimeterCharges <= 0 && PerimeterEndsAt <= 0.0)
	{
		return;
	}
	UE_LOG(LogGOTAIron, Log, TEXT("IRON PERIMETER %s down (%s, %d charge(s) unused)"), *GetNameSafe(GetOwner()), Why, PerimeterCharges);
	PerimeterCharges = 0;
	PerimeterRadius = 0.f;
	PerimeterEndsAt = 0.0;
}

float UGOTAIronFragmentComponent::PerimeterRadiusFor(const APawn* Pawn)
{
	const UGOTAIronFragmentComponent* C = Pawn ? Pawn->FindComponentByClass<UGOTAIronFragmentComponent>() : nullptr;
	return (C && C->PerimeterCharges > 0) ? C->PerimeterRadius : 0.f;
}

bool UGOTAIronFragmentComponent::TryIntercept(APawn* Victim, FName Label)
{
	UGOTAIronFragmentComponent* C = Victim ? Victim->FindComponentByClass<UGOTAIronFragmentComponent>() : nullptr;
	if (!C || !Victim->HasAuthority() || C->PerimeterCharges <= 0 || UGOTACombatantObserver::IsCombatantDefeated(Victim))
	{
		return false;
	}
	--C->PerimeterCharges;
	UE_LOG(LogGOTAIron, Log, TEXT("IRON PERIMETER %s intercepts %s (%d left)"), *GetNameSafe(Victim), *Label.ToString(), C->PerimeterCharges);
	if (C->PerimeterCharges <= 0)
	{
		C->EndPerimeter(TEXT("spent"));
	}
	return true;
}

void UGOTAIronFragmentComponent::StartReflect(float Duration, float Fraction)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Duration <= 0.f || Fraction <= 0.f)
	{
		return;
	}
	ReflectUntil = GetWorld()->GetTimeSeconds() + Duration;
	ReflectFraction = Fraction;
	LastReflected.Reset();
	UE_LOG(LogGOTAIron, Log, TEXT("IRON SHIELD %s up: reflects %.0f%% of each blocked melee hit for %.1fs"), *GetNameSafe(GetOwner()), Fraction * 100.f, Duration);
}

void UGOTAIronFragmentComponent::EndReflect(const TCHAR* Why)
{
	if (ReflectUntil <= 0.0)
	{
		return;
	}
	UE_LOG(LogGOTAIron, Log, TEXT("IRON SHIELD %s down (%s)"), *GetNameSafe(GetOwner()), Why);
	ReflectUntil = 0.0;
	ReflectFraction = 0.f;
	LastReflected.Reset();
	PendingReflect.Reset();
}

void UGOTAIronFragmentComponent::OnRep_Perimeter()
{
	if (PerimeterCharges != LastLoggedPerimeter)
	{
		UE_LOG(LogGOTAIron, Log, TEXT("IRON PERIMETER %s [client%s] %d charge(s)"), *GetNameSafe(GetOwner()), IsLocalOwner() ? TEXT(", owner") : TEXT(", observer"), PerimeterCharges);
		LastLoggedPerimeter = PerimeterCharges;
	}
}

void UGOTAIronFragmentComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer)
	{
		HUDHandle = AHUD::OnHUDPostRender.AddUObject(this, &UGOTAIronFragmentComponent::DrawHUD);
	}
}

void UGOTAIronFragmentComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HUDHandle.IsValid())
	{
		AHUD::OnHUDPostRender.Remove(HUDHandle);
		HUDHandle.Reset();
	}
	for (UStaticMeshComponent* M : Orbit)
	{
		if (M)
		{
			M->DestroyComponent();
		}
	}
	Orbit.Reset();
	for (UStaticMeshComponent* R : Ring)
	{
		if (R)
		{
			R->DestroyComponent();
		}
	}
	Ring.Reset();
	Super::EndPlay(Reason);
}

void UGOTAIronFragmentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetOwner() && GetOwner()->HasAuthority() && GetWorld())
	{
		TickServer(GetWorld()->GetTimeSeconds());
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		TickPresentation(DeltaTime);
	}
}

// ============================================================================ server

namespace
{
	/** Set while a Shield reflection is being applied: nothing it causes may reflect again (anti-recursion). */
	bool GGOTAApplyingReflection = false;
}

void UGOTAIronFragmentComponent::NoteDefense(AActor* Defender, EGOTAIronDefense Kind, AActor* Attacker, float BlockedAmount)
{
	UGOTAIronFragmentComponent* Self = Defender ? Defender->FindComponentByClass<UGOTAIronFragmentComponent>() : nullptr;
	if (!Self || !Defender->HasAuthority() || !Self->GetWorld() || Self->MaxFragments <= 0)
	{
		return;
	}
	const double Now = Self->GetWorld()->GetTimeSeconds();
	APawn* From = Cast<APawn>(Attacker);
	if (!From && Attacker)
	{
		// A Blueprint may name its weapon as the causer: the attacker is the pawn behind it.
		From = Attacker->GetInstigator() ? Attacker->GetInstigator() : Cast<APawn>(Attacker->GetOwner());
	}
	const TCHAR* What = DefenseName(Kind);
	auto Refuse = [&](const TCHAR* Why)
	{
		UE_LOG(LogGOTAIron, Log, TEXT("IRON %s: no fragments for %s from %s (%s)"), *GetNameSafe(Defender), What, *GetNameSafe(Attacker), Why);
	};
	// A real threat only: a living hostile combatant (never herself, an ally, or her own deliveries and reflections).
	if (!From || From == Defender || UGOTACombatantObserver::IsCombatantDefeated(From) || !GOTAGAS::CanAffect(From, Cast<APawn>(Defender)))
	{
		Refuse(TEXT("not a hostile combatant"));
		return;
	}
	// A C++ hit reports its amount; a Blueprint attack does not, and is accepted because every current Blueprint attack
	// deals at least 5 (slash 10, spin 10, combo 20, smash 25, riposte 5; GOTA_COMBAT_TUNING.md). WARNING: a future
	// Blueprint attack below 5 would wrongly pay fragments here; report its amount to C++ or refuse it by name, and add
	// a regression case (Docs/GOTA_AYLA_ABILITIES_PROPOSAL.md, "Blueprint attack exception").
	const float Amount = FGOTABlueprintCombat::GetInFlightHitAmount(Defender);
	if (Amount >= 0.f && Amount < Self->BlockThreatMinimum)
	{
		Refuse(*FString::Printf(TEXT("harmless: %.1f damage"), Amount));
		return;
	}
	if (UGOTACombatantObserver::IsCombatantDefeated(Defender) || !GOTACombatLive::IsCombatLive(Self->GetWorld()))
	{
		Refuse(TEXT("not live"));
		return;
	}
	// Iron Sense: the attacker is exposed whether or not this success pays.
	Self->Expose(From, Now);
	// Living Arsenal's Shield: a plain block (never a parry) of a hostile's Blueprint melee hit returns ReflectFraction of
	// that hit's real damage, as BPC_DamageSystem reported it before the block cancelled it. Never reflected: a C++ hit
	// (Amount >= 0: abilities, projectiles, other reflections), a hit with no reported amount, and anything a reflection
	// itself causes. The hostility check above already excluded allies and herself.
	if (Kind == EGOTAIronDefense::Block && Amount < 0.f && BlockedAmount > 0.f && !GGOTAApplyingReflection
		&& Now < Self->ReflectUntil && Self->ReflectFraction > 0.f)
	{
		if (const double* Last = Self->LastReflected.Find(From); !Last || Now - *Last >= Self->ReflectGap)
		{
			Self->LastReflected.Add(From, Now);
			Self->PendingReflect.Add({ From, BlockedAmount });
		}
		else
		{
			UE_LOG(LogGOTAIron, Log, TEXT("IRON SHIELD %s: no reflection to %s (same attacker %.2fs ago)"), *GetNameSafe(Defender), *GetNameSafe(From), Now - *Last);
		}
	}
	// One reward event per attacker every PerAttackerGap seconds (the event still pays its 1 or 2).
	if (const double* Last = Self->LastRewardFrom.Find(From); Last && Now - *Last < Self->PerAttackerGap)
	{
		Refuse(*FString::Printf(TEXT("same attacker %.2fs ago"), Now - *Last));
		return;
	}
	int32 Count = Kind == EGOTAIronDefense::Block ? 1 : 2;
	if (Kind == EGOTAIronDefense::Block)
	{
		Self->BlockGains.RemoveAll([&](double T) { return Now - T >= Self->BlockCapWindow; });
		if (Self->BlockGains.Num() >= Self->BlockCapCount)
		{
			Refuse(*FString::Printf(TEXT("plain-block cap %d in %.0fs"), Self->BlockCapCount, Self->BlockCapWindow));
			return;
		}
	}
	if (Self->Fragments >= Self->MaxFragments)
	{
		Refuse(TEXT("full"));
		return;
	}
	Self->LastRewardFrom.Add(From, Now);
	if (Kind == EGOTAIronDefense::Block)
	{
		Self->BlockGains.Add(Now);
	}
	Self->Gain(Count, *FString::Printf(TEXT("%s from %s"), What, *GetNameSafe(From)));
}

void UGOTAIronFragmentComponent::Gain(int32 Count, const TCHAR* Why)
{
	const int32 Before = Fragments;
	Fragments = FMath::Clamp(Fragments + Count, 0, MaxFragments);
	if (Fragments != Before)
	{
		UE_LOG(LogGOTAIron, Log, TEXT("IRON %s +%d (%s) -> %d/%d"), *GetNameSafe(GetOwner()), Fragments - Before, Why, Fragments, MaxFragments);
	}
}

bool UGOTAIronFragmentComponent::Spend(int32 Count, const TCHAR* Why)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Count <= 0 || Fragments < Count)
	{
		return false;
	}
	Fragments -= Count;
	LastSpentAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	UE_LOG(LogGOTAIron, Log, TEXT("IRON %s spent %d (%s) -> %d/%d"), *GetNameSafe(GetOwner()), Count, Why, Fragments, MaxFragments);
	return true;
}

void UGOTAIronFragmentComponent::DebugSet(int32 Count)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		Fragments = FMath::Clamp(Count, 0, MaxFragments);
		UE_LOG(LogGOTAIron, Log, TEXT("IRON %s set -> %d/%d"), *GetNameSafe(GetOwner()), Fragments, MaxFragments);
	}
}

void UGOTAIronFragmentComponent::DebugRegen(bool bOn)
{
	RegenInterval = bOn ? 2.f : 1.0e6f;
	NextRegenAt = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0) + (bOn ? 0.0 : RegenInterval);
	UE_LOG(LogGOTAIron, Log, TEXT("IRON %s regen %s"), *GetNameSafe(GetOwner()), bOn ? TEXT("on") : TEXT("off"));
}

void UGOTAIronFragmentComponent::SetRegenScale(float Scale, const TCHAR* Why)
{
	Scale = FMath::Max(0.f, Scale);
	if (FMath::IsNearlyEqual(Scale, RegenScale))
	{
		return;
	}
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (Scale <= 0.f)
	{
		NextRegenAt = FMath::Max(NextRegenAt, Now + RegenInterval);
	}
	else if (RegenScale <= 0.f)
	{
		NextRegenAt = Now + RegenInterval / Scale; // after a pause, a full interval before the first one
	}
	else
	{
		NextRegenAt = FMath::Min(NextRegenAt, Now + RegenInterval / Scale); // faster now: never wait out the slower clock
	}
	RegenScale = Scale;
	UE_LOG(LogGOTAIron, Log, TEXT("IRON %s regen x%.1f (%s)"), *GetNameSafe(GetOwner()), RegenScale, Why);
}

void UGOTAIronFragmentComponent::RefillFromDominion(const TCHAR* Why)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || MaxFragments <= 0 || UGOTACombatantObserver::IsCombatantDefeated(GetOwner()))
	{
		return;
	}
	Gain(MaxFragments - Fragments, *FString::Printf(TEXT("iron dominion, %s"), Why)); // logs only when it changes the count
}

void UGOTAIronFragmentComponent::Expose(APawn* Attacker, double Now)
{
	if (const double* Last = LastExposed.Find(Attacker); Last && Now - *Last < ExposeGap)
	{
		return;
	}
	LastExposed.Add(Attacker, Now);
	const bool bBoss = Attacker->FindComponentByClass<UGOTABossComponent>() != nullptr;
	const float Magnitude = bBoss ? ExposeMagnitudeBoss : ExposeMagnitude;
	// The existing Vulnerable status: its immunity tag, refresh rules and overlay (seen by everyone) all apply.
	UGOTAHeroAbilityComponent::ApplyStatusTo(Attacker, EGOTAStatus::Vulnerable, ExposeDuration, Magnitude, GetOwner());
	UE_LOG(LogGOTAIron, Log, TEXT("IRON SENSE %s exposes %s (x%.2f for %.1fs%s)"), *GetNameSafe(GetOwner()), *GetNameSafe(Attacker),
		Magnitude, ExposeDuration, bBoss ? TEXT(", boss") : TEXT(""));
}

void UGOTAIronFragmentComponent::ResetFragments(const TCHAR* Why)
{
	Fragments = 0;
	LastSpentAt = -100.0;
	NextRegenAt = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0) + RegenInterval;
	LastRewardFrom.Reset();
	LastExposed.Reset();
	BlockGains.Reset();
	EndPerimeter(Why);
	EndReflect(Why);
	UE_LOG(LogGOTAIron, Log, TEXT("IRON %s reset (%s) -> 0/%d"), *GetNameSafe(GetOwner()), Why, MaxFragments);
}

void UGOTAIronFragmentComponent::TickServer(double Now)
{
	const bool bLive = GOTACombatLive::IsCombatLive(GetWorld());
	const bool bDefeated = UGOTACombatantObserver::IsCombatantDefeated(GetOwner());
	if (bLive && !bWasLive)
	{
		ResetFragments(TEXT("round start"));
	}
	if (bDefeated && !bWasDefeated)
	{
		ResetFragments(TEXT("defeated"));
	}
	bWasLive = bLive;
	bWasDefeated = bDefeated;
	if (PerimeterCharges > 0 && (Now >= PerimeterEndsAt || !bLive || bDefeated))
	{
		EndPerimeter(!bLive ? TEXT("round over") : bDefeated ? TEXT("defeated") : TEXT("expired"));
	}
	// Shield reflections queued by this frame's blocks: through the attacker's own damage system, unblockable, credited
	// to her, never inside the attacker's TakeDamage. The shared rules (immunity, allies, defeat) decide if it lands.
	for (const FPendingReflect& Pending : PendingReflect)
	{
		APawn* Attacker = Pending.Attacker.Get();
		if (bLive && !bDefeated && Attacker && GOTAGAS::CanAffect(GetOwner(), Attacker))
		{
			// Unblockable, unparryable, no hit reaction or interrupt: the existing damage path, credited to her.
			const float Reflected = Pending.Blocked * ReflectFraction;
			TGuardValue<bool> Guard(GGOTAApplyingReflection, true);
			const bool bLanded = FGOTABlueprintCombat::ApplyDamage(Attacker, GetOwner(), Reflected, false, false, TEXT("None"), false);
			UE_LOG(LogGOTAIron, Log, TEXT("IRON SHIELD %s reflects %.1f of %.1f blocked to %s (landed=%d)"), *GetNameSafe(GetOwner()), Reflected, Pending.Blocked,
				*GetNameSafe(Attacker), bLanded ? 1 : 0);
		}
	}
	PendingReflect.Reset();
	if (ReflectUntil > 0.0 && (Now >= ReflectUntil || !bLive || bDefeated))
	{
		EndReflect(!bLive ? TEXT("round over") : bDefeated ? TEXT("defeated") : TEXT("expired"));
	}
	if (!bLive || bDefeated || Fragments >= MaxFragments)
	{
		NextRegenAt = FMath::Max(NextRegenAt, Now + (Fragments >= MaxFragments ? RegenInterval : 0.0));
		return;
	}
	if (RegenScale <= 0.f)
	{
		NextRegenAt = FMath::Max(NextRegenAt, Now + RegenInterval); // Burnout: none
		return;
	}
	if (Now - LastSpentAt >= RegenDelayAfterSpend && Now >= NextRegenAt)
	{
		NextRegenAt = Now + RegenInterval / RegenScale;
		Gain(1, RegenScale > 1.f ? TEXT("regen, overdrive") : TEXT("regen"));
	}
}

FString UGOTAIronFragmentComponent::DescribeState() const
{
	return FString::Printf(TEXT("%s fragments=%d/%d sense=%d"), *GetNameSafe(GetOwner()), Fragments, MaxFragments, SenseAllowed() ? 1 : 0);
}

// ============================================================================ presentation

FString UGOTAIronFragmentComponent::DescribePresentation() const
{
	auto Count = [](const TArray<TObjectPtr<UStaticMeshComponent>>& Pieces, int32& OutHidden)
	{
		int32 Shown = 0;
		OutHidden = 0;
		for (const UStaticMeshComponent* M : Pieces)
		{
			if (M && M->IsVisible())
			{
				M->bHiddenInGame ? ++OutHidden : ++Shown;
			}
		}
		return Shown;
	};
	int32 OrbitHidden = 0, RingHidden = 0;
	const int32 OrbitShown = Count(Orbit, OrbitHidden);
	const int32 RingShown = Count(Ring, RingHidden);
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return FString::Printf(TEXT("%s [%s, %s] orbit drawn=%d blocked=%d ring drawn=%d blocked=%d (fragments %d, perimeter %d)"), *GetNameSafe(GetOwner()),
		GetOwner() && GetOwner()->HasAuthority() ? TEXT("server") : TEXT("client"), Pawn && Pawn->IsLocallyControlled() ? TEXT("owner") : TEXT("observer"),
		OrbitShown, OrbitHidden, RingShown, RingHidden, Fragments, PerimeterCharges);
}

void UGOTAIronFragmentComponent::OnRep_Fragments()
{
	if (IsLocalOwner() && Fragments != LastLoggedCount)
	{
		UE_LOG(LogGOTAIron, Log, TEXT("IRON %s [client] now %d/%d"), *GetNameSafe(GetOwner()), Fragments, MaxFragments);
		LastLoggedCount = Fragments;
	}
}

bool UGOTAIronFragmentComponent::IsLocalOwner() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled();
}

bool UGOTAIronFragmentComponent::SenseAllowed() const
{
	// PvE only (author, 2026-11-28): Horde and Story mark enemies; Duel never does.
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS && (GS->IsA<AHordeGameState>() || GS->IsA<AGOTAStoryGameState>());
}

void UGOTAIronFragmentComponent::TickPresentation(float DeltaTime)
{
	AActor* Owner = GetOwner();
	if (!Owner || MaxFragments <= 0)
	{
		return;
	}
	if (!bOrbitTried)
	{
		const UGOTAHeroAbilityComponent* Abilities = Owner->FindComponentByClass<UGOTAHeroAbilityComponent>();
		const UGOTAAbilitySet* Set = Abilities ? Abilities->GetAbilitySet() : nullptr;
		if (!Set)
		{
			return; // the set arrives with the replicated HeroId
		}
		bOrbitTried = true;
		UStaticMesh* Mesh = Set->IronFragmentMesh.LoadSynchronous();
		UMaterialInterface* Mat = Set->IronFragmentMaterial.LoadSynchronous();
		USceneComponent* Root = Owner->GetRootComponent();
		for (int32 i = 0; Mesh && Root && i < MaxFragments; ++i)
		{
			UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner, *FString::Printf(TEXT("IronFragment%d"), i));
			M->SetStaticMesh(Mesh);
			if (Mat)
			{
				M->SetMaterial(0, Mat);
			}
			M->ComponentTags.Add(TEXT("GOTAHeroVisual")); // not a weapon: the hero body must not hide it
			M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			M->SetCastShadow(false);
			M->SetGenerateOverlapEvents(false);
			M->SetupAttachment(Root);
			M->SetRelativeScale3D(FVector(0.05f, 0.05f, 0.16f));
			M->SetVisibility(false);
			M->RegisterComponent();
			Orbit.Add(M);
			// The perimeter's ring piece for the same fragment: upright, larger, locked at the ring radius.
			UStaticMeshComponent* R = NewObject<UStaticMeshComponent>(Owner, *FString::Printf(TEXT("IronPerimeter%d"), i));
			R->SetStaticMesh(Mesh);
			if (Mat)
			{
				R->SetMaterial(0, Mat);
			}
			R->ComponentTags.Add(TEXT("GOTAHeroVisual")); // not a weapon: the hero body must not hide it
			R->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			R->SetCastShadow(false);
			R->SetGenerateOverlapEvents(false);
			R->SetupAttachment(Root);
			R->SetRelativeScale3D(FVector(0.08f, 0.08f, 0.3f));
			R->SetVisibility(false);
			R->RegisterComponent();
			Ring.Add(R);
		}
		UE_LOG(LogGOTAIron, Log, TEXT("IRON %s: orbit %d (%s)"), *GetNameSafe(Owner), Orbit.Num(), Mesh ? *Mesh->GetName() : TEXT("no mesh"));
	}
	OrbitAngle = FMath::Fmod(OrbitAngle + DeltaTime * 100.f, 360.f);
	const bool bShow = !UGOTACombatantObserver::IsCombatantDefeated(Owner);
	for (int32 i = 0; i < Orbit.Num(); ++i)
	{
		UStaticMeshComponent* M = Orbit[i];
		if (!M)
		{
			continue;
		}
		const bool bVisible = bShow && i < Fragments;
		M->SetVisibility(bVisible);
		if (bVisible)
		{
			const float A = FMath::DegreesToRadians(OrbitAngle + 360.f * i / FMath::Max(MaxFragments, 1));
			M->SetRelativeLocation(FVector(FMath::Cos(A) * 75.f, FMath::Sin(A) * 75.f, 25.f + 8.f * FMath::Sin(A * 2.f)));
			M->SetRelativeRotation(FRotator(30.f, FMath::RadiansToDegrees(A), 0.f));
		}
	}
	// Perimeter: the spent fragments, locked in a ring around her, turning fast; one disappears per interception.
	for (int32 i = 0; i < Ring.Num(); ++i)
	{
		UStaticMeshComponent* R = Ring[i];
		if (!R)
		{
			continue;
		}
		const bool bVisible = bShow && i < PerimeterCharges && PerimeterRadius > 0.f;
		R->SetVisibility(bVisible);
		if (bVisible)
		{
			const float A = FMath::DegreesToRadians(-2.5f * OrbitAngle + 360.f * i / FMath::Max(PerimeterCharges, 1));
			R->SetRelativeLocation(FVector(FMath::Cos(A) * PerimeterRadius, FMath::Sin(A) * PerimeterRadius, 0.f));
			R->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(A), 0.f));
		}
	}
}

void UGOTAIronFragmentComponent::DrawHUD(AHUD* HUD, UCanvas* Canvas)
{
	if (!HUD || !Canvas || MaxFragments <= 0 || !IsLocalOwner() || HUD->GetOwningPawn() != GetOwner())
	{
		return;
	}
	// Fragment pips (temporary presentation): bottom centre, filled for each fragment she holds.
	const float Pip = 14.f, Gap = 6.f;
	const float Width = MaxFragments * Pip + (MaxFragments - 1) * Gap;
	const float X0 = Canvas->ClipX * 0.5f - Width * 0.5f, Y0 = Canvas->ClipY * 0.76f;
	const FLinearColor Steel(0.75f, 0.82f, 0.9f, 0.95f), Empty(0.2f, 0.22f, 0.25f, 0.6f);
	for (int32 i = 0; i < MaxFragments; ++i)
	{
		Canvas->K2_DrawBox(FVector2D(X0 + i * (Pip + Gap), Y0), FVector2D(Pip, Pip), 1.5f, i < Fragments ? Steel : Empty);
		if (i < Fragments)
		{
			FCanvasTileItem Fill(FVector2D(X0 + i * (Pip + Gap) + 3.f, Y0 + 3.f), FVector2D(Pip - 6.f, Pip - 6.f), Steel);
			Canvas->DrawItem(Fill);
		}
	}
	Canvas->SetDrawColor(FColor(190, 205, 225));
	Canvas->DrawText(GEngine->GetSmallFont(), FString::Printf(TEXT("IRON %d/%d"), Fragments, MaxFragments), X0, Y0 + Pip + 4.f);

	// Living Arsenal: the form the next press would make, as the server decides it (temporary text presentation).
	if (const UGOTAHeroAbilityComponent* Abilities = GetOwner()->FindComponentByClass<UGOTAHeroAbilityComponent>())
	{
		bool bHasArsenal = false;
		for (int32 i = 0; i < Abilities->GetNumAbilities(); ++i)
		{
			bHasArsenal |= Abilities->GetAbility(i) && Abilities->GetAbility(i)->Kind == EGOTAAbilityKind::IronArsenal;
		}
		if (bHasArsenal)
		{
			const EGOTAArsenalForm Next = Abilities->GetArsenalPreview();
			const TCHAR* Label = Next == EGOTAArsenalForm::Striker ? TEXT("STRIKER") : Next == EGOTAArsenalForm::Spear ? TEXT("SPEAR")
				: Next == EGOTAArsenalForm::Shield ? TEXT("SHIELD") : TEXT("-");
			Canvas->DrawText(GEngine->GetSmallFont(), FString::Printf(TEXT("ARSENAL %s"), Label), X0 + 70.f, Y0 + Pip + 4.f);
			if (static_cast<uint8>(Next) != LastShownArsenal)
			{
				UE_LOG(LogGOTAIron, Log, TEXT("ARSENAL PREVIEW %s [%s] %s"), *GetNameSafe(GetOwner()), GetOwner()->HasAuthority() ? TEXT("server") : TEXT("client"), Label);
				LastShownArsenal = static_cast<uint8>(Next);
			}
		}
	}

	// Iron Sense (PvE only): mark every living enemy within SenseRadius, through walls.
	int32 Marks = 0;
	ON_SCOPE_EXIT
	{
		if (Marks != LastMarkCount)
		{
			UE_LOG(LogGOTAIron, Log, TEXT("IRON SENSE %s marks %d enem%s (%s)"), *GetNameSafe(GetOwner()), Marks, Marks == 1 ? TEXT("y") : TEXT("ies"),
				SenseAllowed() ? TEXT("PvE") : TEXT("Duel: off"));
			LastMarkCount = Marks;
		}
	};
	if (!SenseAllowed())
	{
		return;
	}
	const APawn* Me = Cast<APawn>(GetOwner());
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* P = *It;
		if (P == Me || P->IsPlayerControlled() || !UGOTACombatantObserver::FindDamageSystem(P) || UGOTACombatantObserver::IsCombatantDefeated(P)
			|| FVector::Dist(P->GetActorLocation(), Me->GetActorLocation()) > SenseRadius)
		{
			continue;
		}
		const FVector S = Canvas->Project(P->GetActorLocation() + FVector(0.f, 0.f, 110.f));
		if (S.Z <= 0.f)
		{
			continue; // behind the camera
		}
		const FLinearColor Mark(0.7f, 0.85f, 1.f, 0.85f);
		Canvas->K2_DrawBox(FVector2D(S.X - 9.f, S.Y - 9.f), FVector2D(18.f, 18.f), 2.f, Mark);
		Canvas->K2_DrawLine(FVector2D(S.X, S.Y - 14.f), FVector2D(S.X, S.Y + 14.f), 1.f, Mark);
		Canvas->K2_DrawLine(FVector2D(S.X - 14.f, S.Y), FVector2D(S.X + 14.f, S.Y), 1.f, Mark);
		++Marks;
	}
}

// ============================================================================ test commands

#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"

namespace GOTAIronCommands
{
	static UWorld* GameWorld()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.World() && (Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE))
			{
				return Ctx.World();
			}
		}
		return nullptr;
	}

	static void Dump(const TArray<FString>&)
	{
		UWorld* W = GameWorld();
		int32 N = 0;
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (const UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>())
			{
				UE_LOG(LogGOTAIron, Log, TEXT("IRON DUMP %s"), *C->DescribeState());
				UE_LOG(LogGOTAIron, Log, TEXT("IRON DRAW %s"), *C->DescribePresentation());
				++N;
			}
		}
		UE_LOG(LogGOTAIron, Log, TEXT("IRON DUMP %d fighter(s) with fragments"), N);
	}

	static void Set(const TArray<FString>& Args)
	{
		UWorld* W = GameWorld();
		const int32 Count = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>(); C && It->HasAuthority())
			{
				C->DebugSet(Count);
			}
		}
	}

	static void SpendCmd(const TArray<FString>& Args)
	{
		UWorld* W = GameWorld();
		const int32 Count = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1;
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>(); C && It->HasAuthority())
			{
				if (!C->Spend(Count, TEXT("test")))
				{
					UE_LOG(LogGOTAIron, Log, TEXT("IRON %s: cannot spend %d (has %d)"), *GetNameSafe(*It), Count, C->GetFragments());
				}
			}
		}
	}

	/** The nearest living hostile to Pawn (the attacker a test defense is credited to). */
	static APawn* NearestHostile(APawn* Pawn)
	{
		APawn* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (TActorIterator<APawn> It(Pawn->GetWorld()); It; ++It)
		{
			if (*It != Pawn && GOTAGAS::CanAffect(*It, Pawn) && !UGOTACombatantObserver::IsCombatantDefeated(*It))
			{
				const float D = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
				if (D < BestD)
				{
					BestD = D;
					Best = *It;
				}
			}
		}
		return Best;
	}

	/** gota.Iron.Note <block|parry|dodge> [self]: report a defensive success through the real rules. */
	static void Note(const TArray<FString>& Args)
	{
		UWorld* W = GameWorld();
		const FString K = Args.Num() > 0 ? Args[0].ToLower() : TEXT("block");
		const EGOTAIronDefense Kind = K == TEXT("parry") ? EGOTAIronDefense::Parry : K == TEXT("dodge") ? EGOTAIronDefense::PerfectDodge : EGOTAIronDefense::Block;
		const bool bSelf = Args.Num() > 1 && Args[1].Equals(TEXT("self"), ESearchCase::IgnoreCase);
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (It->FindComponentByClass<UGOTAIronFragmentComponent>() && It->HasAuthority())
			{
				UGOTAIronFragmentComponent::NoteDefense(*It, Kind, bSelf ? *It : NearestHostile(*It));
			}
		}
	}

	/** gota.Iron.Hit <amount>: the nearest hostile hits every fragment fighter with a blockable C++ hit (threshold test). */
	static void Hit(const TArray<FString>& Args)
	{
		UWorld* W = GameWorld();
		const float Amount = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 3.f;
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (It->FindComponentByClass<UGOTAIronFragmentComponent>() && It->HasAuthority())
			{
				APawn* From = NearestHostile(*It);
				const bool bLanded = From && FGOTABlueprintCombat::ApplyDamage(*It, From, Amount, true, true, TEXT("Stagger"));
				UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST hit %s with %.1f from %s (landed=%d)"), *GetNameSafe(*It), Amount, *GetNameSafe(From), bLanded ? 1 : 0);
			}
		}
	}

	/** gota.Iron.Regen <on|off>: tests pause regeneration so counts are exact. */
	static void Regen(const TArray<FString>& Args)
	{
		UWorld* W = GameWorld();
		const bool bOn = Args.Num() == 0 || !Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase);
		for (TActorIterator<APawn> It(W); W && It; ++It)
		{
			if (UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>(); C && It->HasAuthority())
			{
				C->DebugRegen(bOn);
			}
		}
	}

	/**
	 * gota.Iron.Barrage <count> [interval=0.5] [seconds=12]: server. Once any fighter's Perimeter is up, its nearest hostile
	 * fires <count> real delivery projectiles (10 damage, 1500 cm/s) at it, <interval> apart. Reactive, so a multiplayer
	 * test does not depend on the two scripts' clocks.
	 */
	static FTSTicker::FDelegateHandle BarrageHandle;
	static void Barrage(const TArray<FString>& Args)
	{
		int32 Left = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 3;
		const float Interval = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.5f;
		const double Until = FPlatformTime::Seconds() + (Args.Num() > 2 ? FCString::Atof(*Args[2]) : 12.f);
		if (BarrageHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(BarrageHandle);
		}
		UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST barrage armed: %d projectile(s)"), Left);
		double Next = 0.0;
		BarrageHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Left, Interval, Until, Next](float) mutable
		{
			UWorld* W = GameWorld();
			if (!W || Left <= 0 || FPlatformTime::Seconds() > Until)
			{
				UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST barrage finished (%d not fired)"), Left);
				BarrageHandle.Reset();
				return false;
			}
			if (FPlatformTime::Seconds() < Next)
			{
				return true;
			}
			for (TActorIterator<APawn> It(W); It; ++It)
			{
				const UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>();
				APawn* From = (C && It->HasAuthority() && C->GetPerimeterCharges() > 0) ? NearestHostile(*It) : nullptr;
				if (!From)
				{
					continue;
				}
				const FVector Dir = (It->GetActorLocation() - From->GetActorLocation()).GetSafeNormal2D();
				FGOTAEffectPayload Payload;
				Payload.Label = TEXT("TestBarrage");
				Payload.Damage = 10.f;
				GOTAGAS::FireProjectile(From, From->GetActorLocation() + Dir * 80.f, Dir, Payload, 1500.f, 30.f, 2500.f);
				--Left;
				Next = FPlatformTime::Seconds() + Interval;
				UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST barrage: %s fires at %s (%d left)"), *GetNameSafe(From), *GetNameSafe(*It), Left);
				break;
			}
			return true;
		}));
	}
	/**
	 * gota.Iron.Provoke <Function> [seconds=20]: server. Once any fighter's Living Arsenal Shield is up, its nearest
	 * hostile faces it and calls its Blueprint attack <Function> once (MeleeAttack for a player, ShortRangeAttack for the
	 * AI). Reactive, so a multiplayer test does not depend on the two scripts' clocks.
	 */
	static FTSTicker::FDelegateHandle ProvokeHandle;
	static void Provoke(const TArray<FString>& Args)
	{
		const FName Function = Args.Num() > 0 ? FName(*Args[0]) : FName(TEXT("MeleeAttack"));
		const double Until = FPlatformTime::Seconds() + (Args.Num() > 1 ? FCString::Atof(*Args[1]) : 20.f);
		// remote: only a Shield on a pawn this machine does not control (the listen host's own Shield is skipped).
		const bool bRemoteOnly = Args.Num() > 2 && Args[2].Equals(TEXT("remote"), ESearchCase::IgnoreCase);
		if (ProvokeHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(ProvokeHandle);
		}
		UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST provoke armed: %s"), *Function.ToString());
		ProvokeHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Function, Until, bRemoteOnly](float)
		{
			UWorld* W = GameWorld();
			if (!W || FPlatformTime::Seconds() > Until)
			{
				UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST provoke expired"));
				ProvokeHandle.Reset();
				return false;
			}
			for (TActorIterator<APawn> It(W); It; ++It)
			{
				const UGOTAIronFragmentComponent* C = It->FindComponentByClass<UGOTAIronFragmentComponent>();
				APawn* From = (C && It->HasAuthority() && C->IsReflecting() && !(bRemoteOnly && It->IsLocallyControlled())) ? NearestHostile(*It) : nullptr;
				UFunction* Fn = From ? From->FindFunction(Function) : nullptr;
				if (!Fn || Fn->ParmsSize != 0)
				{
					continue;
				}
				FRotator Face = (It->GetActorLocation() - From->GetActorLocation()).Rotation();
				Face.Pitch = 0.f;
				From->SetActorRotation(Face);
				if (AController* Ctrl = From->GetController())
				{
					Ctrl->SetControlRotation(Face);
				}
				From->ProcessEvent(Fn, nullptr);
				UE_LOG(LogGOTAIron, Log, TEXT("IRON TEST provoke: %s calls %s at %s (%.0f cm)"), *GetNameSafe(From), *Function.ToString(), *GetNameSafe(*It),
					FVector::Dist(From->GetActorLocation(), It->GetActorLocation()));
				ProvokeHandle.Reset();
				return false;
			}
			return true;
		}));
	}
	static FAutoConsoleCommand CmdProvoke(TEXT("gota.Iron.Provoke"), TEXT("Server: once a Shield is up, its nearest hostile calls Blueprint attack <Function> once [seconds]."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Provoke));

	static FAutoConsoleCommand CmdBarrage(TEXT("gota.Iron.Barrage"), TEXT("Server: once a Perimeter is up, its nearest hostile fires <count> projectiles [interval] [seconds]."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Barrage));

	static FAutoConsoleCommand CmdNote(TEXT("gota.Iron.Note"), TEXT("Server: report a defensive success: <block|parry|dodge> [self]."), FConsoleCommandWithArgsDelegate::CreateStatic(&Note));
	static FAutoConsoleCommand CmdHit(TEXT("gota.Iron.Hit"), TEXT("Server: a blockable C++ hit of <amount> from the nearest hostile."), FConsoleCommandWithArgsDelegate::CreateStatic(&Hit));
	static FAutoConsoleCommand CmdRegen(TEXT("gota.Iron.Regen"), TEXT("Server: fragment regeneration <on|off> (tests)."), FConsoleCommandWithArgsDelegate::CreateStatic(&Regen));
	static FAutoConsoleCommand CmdDump(TEXT("gota.Iron.Dump"), TEXT("Log every fighter's iron fragments."), FConsoleCommandWithArgsDelegate::CreateStatic(&Dump));
	static FAutoConsoleCommand CmdSet(TEXT("gota.Iron.Set"), TEXT("Server: set every fragment fighter's count: <n>."), FConsoleCommandWithArgsDelegate::CreateStatic(&Set));
	static FAutoConsoleCommand CmdSpend(TEXT("gota.Iron.Spend"), TEXT("Server: spend <n> fragments on every fragment fighter."), FConsoleCommandWithArgsDelegate::CreateStatic(&SpendCmd));
}
#endif
