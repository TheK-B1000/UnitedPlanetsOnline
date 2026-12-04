// White Tiger Studios 2024

#include "Abilities/GOTAIronDominion.h"
#include "Abilities/GAS/GOTAAbilitySystemComponent.h"
#include "Abilities/GAS/GOTAGameplayTags.h"
#include "Abilities/GAS/GOTAStatusEffects.h"
#include "Abilities/GOTAHeroAbilityComponent.h"
#include "Abilities/GOTAIronFragmentComponent.h"
#include "Arenas/Duel/DuelGameState.h"
#include "Bosses/GOTABossComponent.h"
#include "Combat/GOTACombatantObserver.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Particles/ParticleSystem.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GOTAIronDominion)

DEFINE_LOG_CATEGORY_STATIC(LogGOTADominion, Log, All);

namespace
{
	constexpr int32 ShardCount = 16;
	constexpr float ShardLowZ = -75.f;    // the floor is about 90 cm below the zone's centre (her capsule centre)
	constexpr float ShardArmedZ = 60.f;
	constexpr float ShellBaseZ = -90.f;
	constexpr float ShellHeightScale = 0.55f;
	constexpr float HeightBand = 250.f;   // the zone's own vertical reach (AGOTAEffectZone::Covers)
}

AGOTAIronDominionZone::AGOTAIronDominionZone()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AGOTAIronDominionZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AGOTAIronDominionZone, ShellMesh, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AGOTAIronDominionZone, ShellMaterial, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AGOTAIronDominionZone, ShardMesh, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AGOTAIronDominionZone, ShardMaterial, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AGOTAIronDominionZone, bShowsCapture, COND_InitialOnly);
}

// ============================================================================ server: rules

void AGOTAIronDominionZone::ConfigureDominion(const FGOTADominionRules& InRules)
{
	if (!HasAuthority())
	{
		return;
	}
	Rules = InRules;
	bShowsCapture = Rules.bCapturesProjectiles;
	const double Now = GetWorld()->GetTimeSeconds();
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s placed: radius %.0f, arms in %.1fs, active %.1fs; strike %.1f every %.1fs (boss x%.2f); slow x%.2f (boss x%.2f), exposed x%.2f (boss x%.2f); captures projectiles=%d"),
		*GetNameSafe(GetCaster()), Radius, ArmDelay, EndTime - Now - ArmDelay, Payload.Damage, Interval, Rules.BossDamageScale, Rules.Slow, Rules.SlowBoss,
		Rules.Expose, Rules.ExposeBoss, Rules.bCapturesProjectiles ? 1 : 0);
}

void AGOTAIronDominionZone::Pulse()
{
	if (SourceIsGone())
	{
		Expire(TEXT("source gone or round over"));
		return;
	}
	UWorld* World = GetWorld();
	if (!bActive)
	{
		// Armed: nothing happened before this moment, so anyone who left during the telegraph is untouched.
		bAnnounceArming = false;
		bActive = true;
		UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s armed"), *GetNameSafe(GetCaster()));
		Multicast_Impact(GetActorLocation()); // the zone's reliable arm: every screen shows it active by now
		GetWorldTimerManager().SetTimer(PresenceTimer, this, &AGOTAIronDominionZone::TickPresence, PresenceInterval, true);
		TickPresence();
		return;
	}
	TickPresence(); // who is inside right now
	if (HasExpired())
	{
		return;
	}
	// One fragment strike on each enemy inside: the delivery path's hit (element, resistance, the victim's damage system,
	// block), no stagger, no interrupt. Bosses take BossDamageScale of it.
	TArray<TWeakObjectPtr<APawn>> Targets;
	Inside.GetKeys(Targets);
	TArray<FVector_NetQuantize> Where;
	int32 Landed = 0;
	++Strikes;
	for (const TWeakObjectPtr<APawn>& Weak : Targets)
	{
		APawn* P = Weak.Get();
		const FInside* State = Inside.Find(Weak);
		if (!P || !State)
		{
			continue;
		}
		FGOTAEffectPayload Strike = Payload;
		if (State->bBoss)
		{
			Strike.Damage *= Rules.BossDamageScale;
		}
		Landed += GOTAGAS::DeliverEffect(P, Source.Get(), Strike) ? 1 : 0;
		Where.Add(P->GetActorLocation());
	}
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s strike %d: %d inside, %d landed"), *GetNameSafe(GetCaster()), Strikes, Targets.Num(), Landed);
	if (Where.Num() > 0)
	{
		Multicast_Strikes(Where);
	}
	RefillCaster(TEXT("strike"));
	if (World->GetTimeSeconds() + KINDA_SMALL_NUMBER >= EndTime)
	{
		Expire(TEXT("duration"));
	}
}

