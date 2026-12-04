// White Tiger Studios 2024
//
// Ayla's Iron Dominion (Checkpoint 3.5, Docs/GOTA_AYLA_ABILITIES_PROPOSAL.md): her ultimate, built on the existing effect
// zone. The zone already owns the replicated radius, the arming telegraph (each screen counts down less half its ping; the
// server's reliable arm turns it active if that comes first), the server pulse timer and cleanup on reset, round end and
// the caster's defeat. This class adds only the dome's own rules, all on the server:
//   - while armed, every enemy inside is Slowed and Exposed (Vulnerable) for as long as it stays: short refreshed leases
//     of the existing statuses that never shorten a longer status from another source, and whose own lease is removed
//     the moment the enemy leaves, is Veiled, dies or the dome ends;
//   - every interval after arming, a fragment strike on each enemy inside through GOTAGAS::DeliverEffect (blockable,
//     no stagger); bosses get the slow and the strike x BossScale, their immunities still apply;
//   - hostile delivery projectiles entering it are destroyed (AGOTAProjectile's sweep asks CaptureAlong);
//   - its caster, while inside, is refilled to her fragment cap every interval, and her iron abilities are free.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GAS/GOTAEffectDelivery.h"
#include "GOTAIronDominion.generated.h"

class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** The rules the caster's ability gives one dome (server). */
struct FGOTADominionRules
{
	float Slow = 0.f;
	float SlowBoss = 0.f;
	float Expose = 0.f;
	float ExposeBoss = 0.f;
	float BossDamageScale = 1.f;
	bool bCapturesProjectiles = false;
	float ArsenalCooldownScale = 1.f;
};

UCLASS(NotBlueprintable)
class WAROFGODS_API AGOTAIronDominionZone : public AGOTAEffectZone
{
	GENERATED_BODY()

public:
	AGOTAIronDominionZone();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	/** Server, right after GOTAGAS::SpawnZone created it: its rules. */
	void ConfigureDominion(const FGOTADominionRules& InRules);

	/** Server: Caster's own active dome that she stands in now (free iron, refills), or null. */
	static AGOTAIronDominionZone* FindActiveCovering(const APawn* Caster);
	/** Server: end Caster's other domes (a new one replaces them). */
	static void ExpireOthers(const APawn* Caster, const AGOTAIronDominionZone* Keep);
	/** Server, tests: one line per dome of Caster ("" if none). */
	static FString Describe(const APawn* Caster);

	/** Server: armed and not over. */
	bool IsActive() const { return bActive && !HasExpired(); }
	float GetArsenalCooldownScale() const { return Rules.ArsenalCooldownScale; }

	virtual bool CaptureAlong(const AGOTAProjectile* Projectile, const FVector& From, const FVector& Dir, float Length, float& OutAlong) const override;
	virtual void OnCaptured(AGOTAProjectile* Projectile, const FVector& At) override;
	virtual bool StopsLaneAlong(const AGOTAProjectile* Projectile, const FVector& From, const FVector& Dir, float Length, float& OutAlong) const override;

	/** Drawing (every screen, sent once): this dome destroys hostile projectiles (its warning lanes stop at the edge). */
	UPROPERTY(Replicated) bool bShowsCapture = false;

	/** Drawing (every screen, sent once): the shell and the fragments that ring the dome. Preloaded with the ability set. */
	UPROPERTY(Replicated) TObjectPtr<UStaticMesh> ShellMesh;
	UPROPERTY(Replicated) TObjectPtr<UMaterialInterface> ShellMaterial;
	UPROPERTY(Replicated) TObjectPtr<UStaticMesh> ShardMesh;
	UPROPERTY(Replicated) TObjectPtr<UMaterialInterface> ShardMaterial;

	/** Seconds an enemy keeps the slow and the exposure after the last refresh (they are refreshed while inside). */
	static constexpr float LeaseSeconds = 1.f;
	static constexpr float LeaseRefreshBelow = 0.5f;
	static constexpr float PresenceInterval = 0.1f;

protected:
	virtual void BeginPlay() override;
	virtual void Pulse() override;
	virtual void OnShownArmed() override;
	virtual void OnExpired(const TCHAR* Why) override;

	/** Drawing: a fragment strike (or a captured projectile) at each location. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Strikes(const TArray<FVector_NetQuantize>& Where);

private:
	struct FInside
	{
		bool bBoss = false;
		bool bSlowResisted = false;
		bool bExposeResisted = false;
	};

	/** Server, every PresenceInterval while active: who is inside now; entering, staying and leaving. */
	void TickPresence();
	void KeepLease(APawn* P, FInside& State);
	void ReleaseLease(APawn* P, const TCHAR* Why);
	void RefillCaster(const TCHAR* Why);
	APawn* GetCaster() const { return Cast<APawn>(Source.Get()); }
	/** Where a step Start + Dir * [0, Length] first meets the dome (0 if it starts inside), if it does. */
	bool EdgeAlong(const FVector& Start, const FVector& Dir, float Length, float& OutAlong) const;

	FGOTADominionRules Rules;
	TMap<TWeakObjectPtr<APawn>, FInside> Inside;
	FTimerHandle PresenceTimer;
	bool bActive = false;
	bool bCasterInside = false;
	int32 Strikes = 0;
	int32 Captured = 0;

	// Drawing (local)
	void EnsurePresentation();
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Shell;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Shards;
	bool bPresentationTried = false;
	bool bShownActive = false;
	float ShardAngle = 0.f;
	float ShownActiveAt = 0.f;
};
