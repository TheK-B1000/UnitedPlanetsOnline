// White Tiger Studios 2024

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "GOTAAbilityTypes.generated.h"

class UAnimSequenceBase;
class UParticleSystem;
class USoundBase;

/** What an ability does when it resolves on the server. Each kind is one well-tested code path. */
UENUM(BlueprintType)
enum class EGOTAAbilityKind : uint8
{
	/** Damage everything valid inside Range and an arc of ArcDegrees in front of the caster. */
	MeleeArc,
	/** Dash forward up to Range; first enemy in the path takes Damage and is knocked back. */
	Charge,
	/** Self status for StatusDuration (e.g. damage reduction, evasion). No damage. */
	SelfGuard,
	/** Damage in Radius around the caster after the cast time (shockwave / eruption). */
	AreaBurst,
	/** Teleport behind the target (or forward) with a validated, collision-safe destination. */
	Teleport,
	/** HitCount strikes HitInterval apart on the target in front (Range/ArcDegrees each strike). */
	MultiHit,
	/** Pull the target toward the caster (range + line-of-sight validated). */
	Pull,
	/** Apply a debuff to enemies in Radius for StatusDuration. */
	Aura,
	/**
	 * Ayla's Thousand Blades: spends her iron fragments. Attack form (not guarding): one projectile per fragment,
	 * HitInterval apart, at the target in the ArcDegrees cone within Range (an exposed target first; none: straight
	 * ahead). Defense form (guarding): a perimeter that intercepts one hostile projectile per fragment, plus Shielded.
	 */
	IronBlades,
	/**
	 * Ayla's Living Arsenal: the form follows the situation, decided on the server. Guarding: Shield (GuardStatus on
	 * herself for GuardDuration, and her plain blocks of melee reflect GuardReflectFraction of their real damage). Otherwise by the target's
	 * distance: NearForm (Striker, an arc combo) up to FormSwitchDistance, FarForm (Spear, a line thrust that pierces an
	 * exposed target's block) up to FarForm.Range, with FormHysteresis at the boundary. No valid target: refused.
	 */
	IronArsenal,
	/**
	 * Ayla's Cybernetic Overdrive: a self power-up cast while moving (nothing rooted, no body clip). It costs
	 * HealthCostFraction of her current health (never below 1), taken through her own damage system as a final cost. For
	 * StatusDuration: Status and BonusStatus on herself and fragment regeneration x FragmentRegenScale. Then Burnout for
	 * BurnoutDuration: BurnoutStatus and BurnoutBonusStatus, no fragment regeneration. Cooldown counts from Burnout's end.
	 */
	Overdrive,
	/**
	 * Ayla's Iron Dominion (ultimate): a stationary dome of Radius where she casts it (AGOTAIronDominionZone, an effect
	 * zone). Harmless for ZoneArmDelay (the telegraph), then for ZoneDuration: enemies inside are Status (slowed, x
	 * Magnitude) and exposed (BonusStatus x BonusMagnitude) while they stay, and take Damage every ZoneInterval (blockable,
	 * no stagger); bosses get the slow and the damage x BossEffectScale. Hostile delivery projectiles entering it are
	 * destroyed (bCapturesProjectiles). Inside it, she is refilled every interval, Thousand Blades and Living Arsenal cost
	 * nothing and Living Arsenal's cooldown is x ArsenalCooldownScale.
	 */
	IronDominion
};

/** Living Arsenal's form (what the server would make now, and what a cast made). */
UENUM(BlueprintType)
enum class EGOTAArsenalForm : uint8
{
	None,
	Striker,
	Spear,
	Shield
};