void AGOTAIronDominionZone::TickPresence()
{
	if (!IsActive())
	{
		return;
	}
	if (SourceIsGone())
	{
		Expire(TEXT("source gone or round over"));
		return;
	}
	APawn* Caster = GetCaster();
	TSet<APawn*> Present;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* P = *It;
		// The shared rules: a living hostile combatant, never an ally or a Veiled fighter.
		if (!GOTAGAS::CanAffect(Caster, P) || !Covers(P))
		{
			continue;
		}
		Present.Add(P);
		FInside* State = Inside.Find(P);
		if (!State)
		{
			FInside Entered;
			Entered.bBoss = P->FindComponentByClass<UGOTABossComponent>() != nullptr;
			State = &Inside.Add(P, Entered);
			UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s: %s enters%s"), *GetNameSafe(Caster), *GetNameSafe(P), Entered.bBoss ? TEXT(" (boss)") : TEXT(""));
		}
		KeepLease(P, *State);
	}
	for (auto It = Inside.CreateIterator(); It; ++It)
	{
		APawn* P = It->Key.Get();
		if (P && Present.Contains(P))
		{
			continue;
		}
		const UGOTAHeroAbilityComponent* Abilities = P ? P->FindComponentByClass<UGOTAHeroAbilityComponent>() : nullptr;
		const TCHAR* Why = !P ? TEXT("gone") : UGOTACombatantObserver::IsCombatantDefeated(P) ? TEXT("defeated")
			: (Abilities && Abilities->IsUntargetable()) ? TEXT("veiled") : TEXT("left");
		ReleaseLease(P, Why);
		It.RemoveCurrent();
	}
	const bool bIn = Caster && !UGOTACombatantObserver::IsCombatantDefeated(Caster) && Covers(Caster);
	if (bIn != bCasterInside)
	{
		bCasterInside = bIn;
		UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s: caster %s"), *GetNameSafe(Caster), bIn ? TEXT("inside (free iron)") : TEXT("outside (no bonuses)"));
		if (bIn)
		{
			RefillCaster(TEXT("inside"));
		}
	}
}

void AGOTAIronDominionZone::KeepLease(APawn* P, FInside& State)
{
	auto Keep = [&](EGOTAStatus Status, float Magnitude, bool& bResisted, const TCHAR* What)
	{
		if (bResisted || Magnitude <= 0.f)
		{
			return;
		}
		// Refreshed only when it is about to run out: a longer status from another source is never shortened.
		if (GOTAGAS::HasStatus(P, Status) && GOTAGAS::GetStatusRemaining(P, Status) > LeaseRefreshBelow)
		{
			return;
		}
		// The existing status entry point: immunity, resistance, the stronger-wins rule and the overlay all apply.
		UGOTAHeroAbilityComponent::ApplyStatusTo(P, Status, LeaseSeconds, Magnitude, GetCaster());
		if (!GOTAGAS::HasStatus(P, Status))
		{
			bResisted = true; // immune: not asked again while it stays inside (one "resists" for the visit)
			UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s: %s resists the %s"), *GetNameSafe(GetCaster()), *GetNameSafe(P), What);
		}
	};
	Keep(EGOTAStatus::Slowed, State.bBoss ? Rules.SlowBoss : Rules.Slow, State.bSlowResisted, TEXT("slow"));
	Keep(EGOTAStatus::Vulnerable, State.bBoss ? Rules.ExposeBoss : Rules.Expose, State.bExposeResisted, TEXT("exposure"));
}

