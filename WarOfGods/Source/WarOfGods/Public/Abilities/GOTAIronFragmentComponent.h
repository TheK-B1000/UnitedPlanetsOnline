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
	/** BlockedAmount: the blocked hit's real damage as the Blueprint reported it (-1 if unknown); the Shield reflects half. */
	static void NoteDefense(AActor* Defender, EGOTAIronDefense Kind, AActor* Attacker, float BlockedAmount = -1.f);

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
	/** Server, Cybernetic Overdrive: regeneration speed (2 = twice as fast; 0 = none, Burnout; 1 = normal). */
	void SetRegenScale(float Scale, const TCHAR* Why);
	float GetRegenScale() const { return RegenScale; }
	/** Server, Iron Dominion: she is inside her own active dome, so she is refilled to the cap (logged with Why). */
	void RefillFromDominion(const TCHAR* Why);
	FString DescribeState() const;
	/** This peer's drawing: orbit and ring pieces actually drawable (visible and not hidden in game). */
	FString DescribePresentation() const;

	/** Server, Thousand Blades' Perimeter: Charges fragments lock into a ring of Radius for Duration. Replaces any ring. */
	void StartPerimeter(int32 Charges, float Duration, float Radius);
	int32 GetPerimeterCharges() const { return PerimeterCharges; }
	/** Any peer: Pawn's perimeter ring radius while it has charges, else 0 (the projectile sweep widens its catch to it). */
	static float PerimeterRadiusFor(const APawn* Pawn);
	/** Server: a hostile delivery projectile reached Victim's ring. Spends a charge and returns true, or false if no ring. */
	static bool TryIntercept(APawn* Victim, FName Label);
	/**
	 * Server, Living Arsenal's Shield: for Duration, each plain block of a hostile's Blueprint melee attack returns Fraction
	 * of its real damage to the attacker (at most once per attacker every ReflectGap). Never reflected: parries,
	 * abilities, projectiles and any other C++ hit, friendly or self hits, and reflected damage itself.
	 */
	void StartReflect(float Duration, float Fraction);
	bool IsReflecting() const { return ReflectUntil > 0.0; }
	float ReflectGap = 0.5f;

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

	UFUNCTION()
	void OnRep_Perimeter();

	void EndPerimeter(const TCHAR* Why);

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

	/** Perimeter charges left (0 = no ring) and the ring's radius; every peer draws the ring from these. */
	UPROPERTY(ReplicatedUsing = OnRep_Perimeter)
	int32 PerimeterCharges = 0;

	UPROPERTY(Replicated)
	float PerimeterRadius = 0.f;

	double PerimeterEndsAt = 0.0;
	int32 LastLoggedPerimeter = 0;

	// Living Arsenal's Shield reflection (server). Reflected damage is applied on the next tick, never inside the
	// attacker's own TakeDamage call.
	double ReflectUntil = 0.0;
	float ReflectFraction = 0.f;
	TMap<TWeakObjectPtr<AActor>, double> LastReflected;
	struct FPendingReflect
	{
		TWeakObjectPtr<APawn> Attacker;
		float Blocked = 0.f;
	};
	TArray<FPendingReflect> PendingReflect;
	void EndReflect(const TCHAR* Why);
	/** The owner's HUD: the Living Arsenal form preview last logged (tests). */
	uint8 LastShownArsenal = 255;

	// Server bookkeeping
	double LastSpentAt = -100.0;
	double NextRegenAt = 0.0;
	float RegenScale = 1.f;
	bool bWasLive = false;
	bool bWasDefeated = false;
	TMap<TWeakObjectPtr<AActor>, double> LastRewardFrom;
	TMap<TWeakObjectPtr<AActor>, double> LastExposed;
	TArray<double> BlockGains;

	// Presentation (every peer): fragments orbiting her, drawn from the replicated count. The mesh and material come
	// from her ability set (IronFragmentMesh / IronFragmentMaterial), which every peer loads from the replicated HeroId.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Orbit;
	/** The perimeter's locked fragments (same mesh), drawn from PerimeterCharges. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Ring;
	bool bOrbitTried = false;
	float OrbitAngle = 0.f;
	FDelegateHandle HUDHandle;
	int32 LastLoggedCount = -1;
	int32 LastMarkCount = -1;
};