/** One attack form of a multi-form ability (Living Arsenal's Striker and Spear). */
USTRUCT(BlueprintType)
struct WAROFGODS_API FGOTAAbilityForm
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float Damage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float CastTime = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float RecoveryTime = 0.4f;
	/** Reach (cm). The Spear's line length; the Striker's arc radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float Range = 300.f;
	/** Line width (cm), for a line form. 0 = an arc of ArcDegrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float Width = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float ArcDegrees = 110.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") int32 HitCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float HitInterval = 0.2f;
	/** Knockback speed on a landed hit (0 = none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float Magnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") int32 FragmentCost = 0;
	/** Response of every hit but the last; the last uses the ability's HitResponse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") FString EarlyHitResponse = TEXT("None");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") TSoftObjectPtr<UAnimSequenceBase> Animation;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form") float AnimPlayRate = 1.f;
};

/** Status effects the ability layer owns. Health is never written here — see the authority contract. */
UENUM(BlueprintType)
enum class EGOTAStatus : uint8
{
	None,
	/** Incoming ability damage scaled by (1 - Magnitude); Blueprint melee is guarded (see component). */
	Unbreakable,
	/** Untargetable by abilities and immune to Blueprint hits (the damage system's IsInvincible). */
	Veiled,
	/** Movement speed scaled by (1 - Magnitude) and outgoing ability damage scaled by (1 - Magnitude * 0.5). */
	Dread,
	/** Movement speed only, scaled by (1 - Magnitude). No effect on attacks, cooldowns or abilities. */
	Slowed,
	/** Fire damage over time: Magnitude damage per second, dealt in ticks through the victim's Blueprint damage system. */
	Burning,
	/**
	 * Hard crowd control: cannot move, attack, block, dodge, parry or use abilities; the current action is cut short.
	 * Not extended while active; a short recovery immunity follows. Blocked by GOTA.Immunity.Stun (bosses by default).
	 */
	Stunned,
	/** Hard crowd control like Stunned, frozen in place (animation held), ending early on the first real hit. Frost. */
	Frozen,
	/** Absorbs Magnitude damage from every source before health (over-health); breaks when used up, the rest expires. */
	Shielded,
	/** Outgoing ability and boss damage x(1 + Magnitude). */
	Empowered,
	/** Incoming damage from every source x(1 - Magnitude); the strongest reduction counts. */
	Fortified,
	/** Incoming damage from every source x(1 + Magnitude). Blocked by GOTA.Immunity.Vulnerable. */
	Vulnerable,
	/** Walk speed x(1 + Magnitude). A slow and a haste partly cancel. */
	Hasted,
	/** Outgoing ability and boss damage x(1 - Magnitude). Blocked by GOTA.Immunity.Weaken. */
	Weakened,
	/** Frost: walk speed x(1 - Magnitude). Another Frost hit while chilled deep-freezes (Frozen). Blocked by GOTA.Immunity.Slow. */
	Chilled,
	/** Lightning: incoming damage x(1 + Magnitude). Blocked by GOTA.Immunity.Vulnerable. */
	Shocked
};

/** Cosmetic family used to pick placeholder VFX/SFX until hero-specific effects exist. */
UENUM(BlueprintType)
enum class EGOTAAbilityLook : uint8
{
	Titan,   // Drakon: heavy sparks, deep impact
	Shadow,  // Nyx: quick dark bursts
	Void     // Varoth: dark energy (Kairos/Lysara reuse it until their own looks exist)
};