void AGOTAIronDominionZone::ReleaseLease(APawn* P, const TCHAR* Why)
{
	if (!P)
	{
		UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s: a target is gone"), *GetNameSafe(GetCaster()));
		return;
	}
	// Only the dome's own lease ends here: a status with more time left than a lease came from something else and stays.
	UGOTAAbilitySystemComponent* ASC = UGOTAAbilitySystemComponent::Find(P);
	int32 Removed = 0;
	int32 Kept = 0;
	const TPair<EGOTAStatus, FGameplayTag> Leased[] = { { EGOTAStatus::Slowed, GOTATags::Status_Slowed }, { EGOTAStatus::Vulnerable, GOTATags::Status_Vulnerable } };
	for (const TPair<EGOTAStatus, FGameplayTag>& L : Leased)
	{
		if (!ASC || !GOTAGAS::HasStatus(P, L.Key))
		{
			continue;
		}
		if (GOTAGAS::GetStatusRemaining(P, L.Key) <= LeaseSeconds + 0.05f)
		{
			Removed += ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(L.Value)) > 0 ? 1 : 0;
		}
		else
		{
			++Kept;
		}
	}
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s: %s %s: %d dome status(es) removed, %d longer one(s) kept"), *GetNameSafe(GetCaster()), *GetNameSafe(P), Why, Removed, Kept);
}

void AGOTAIronDominionZone::RefillCaster(const TCHAR* Why)
{
	APawn* Caster = GetCaster();
	if (!Caster || !bCasterInside)
	{
		return;
	}
	if (UGOTAIronFragmentComponent* Iron = Caster->FindComponentByClass<UGOTAIronFragmentComponent>())
	{
		Iron->RefillFromDominion(Why);
	}
}

void AGOTAIronDominionZone::OnExpired(const TCHAR* Why)
{
	const bool bWasActive = bActive;
	bActive = false;
	for (auto It = Inside.CreateIterator(); It; ++It)
	{
		ReleaseLease(It->Key.Get(), *FString::Printf(TEXT("dome ended (%s)"), Why));
	}
	Inside.Reset();
	bCasterInside = false;
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s ended (%s)%s: %d strike(s), %d projectile(s) captured"), *GetNameSafe(GetCaster()), Why,
		bWasActive ? TEXT("") : TEXT(" before arming"), Strikes, Captured);
}

bool AGOTAIronDominionZone::CaptureAlong(const AGOTAProjectile* Projectile, const FVector& Start, const FVector& Dir, float Length, float& OutAlong) const
{
	if (!IsActive() || !Rules.bCapturesProjectiles || !Projectile)
	{
		return false;
	}
	// Hostile delivery projectiles only: never her own, an ally's, or one whose source is gone.
	const APawn* Caster = GetCaster();
	const AActor* Shooter = Projectile->Source.Get();
	if (!Caster || !Shooter || Shooter == Caster || !GOTAGAS::AreOpposed(Shooter, Caster))
	{
		return false;
	}
	return EdgeAlong(Start, Dir, Length, OutAlong);
}

bool AGOTAIronDominionZone::StopsLaneAlong(const AGOTAProjectile* Projectile, const FVector& From, const FVector& Dir, float Length, float& OutAlong) const
{
	if (HasAuthority())
	{
		return CaptureAlong(Projectile, From, Dir, Length, OutAlong); // the listen server's own screen: the real rule
	}
	// A client knows neither the rules nor the teams: the dome shown active, its capture flag, and the sides as
	// AGOTAEffectDelivery::ThreatensLocalViewer reads them (enemies oppose players; players oppose only in a Duel).
	if (!bShownActive || !bShowsCapture || !Projectile)
	{
		return false;
	}
	const APawn* Caster = Cast<APawn>(GetOwner());
	const APawn* Shooter = Cast<APawn>(Projectile->GetOwner());
	if (!Caster || !Shooter || Shooter == Caster)
	{
		return false;
	}
	const bool bCasterPlayer = Caster->IsPlayerControlled();
	const bool bShooterPlayer = Shooter->IsPlayerControlled();
	const bool bOpposed = bCasterPlayer != bShooterPlayer || (bCasterPlayer && GetWorld()->GetGameState<ADuelGameState>() != nullptr);
	return bOpposed && EdgeAlong(From, Dir, Length, OutAlong);
}

