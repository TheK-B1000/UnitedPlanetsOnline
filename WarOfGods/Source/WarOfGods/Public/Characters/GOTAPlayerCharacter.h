// White Tiger Studios 2024

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GOTAPlayerCharacter.generated.h"

/**
 * Native parent of BP_Player (previously ACharacter directly). It adds no gameplay of its own; it is the
 * server-side trust boundary for the Blueprint's client-to-server combat RPCs, which Blueprint cannot validate:
 *
 *  - SR_ParryAttack(AttackTarget): the client names the target of the parry riposte. Accepted only for a living
 *    combatant other than itself, within ParryRiposteRange, while this pawn is (or was within ParryGraceSeconds)
 *    blocking / inside its parry window on the SERVER, at most once per ParryRiposteCooldown.
 *  - SR_OnBlocked(CanbeParried, DamageCauser): accepted only for a living causer within BlockedCauserRange while
 *    the server sees this pawn blocking (or did within ParryGraceSeconds).
 *  - Attack / spell / block / parry requests are ignored while the pawn is dead.
 *
 * Rejected calls are dropped before the Blueprint runs and counted (gota.Net.Players shows the count).
 * The checks read only server state, so they hold whether the call came from a client or from the server itself.
 */
UCLASS()
class WAROFGODS_API AGOTAPlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AGOTAPlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ProcessEvent(UFunction* Function, void* Parms) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PawnClientRestart() override;

	int32 GetRejectedRPCs() const { return RejectedRPCs; }

	/** Redirects BP SetGlobalTimeDilation in multiplayer onto a local camera pulse. Safe to call once at startup. */
	static void InstallGlobalDilationGuard();
	/** Local camera pulse only. Does not change CustomTimeDilation, movement, or attack timing. */
	void ApplyLocalParrySlow(float Dilation);

	UPROPERTY(EditDefaultsOnly, Category = "GOTA|Net Validation")
	float ParryRiposteRange = 450.f;
	UPROPERTY(EditDefaultsOnly, Category = "GOTA|Net Validation")
	float BlockedCauserRange = 900.f;
	/** Covers the client->server delay between the block on the server and the riposte request. */
	UPROPERTY(EditDefaultsOnly, Category = "GOTA|Net Validation")
	float ParryGraceSeconds = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category = "GOTA|Net Validation")
	float ParryRiposteCooldown = 0.35f;
	/** How long the local parry camera pulse lasts. The pawn keeps simulating at full speed. */
	UPROPERTY(EditDefaultsOnly, Category = "GOTA|Presentation")
	float LocalParrySlowMoSeconds = 0.25f;

	/**
	 * Presentation only. BP_Player's DodgeToLocation calls this right after its DoOnce gate, so it runs exactly when a
	 * dodge happens, on the machine that performs it (the owning player, or the server for its own and AI pawns), and
	 * never for other invulnerability (Divine Counter, Veiled, a boss roar). A hero whose body maps the dodge cue
	 * montage (Ayla: her shortened Stand Dodge) plays it at once on this machine; a remote owner also tells the server,
	 * which validates the dodge independently and plays it there, so UGOTAMontageReplicator shows it to every other
	 * player. The dodge itself (teleport, invulnerability, perfect dodge, collision) is untouched.
	 */
	UFUNCTION(BlueprintCallable, Category = "GOTA|Presentation")
	void NotifyDodgePerformed();

	/** The dodge cue montage (/Game/Animations/Cosmetic/AM_GOTA_DodgeCue): its own slot group, so it never stops a combat montage. */
	static const TCHAR* DodgeCuePath;

	/** What W_PlayerHUD's health bar answers right now, 0 to 1. Negative when unreadable: -2 no HUD, -3 not on screen, -4 another player's HUD is on this screen. For the test log. */
	float ReadHudHealthBar() const;

protected:
	/** A remote owner's dodge, for its presentation on the server (and from there, everyone else). */
	UFUNCTION(Server, Unreliable)
	void Server_DodgePerformed();
	/** Plays the dodge cue if this hero's body maps it. Why: "local", "server" (for the log). */
	bool PlayDodgeCue(const TCHAR* Why);
	/** Server: the last accepted dodge cue, in FPlatformTime::Seconds (monotonic real time; rate limit: BP_Player re-arms
	 *  its dodge 1 s after the last one). 0 = none yet. */
	double LastDodgeCueAt = 0.0;
	/** The same moment in game time, for the log only. */
	double LastDodgeCueWorldAt = 0.0;
	/** Server, diagnostic: when this pawn's last SR_StartBlock arrived (real time). */
	double LastBlockRpcAt = 0.0;
	UPROPERTY(Transient)
	TObjectPtr<class UAnimMontage> DodgeCue;

	/** False = drop the call. Only consulted on the server for SR_* functions. */
	bool ValidateServerRPC(const UFunction* Function, void* Parms);
	bool IsDefendingNow() const;
	/** Server, diagnostic log of a remote owner's SR_StartBlock / SR_EndBlock as it arrives. */
	void LogBlockRpc(bool bStart);
	static AActor* ReadActorParam(const UFunction* Function, void* Parms);
	/** Backup if a global dilation slips through between ticks. */
	void NeutralizeUnsafeGlobalSlowMo();
	void RestoreParryCamera();
	void BindLocalHud();
	void UnbindLocalHud();
	/** Remote client outside Duel: BP_Player's BeginPlay gives this player no W_PlayerHUD, so add it here. Local only. */
	void EnsureRemoteHud();
	/**
	 * BP_Player's BeginPlay can put a W_PlayerHUD on the wrong screen (every remote pawn adds one on a listen host).
	 * Each screen keeps only its own player's HUD; Duel keeps none, because its HUD has its own health bars. Local only.
	 */
	void ReconcileScreenHuds();
	int32 HudSweepsLeft = 0;
	FTimerHandle HudSweepTimer;

	UFUNCTION()
	void HandleHudHealth(float NewValue, float MaxValue);

	double LastDefendingTime = -100.0;
	double LastRiposteTime = -100.0;
	int32 RejectedRPCs = 0;
	FTimerHandle LocalSlowMoHandle;
	bool bLoggedGlobalSlowMoClamp = false;
	bool bParryCameraActive = false;
	float SavedFOV = 90.f;

	TWeakObjectPtr<class UStatsComponent> HudStats;
	TWeakObjectPtr<class UProgressBar> HudBar;
	UPROPERTY(Transient)
	TObjectPtr<class UUserWidget> RemoteHud;
	FTimerHandle RemoteHudRetry;
};
