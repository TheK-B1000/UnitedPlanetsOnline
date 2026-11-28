// White Tiger Studios 2024

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GOTAIronFragmentComponent.generated.h"

class AHUD;
class UCanvas;
class UGOTAAbilitySet;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

/** The defensive success that may earn fragments (and always exposes its attacker, Iron Sense). */
UENUM()
enum class EGOTAIronDefense : uint8
{
	Block,
	Parry,
	PerfectDodge
};

/**
 * Ayla's iron fragments (Checkpoint 3, Docs/GOTA_AYLA_ABILITIES_PROPOSAL.md) and her passive, Iron Sense.
 *
 * Added by the server to a fighter whose ability set has MaxIronFragments > 0. Server-authoritative: the server decides
 * every gain and spend, and clients only draw the replicated count (HUD pips and the fragments orbiting her).
 *
 * Earning (server, UGOTADuelFighterComponent reports each defensive success through NoteDefense):
 *   - a block +1, a parry +2, a perfect dodge +2, against a hostile combatant's real attack only (a C++ hit of at least
 *     5 damage; a Blueprint attack, which always deals at least 5);
 *   - at most one reward event per attacker every 1.5 s (an event still gives its 1 or 2);
 *   - plain blocks give at most 3 fragments in any 10 s;
 *   - passive regeneration +1 every 2 s once 3 s have passed without a spend;
 *   - capped at MaxIronFragments; reset to 0 when a round starts and when she is defeated.
 * Iron Sense: every such defensive success exposes the attacker (Vulnerable 0.15 for 3 s, bosses 0.08; at most once
 * a second per target), and in Horde and Story her own screen marks enemies within 12 m. Duel has no marks.
 */
UCLASS(ClassGroup = (GOTA))
class WAROFGODS_API UGOTAIronFragmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UGOTAIronFragmentComponent();

	/** Server: add (or reuse) on Pawn when Set gives fragments; removes nothing otherwise. */
	static UGOTAIronFragmentComponent* ApplyForSet(APawn* Pawn, const UGOTAAbilitySet* Set);
	/** Server: Defender (any fighter) succeeded at Kind against Attacker. Does nothing unless Defender has fragments. */
	static void NoteDefense(AActor* Defender, EGOTAIronDefense Kind, AActor* Attacker);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	int32 GetFragments() const { return Fragments; }
	int32 GetMaxFragments() const { return MaxFragments; }
	/** Server: spend Count fragments; false (nothing spent) if she has fewer. */
	bool Spend(int32 Count, const TCHAR* Why);
	/** Server, tests: set the count directly (clamped). */
	void DebugSet(int32 Count);
	/** Server, tests: pause or resume passive regeneration (resuming restarts its clock). */
	void DebugRegen(bool bOn);
	FString DescribeState() const;

	// Tunables (provisional, author-approved defaults 2026-11-28)
	float BlockThreatMinimum = 5.f;
	float PerAttackerGap = 1.5f;
	int32 BlockCapCount = 3;
	float BlockCapWindow = 10.f;
	float RegenDelayAfterSpend = 3.f;
	float RegenInterval = 2.f;
	float ExposeDuration = 3.f;
	float ExposeMagnitude = 0.15f;
	float ExposeMagnitudeBoss = 0.08f;
	float ExposeGap = 1.f;
	float SenseRadius = 1200.f;

protected:
	UFUNCTION()
	void OnRep_Fragments();

	void TickServer(double Now);
	void TickPresentation(float DeltaTime);
	void Gain(int32 Count, const TCHAR* Why);
	void Expose(APawn* Attacker, double Now);
	void ResetFragments(const TCHAR* Why);
	void DrawHUD(AHUD* HUD, UCanvas* Canvas);
	bool SenseAllowed() const;
	bool IsLocalOwner() const;

	UPROPERTY(ReplicatedUsing = OnRep_Fragments)
	int32 Fragments = 0;

	UPROPERTY(Replicated)
	int32 MaxFragments = 0;

	// Server bookkeeping
	double LastSpentAt = -100.0;
	double NextRegenAt = 0.0;
	bool bWasLive = false;
	bool bWasDefeated = false;
	TMap<TWeakObjectPtr<AActor>, double> LastRewardFrom;
	TMap<TWeakObjectPtr<AActor>, double> LastExposed;
	TArray<double> BlockGains;

	// Presentation (every peer): fragments orbiting her, drawn from the replicated count. The mesh and material come
	// from her ability set (IronFragmentMesh / IronFragmentMaterial), which every peer loads from the replicated HeroId.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Orbit;
	bool bOrbitTried = false;
	float OrbitAngle = 0.f;
	FDelegateHandle HUDHandle;
	int32 LastLoggedCount = -1;
	int32 LastMarkCount = -1;
};