bool AGOTAIronDominionZone::EdgeAlong(const FVector& Start, const FVector& Dir, float Length, float& OutAlong) const
{
	const FVector C = GetActorLocation();
	auto InBand = [&C](const FVector& At) { return FMath::Abs(At.Z - C.Z) <= HeightBand; };
	const FVector2D Rel(Start.X - C.X, Start.Y - C.Y);
	const float R = Radius;
	if (Rel.SizeSquared() <= R * R && InBand(Start))
	{
		OutAlong = 0.f; // already inside (fired from within, or the dome armed over it)
		return true;
	}
	// Where the step first crosses the edge (horizontal circle), if it does on this step.
	const FVector2D D(Dir.X, Dir.Y);
	const float A = D.SizeSquared();
	if (A < KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const float B = 2.f * FVector2D::DotProduct(Rel, D);
	const float Cc = Rel.SizeSquared() - R * R;
	const float Disc = B * B - 4.f * A * Cc;
	if (Disc < 0.f)
	{
		return false;
	}
	const float T = (-B - FMath::Sqrt(Disc)) / (2.f * A);
	if (T < 0.f || T > Length || !InBand(Start + Dir * T))
	{
		return false;
	}
	OutAlong = T;
	return true;
}

void AGOTAIronDominionZone::OnCaptured(AGOTAProjectile* Projectile, const FVector& At)
{
	++Captured;
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION %s tears apart %s from %s (%d captured)"), *GetNameSafe(GetCaster()), Projectile ? *Projectile->Payload.Label.ToString() : TEXT("?"),
		Projectile ? *GetNameSafe(Projectile->Source.Get()) : TEXT("?"), Captured);
	Multicast_Strikes({ FVector_NetQuantize(At) });
}

AGOTAIronDominionZone* AGOTAIronDominionZone::FindActiveCovering(const APawn* Caster)
{
	const UWorld* World = Caster ? Caster->GetWorld() : nullptr;
	if (!World || UGOTACombatantObserver::IsCombatantDefeated(Caster))
	{
		return nullptr;
	}
	for (TActorIterator<AGOTAIronDominionZone> It(World); It; ++It)
	{
		if (It->Source.Get() == Caster && It->IsActive() && It->Covers(Caster))
		{
			return *It;
		}
	}
	return nullptr;
}

void AGOTAIronDominionZone::ExpireOthers(const APawn* Caster, const AGOTAIronDominionZone* Keep)
{
	const UWorld* World = Caster ? Caster->GetWorld() : nullptr;
	for (TActorIterator<AGOTAIronDominionZone> It(World); World && It; ++It)
	{
		if (*It != Keep && It->Source.Get() == Caster && !It->HasExpired())
		{
			It->Expire(TEXT("replaced"));
		}
	}
}

FString AGOTAIronDominionZone::Describe(const APawn* Caster)
{
	FString Out;
	const UWorld* World = Caster ? Caster->GetWorld() : nullptr;
	for (TActorIterator<AGOTAIronDominionZone> It(World); World && It; ++It)
	{
		if (It->Source.Get() != Caster || It->HasExpired())
		{
			continue;
		}
		Out += FString::Printf(TEXT("%sdominion=[active=%d inside=%d casterInside=%d strikes=%d captured=%d left=%.1f]"), Out.IsEmpty() ? TEXT("") : TEXT(" "),
			It->IsActive() ? 1 : 0, It->Inside.Num(), It->Covers(Caster) ? 1 : 0, It->Strikes, It->Captured, FMath::Max(0.0, It->EndTime - World->GetTimeSeconds()));
	}
	return Out;
}

// ============================================================================ drawing (every screen)

void AGOTAIronDominionZone::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer)
	{
		SetActorTickEnabled(true); // the shards animate through the telegraph and while active
	}
}