/** One divine ability: every balancing value lives here (authored by Tools/GOTA_BuildHeroAbilities.py). */
USTRUCT(BlueprintType)
struct WAROFGODS_API FGOTAAbilityDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability") FName AbilityId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability", meta = (MultiLine = true)) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability") EGOTAAbilityKind Kind = EGOTAAbilityKind::MeleeArc;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability") bool bUltimate = false;

	// --- balance (Docs/GOTA_HERO_ABILITIES.md) ---
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float Damage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float Cooldown = 8.f;
	/** Divine Momentum spent on activation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float MomentumCost = 0.f;
	/** Wind-up before the effect resolves (the readable tell). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float CastTime = 0.4f;
	/** Vulnerable recovery after the effect, before the caster can act again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float RecoveryTime = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float Range = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float Radius = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float ArcDegrees = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") int32 HitCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float HitInterval = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") EGOTAStatus Status = EGOTAStatus::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float StatusDuration = 0.f;
	/** Status strength (damage reduction / slow fraction) or knockback/pull speed for Charge/Pull. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float Magnitude = 0.f;
	/** Blockable by the Blueprint guard (counterplay). Ultimates are dodgeable instead. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") bool bCanBeBlocked = true;
	/** Taking a hit during the cast cancels the ability (cooldown is still spent). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") bool bInterruptible = true;
	/** "Stagger", "Knockback" ... — the Blueprint E_DamageResponse entry used for hits. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") FString HitResponse = TEXT("Stagger");
	/** Damage type (GOTA.Element.*). Empty = untyped. Tuning for the element lives in UGOTAElementSettings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance", meta = (Categories = "GOTA.Element")) FGameplayTag Element;
	/** Every enemy this ability's damage lands on also receives its element's status (Fire: Burning). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") bool bInflictsElementStatus = false;

	// --- GAS milestone D: hero ability extensions (all optional; defaults change nothing) ---
	/** A second status for the same targets as Status (Void Shield: Veiled and Shielded; Colossus Form: Unbreakable and Empowered). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") EGOTAStatus BonusStatus = EGOTAStatus::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float BonusStatusDuration = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float BonusMagnitude = 0.f;
	/** Self abilities: ends the caster's crowd control and slows when it resolves (Stunned, Frozen, Chilled, Slowed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") bool bCleansesControl = false;
	/** May be used while Stunned or Frozen: the hero's break-free ability (everything else stays locked). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") bool bUsableWhileIncapacitated = false;
	/** Divine Momentum taken from each enemy the damage lands on and given to the caster (as much as the enemy has). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float MomentumSteal = 0.f;

	// --- GAS milestone E: persistent zone left where the ability resolves (0 seconds = none) ---
	/** Seconds the area keeps applying the ability's element to whoever stands in it (radius = Radius). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float ZoneDuration = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance") float ZoneInterval = 1.f;

	// --- Ayla, Checkpoint 3: iron fragments and guard forms (IronBlades; 0 = unused) ---
	/** Spends all of the caster's iron fragments, at least this many; fewer refuses the cast (nothing spent, no cooldown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") int32 FragmentCostMin = 0;
	/** Attack form: projectile speed (cm/s) and collision radius; Range is its reach, ArcDegrees its targeting cone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float ProjectileSpeed = 2400.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float ProjectileRadius = 20.f;
	/** Defense form (chosen when the server sees the caster guarding at activation): wind-up, cooldown, duration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardCastTime = 0.1f;
	/** 0 = same as Cooldown. Both forms share the slot's cooldown. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardCooldown = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardDuration = 5.f;
	/** Perimeter ring radius (cm): each spent fragment intercepts one hostile delivery projectile reaching it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardRadius = 120.f;
	/** Shielded strength per spent fragment, for GuardDuration (the existing Shielded status). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardShieldPerFragment = 0.f;
	/** Attack form projectile drawing (any screen). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") TSoftObjectPtr<UParticleSystem> ProjectileFX;
	/** Defense form cast effect on the caster (the attack form uses CastFX and Animation). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") TSoftObjectPtr<UParticleSystem> GuardFX;
	/** Defense form recovery (0 = none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardRecoveryTime = 0.f;
	/** Living Arsenal's Shield: fixed fragment cost, its status on herself, and the fraction of each blocked melee hit's real damage it returns. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") int32 GuardFragmentCost = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") EGOTAStatus GuardStatus = EGOTAStatus::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardStatusMagnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float GuardReflectFraction = 0.f;
	/** Living Arsenal: Striker (near) and Spear (far), the distance between them, and the hysteresis around it (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") FGOTAAbilityForm NearForm;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") FGOTAAbilityForm FarForm;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float FormSwitchDistance = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Iron") float FormHysteresis = 30.f;

	// --- Ayla, Checkpoint 3: Cybernetic Overdrive (Overdrive; 0 = unused) ---
	/** Fraction of her current health (shield excluded) paid when it resolves; never takes her below 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") float HealthCostFraction = 0.f;
	/** Fragment regeneration speed while it lasts (2 = twice as fast). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") float FragmentRegenScale = 1.f;
	/** After it ends: these statuses for BurnoutDuration, and no fragment regeneration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") float BurnoutDuration = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") EGOTAStatus BurnoutStatus = EGOTAStatus::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") float BurnoutMagnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") EGOTAStatus BurnoutBonusStatus = EGOTAStatus::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Overdrive") float BurnoutBonusMagnitude = 0.f;

	// --- Ayla, Checkpoint 3: Iron Dominion (IronDominion; defaults change nothing) ---
	/** Seconds the zone is marked but harmless after it is placed (the arming telegraph). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") float ZoneArmDelay = 0.f;
	/** Bosses inside: the slow and the strike damage x this (0.5 = half). Their status immunities still decide. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") float BossEffectScale = 1.f;
	/** Hostile delivery projectiles entering the active zone are destroyed by the server. Nothing else is touched. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") bool bCapturesProjectiles = false;
	/** Living Arsenal's cooldown when cast inside the caster's own active dome (0.5 = halved). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") float ArsenalCooldownScale = 1.f;
	/** The dome's shell, drawn on every screen once it is active (temporary stand-in until final art). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") TSoftObjectPtr<class UStaticMesh> ZoneShellMesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dominion") TSoftObjectPtr<class UMaterialInterface> ZoneShellMaterial;

	// --- presentation ---
	/** Hero-specific animation played on the visible body (Paragon sequence). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") TSoftObjectPtr<UAnimSequenceBase> Animation;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") float AnimPlayRate = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") float AnimStartTime = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") EGOTAAbilityLook Look = EGOTAAbilityLook::Titan;
	/** Hero VFX (Paragon pack particle systems). Cast plays on the caster at activation; impact where it lands. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") TSoftObjectPtr<UParticleSystem> CastFX;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") TSoftObjectPtr<UParticleSystem> ImpactFX;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") float FXScale = 1.f;
	/** Seconds before spawned FX are removed (keeps effects from lingering over the fight). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") float FXLifetime = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") TSoftObjectPtr<USoundBase> CastSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") TSoftObjectPtr<USoundBase> ImpactSound;
	/** Camera shake strength on impact for the players involved. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") float ImpactKick = 1.f;
	/** Short placeholder text for the HUD slot until icon art exists. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation") FText ShortLabel;

	// --- AI ---
	/** Higher = preferred when several abilities are usable. 0 = AI never uses it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI") float AIPriority = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI") float AIMinDistance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI") float AIMaxDistance = 400.f;
	/** Self abilities: only when own health fraction is at or below this (1 = any time). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI") float AIMaxOwnHealthFraction = 1.f;
};

/** A hero's four divine abilities (slots 1-3 + ultimate). Primary asset type "GOTAAbilitySet". */
UCLASS(BlueprintType)
class WAROFGODS_API UGOTAAbilitySet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(TEXT("GOTAAbilitySet"), GetFName()); }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Abilities")
	TArray<FGOTAAbilityDef> Abilities;

	/** Spawn-time MaxHealth multiplier for this hero (durability identity; applied once before the round). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	float MaxHealthScale = 1.f;

	/** Minimum time between any two AI ability uses (anti-spam). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI")
	float AIGlobalGap = 3.5f;

	/** Ayla's iron fragments (UGOTAIronFragmentComponent): the cap, or 0 for a hero without them. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	int32 MaxIronFragments = 0;

	/** Presentation of one orbiting fragment (temporary stand-in until final art). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TSoftObjectPtr<class UStaticMesh> IronFragmentMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TSoftObjectPtr<class UMaterialInterface> IronFragmentMaterial;
};