void AGOTAIronDominionZone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds); // the zone's arming countdown (it switches ticking off once shown armed)
	if (GetNetMode() == NM_DedicatedServer || HasExpired())
	{
		return;
	}
	SetActorTickEnabled(true);
	EnsurePresentation();
	const float Now = GetWorld()->GetTimeSeconds();
	const float Progress = GetShownArmProgress();
	ShardAngle = FMath::Fmod(ShardAngle + DeltaSeconds * (bShownActive ? 70.f : 25.f), 360.f);
	for (int32 i = 0; i < Shards.Num(); ++i)
	{
		UStaticMeshComponent* S = Shards[i];
		if (!S)
		{
			continue;
		}
		const float Deg = ShardAngle + 360.f * i / Shards.Num();
		const float Rad = FMath::DegreesToRadians(Deg);
		float Z;
		float Scale;
		if (!bShownActive)
		{
			// Telegraph: the fragments rise out of the ground along the edge and flicker until the dome is armed.
			Z = FMath::Lerp(ShardLowZ, ShardArmedZ, Progress);
			Scale = 0.85f + 0.3f * FMath::Abs(FMath::Sin(Now * 14.f + i));
		}
		else
		{
			// Active: they circle the edge fast, bobbing.
			Z = ShardArmedZ + 25.f * FMath::Sin(Rad * 3.f + Now * 2.f);
			Scale = 1.f;
		}
		S->SetRelativeLocation(FVector(FMath::Cos(Rad) * Radius, FMath::Sin(Rad) * Radius, Z));
		S->SetRelativeRotation(FRotator(0.f, Deg, bShownActive ? 35.f : 0.f));
		S->SetRelativeScale3D(FVector(0.22f, 0.22f, 0.55f) * Scale);
	}
	if (Shell)
	{
		Shell->SetVisibility(bShownActive);
		if (bShownActive)
		{
			// Grows over a quarter second from the ground when it turns active.
			const float Grow = FMath::Clamp((Now - ShownActiveAt) / 0.25f, 0.05f, 1.f);
			const float S = Radius / 50.f; // the engine sphere is 100 cm across
			Shell->SetRelativeScale3D(FVector(S, S, S * ShellHeightScale * Grow));
		}
	}
}

void AGOTAIronDominionZone::EnsurePresentation()
{
	if (bPresentationTried || !ShardMesh)
	{
		return; // the meshes come with the zone's first replication (on the host, right after spawning)
	}
	bPresentationTried = true;
	USceneComponent* Root = GetRootComponent();
	auto Make = [&](UStaticMesh* Mesh, UMaterialInterface* Mat, const TCHAR* Name) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this, Name);
		M->SetStaticMesh(Mesh);
		if (Mat)
		{
			M->SetMaterial(0, Mat);
		}
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->SetGenerateOverlapEvents(false);
		M->SetupAttachment(Root);
		M->RegisterComponent();
		return M;
	};
	for (int32 i = 0; i < ShardCount; ++i)
	{
		Shards.Add(Make(ShardMesh, ShardMaterial, *FString::Printf(TEXT("DominionShard%d"), i)));
	}
	if (ShellMesh)
	{
		Shell = Make(ShellMesh, ShellMaterial, TEXT("DominionShell"));
		Shell->SetRelativeLocation(FVector(0.f, 0.f, ShellBaseZ));
		Shell->SetVisibility(false);
	}
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION MARK %s [%s] telegraph: %d shards, shell=%d, arming %.0f%%"), *GetNameSafe(GetOwner()),
		HasAuthority() ? TEXT("server") : TEXT("client"), Shards.Num(), Shell ? 1 : 0, GetShownArmProgress() * 100.f);
}

void AGOTAIronDominionZone::OnShownArmed()
{
	if (bShownActive)
	{
		return;
	}
	bShownActive = true;
	ShownActiveAt = GetWorld()->GetTimeSeconds();
	UE_LOG(LogGOTADominion, Log, TEXT("DOMINION MARK %s [%s] active shown"), *GetNameSafe(GetOwner()), HasAuthority() ? TEXT("server") : TEXT("client"));
}

void AGOTAIronDominionZone::Multicast_Strikes_Implementation(const TArray<FVector_NetQuantize>& Where)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!HasAuthority())
	{
		UE_LOG(LogGOTADominion, Log, TEXT("DOMINION MARK client strikes shown: %d"), Where.Num());
	}
	for (const FVector_NetQuantize& At : Where)
	{
		if (ImpactFX)
		{
			UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), ImpactFX.Get(), FTransform(FRotator::ZeroRotator, FVector(At), FVector(FXScale)));
		}
	}
}
