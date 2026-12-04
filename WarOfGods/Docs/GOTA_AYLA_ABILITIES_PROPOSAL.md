# Ayla, Checkpoint 3: ability design proposal

**Status: approved for implementation by the author on 2026-11-28, with the adjustments in [Final decisions](#final-decisions-author-2026-11-28). Numbers are provisional engineering defaults, not final balance.** Where the body below differs from Final decisions, Final decisions win.

The playable kit is her character card's five abilities (`Tools/GOTA_HeroContent.py`), decided by the author on 2026-11-28. The Story Bible (Part XI) is supporting lore. Its Thousand Blades and Living Arsenal concepts are used below. Its other abilities are listed under [Canon differences](#canon-differences), unresolved.

| Card ability | Card text |
|---|---|
| Iron Sense | "Detect metal, reveal enemies and weak points." |
| Thousand Blades | "Control metal fragments." |
| Cybernetic Overdrive | "Increase speed, strength and reflexes." |
| Living Arsenal | "Shape metal weapons and defenses." |
| Iron Dominion | "Control all metal in the arena." |

## One system, not five buttons

Her power grows in the order of her arc: **sense metal → control fragments → shape weapons → command the battlefield.** Three rules tie the abilities together.

1. **Iron fragments are her resource.** They are a visible count from 0 to 6, shown orbiting her and as pips on her HUD. Thousand Blades and Living Arsenal spend them. Iron Sense and good defense earn them. Cybernetic Overdrive speeds their return. Iron Dominion fills them and makes them free. They are separate from Divine Momentum, which stays the shared ultimate resource.
2. **Guard held means the defensive form.** Thousand Blades and Living Arsenal each have an attack form and a defense form. Pressing the ability while blocking picks the defense form; otherwise it is the attack form. The server reads the block state it already has, so input still sends only a slot number.
3. **Her defense creates her offense.** Blocking, parrying and perfect dodges earn fragments and reveal weak points. That fits the Story Bible's "aggression → opportunity" and its Control / Counterattack role.

How fragments are earned (proposed):

| Source | Fragments |
|---|---|
| Passive regeneration, after 3 s with none spent | +1 every 2 s |
| Blocking a hit | +1 |
| Parry | +2 |
| Perfect dodge | +2 |
| Cybernetic Overdrive active | Regeneration twice as fast |
| Inside Iron Dominion | Refilled to 6 every second |

**The four-slot limit.** An ability set holds four slots (E, R, C, V; slot 3 is the ultimate by convention), and her card has five abilities. Recommendation: **Iron Sense is a passive** with no slot, and the other four take E, R, C and V, with Iron Dominion as the ultimate on V. The alternative is a fifth input for an active Iron Sense pulse, which would be new input and HUD work for every hero layout.

## Iron Sense (passive, recommended)

**Fantasy.** She feels every piece of metal near her: armour, weapons, augmentation and the seams where they join.

| Field | Proposal |
|---|---|
| Activation | Passive, always on. Recommended over an active pulse because of the slot limit |
| Detection | Enemies within 12 m get a faint metal outline, **on her screen only**. In PvP, only within 8 m and never through more than one wall |
| Weak point | When she blocks, parries or perfect-dodges an attack, **the attacker is Exposed** for 3 s: the existing `Vulnerable` status at 0.15 (+15% damage taken from every source). Everyone sees a mark on the exposed fighter, so allies can capitalize |
| Exposure rule | One exposure per target, refreshed but not stacked. The existing `GOTA.Immunity.Vulnerable` blocks it. Bosses: 0.08 |
| Also | The same block, parry or dodge earns fragments (table above) |
| Cost and cooldown | None. An internal 1 s limit per target stops multi-hit attacks from re-applying it |
| Animation | None for the passive. A short head turn on exposure, if a clip is found |
| Networking | Server: exposure status and mark (existing status replication and HUD). Client: the outline is local presentation from replicated positions, so no information is sent that the client doesn't already have |
| Counterplay | Don't attack into her guard; feint, or attack from outside her detection. An exposed fighter can back off for 3 s or cleanse |
| Interactions | Thousand Blades volleys seek an exposed target first. Living Arsenal's Spear pierces an exposed target's block. Iron Dominion exposes everyone inside it |

The detection outline is the part to weigh most carefully in PvP: even limited to 8 m with one wall, it is information. Option: detection only in PvE, exposure everywhere.

## Thousand Blades (E)

**Fantasy.** The Story Bible's orbiting fragments, either **directed projectiles or a defensive perimeter**. The two forms are meant to feel different: the attack is spent at once and aimed, the defense lasts and reacts.

| Field | Volley (attack, not blocking) | Perimeter (defense, while blocking) |
|---|---|---|
| Activation | Press | Press while guard is held |
| Targeting | The target in front, within a 40° cone; an exposed target first. No target: fires straight ahead | Self |
| Cost | All orbiting fragments, at least 2 | All orbiting fragments, at least 2 |
| Effect | Fires one fragment per 0.08 s at the target, each a projectile through the existing delivery path (`AGOTAProjectile`) | Fragments lock into a ring for 5 s. Each one **intercepts one incoming projectile** (boulder, volley, any delivery projectile) and is spent |
| Range / size | 1200 cm | Ring of 120 cm |
| Damage / protection | 5 per fragment, so 10 to 30. Blockable, dodgeable (projectile rule), no stagger | Also `Shielded` 6 per fragment against melee, for the same 5 s |
| Cast | 0.2 s, recovery 0.3 s, interruptible | 0.1 s, not interruptible (it is a guard) |
| Cooldown | 6 s | 10 s; the two forms share a cooldown |
| Animation | `mage_soell_cast_4` (one-arm cast). Needs a hand-forward pose; a new clip is preferable | `Block5` upper body, already her guard |
| Networking | Server-only projectiles (existing); clients draw from initial state. The fragment count is a replicated integer; the orbit is drawn locally from it | Ring and intercepts decided on the server; each intercept is multicast as an impact |
| Counterplay | Block or sidestep the stream; Veiled ignores it. Since it spends everything, baiting a volley leaves her empty | Melee goes through the shield after it breaks. Wait 5 s, or use area damage, which the ring does not intercept |
| Interactions | Fragments come from Iron Sense, block and parry. Overdrive refills them faster. Inside Iron Dominion, the volley costs 0 and fires 6 | Perimeter plus Living Arsenal's Shield is her strongest defense, and it uses every fragment she has |

New code: projectile interception by the perimeter (the delivery sweep must check a perimeter owner), the fragment counter, and the orbit visual.

## Cybernetic Overdrive (C)

**Fantasy.** She pushes her augmented body past its limit, then pays for it.

| Field | Proposal |
|---|---|
| Activation | Press. Self. Usable while moving |
| Duration | 6 s |
| Effect | `Hasted` 0.25 (25% faster). `Empowered` 0.20 (+20% ability damage). Fragment regeneration twice as fast. **Reflexes:** the projectile perfect-dodge window grows from 0.35 s to 0.45 s |
| Cost | 15% of current health (never fatal: cannot drop below 1). No momentum |
| Trade-off: Burnout | When it ends: 3 s of `Slowed` 0.30 and `Vulnerable` 0.10, and no fragment regeneration. Cancelling early doesn't avoid Burnout |
| Cooldown | 20 s, starting when Burnout ends |
| Cast | 0.15 s, not interruptible |
| Animation | `Motivational_Cheer` (fist pump) or a new short power-up clip. Visual: a pulse along her cybernetic arms |
| Networking | Statuses through the existing system. The dodge-window change is server-side in the delivery's dodge check, read from a status tag. The health cost goes through her own damage system, so it is attributed and shown |
| Counterplay | Survive 6 s: kite, block, Veiled. Then punish Burnout, a 3 s window where she is slow and takes more damage |
| Interactions | Feeds Thousand Blades faster. Doesn't stack with Iron Dominion's free fragments (no extra effect). Overdrive then Dominion is her all-in; Burnout then lands inside her own ultimate's tail |

The wider dodge window is the only proposed change to a protection rule. It applies only to projectiles (the delivery path), not to the Blueprint's 0.2 s dodge invulnerability. Approve it separately, or drop it and keep Overdrive to speed and power.

## Living Arsenal (R)

**Fantasy.** The Story Bible's "reshape available metal into swords, spears, shields and strikers mid-fight." The weapon she forms depends on the situation, under one readable rule.

| Form | When | Effect (proposed) | Cost |
|---|---|---|---|
| **Spear** | Pressed with the target 3 to 6 m away | A thrust line 600 cm long and 60 cm wide; 18 damage, knockback 400. **Pierces an exposed target's block** | 3 fragments |
| **Striker** | Pressed with the target within 3 m | Three gauntlet strikes 0.2 s apart, 7 each, in a 110° arc; the last staggers | 3 fragments |
| **Shield** | Pressed while blocking | Forged plate: `Fortified` 0.25 for 4 s; her block also reflects 50% of blocked melee damage to the attacker | 2 fragments |

| Field | Proposal |
|---|---|
| Switching rule | Guard decides Shield; otherwise distance decides Spear or Striker. The HUD shows the form the next press would make |
| No fragments | Refused (`Denied: Fragments`), like any other refusal |
| Cooldown | 5 s shared between forms, so she can't chain Striker into Spear |
| Cast / recovery | Spear 0.35 / 0.45. Striker 0.15 / 0.4. Shield 0.1 / 0.1 |
| Animation | Striker: `Triple_Combo_Attack_InPlace` (already hers; timing to pin). Spear: `Grip_and_Throw_Down` is the closest; a thrust clip is needed. Shield: `Block5`. The forged weapons themselves need meshes: none exist |
| Networking | Existing ability kinds on the server: Spear is a narrow `MeleeArc` or new line shape; Striker is `MultiHit`; Shield is `SelfGuard`. The form is chosen on the server, from the server's distance and block state |
| Counterplay | Spear: sidestep the line or close the distance (then it's Striker). Striker: block it (blockable) or keep 3 m away. Shield: stop hitting her guard, or use abilities, which the reflection doesn't cover |
| Interactions | Spends the same fragments as Thousand Blades, so it's one or the other. Iron Sense's exposure lets the Spear break a guard. Inside Iron Dominion, forms cost nothing and the cooldown halves |

New code: the context selection, the Spear's line shape (if `MeleeArc` can't express a narrow line), and the reflection on block. Forged weapon meshes are an art need.

## Iron Dominion (V, ultimate candidate)

**Fantasy.** "Control all metal in the arena," within a bounded area and duration, with counterplay. Per the Story Bible's rule for her power, it commands metal, never minds: no enemy is controlled.

| Field | Proposal (as the ultimate) |
|---|---|
| Activation | Press. Costs 100 Divine Momentum, like the other ultimates |
| Area | A dome of radius 700 cm centred where she casts it; it stays in place and doesn't follow her |
| Arming | 0.8 s ring on the ground before it takes effect: a visible telegraph |
| Duration | 6 s |
| Effect on enemies inside | `Slowed` 0.30. **Exposed** (Iron Sense) for as long as they are inside. Every second, a fragment strike on each: 6 damage, blockable, no stagger. Their projectiles entering the dome are torn apart (destroyed) |
| Effect on Ayla inside | Fragments refill to 6 every second. Thousand Blades and Living Arsenal cost nothing, and Living Arsenal's cooldown halves |
| Bosses | Slow 0.15, no projectile capture of boss attacks that are not delivery projectiles; strikes at half damage |
| Cooldown | 45 s |
| Cast | 0.6 s, not interruptible |
| Animation | Nothing suitable: a two-arm raising clip is needed. `mage_soell_cast_3` is a placeholder |
| Networking | An existing effect zone (`AGOTAEffectZone`, server timer) for the pulses and slow; projectile capture is a server check in the delivery sweep; the dome visual is drawn from the zone's replicated start |
| Counterplay | Leave the dome during its 0.8 s arming or after: it doesn't follow her. Block the strikes. Veiled ignores it. Pull her out of it, since her bonuses only apply inside |
| Interactions | The payoff of the whole kit: exposure, free fragments and free weapons for 6 s. Overdrive before it stacks speed with free resources, with Burnout as the price |

**Not an ultimate (alternative).** 40 s cooldown, no momentum, radius 500, 4 s, no projectile capture, fragments not refilled. It is then a strong area-control skill, and her ultimate slot would be open for a later canon decision (see The Choosing below). Recommendation: make it the ultimate. It is the end point of her arc on the card, and the kit is built to pay off inside it.

## Numbers in context (all proposed)

| | Ayla proposal | Comparable existing |
|---|---|---|
| Strongest single hit | Spear 18 | Inferno Slam 22, Molten Strike 22 |
| Burst | Volley 30 (6 fragments, all spent) | Mind Spike 27 (3 × 9) |
| Self-defense | Perimeter up to 36 shield + intercepts; Arsenal Shield 25% for 4 s | Void Shield 1.3 s Veiled + 25 shield |
| Ultimate | 6 s area, 6 dmg/s per enemy, slow, exposure | Soul Drain 18 + Dread 4 s |
| Health | Proposed `MaxHealthScale` 0.95 | Nyx 0.85, Varoth 1.05 |

## Progression

- **Story (Ch.9 first unlock, then replay).** Her arc order on unlock: Iron Sense and Thousand Blades from the first scripted control; Living Arsenal and Cybernetic Overdrive after the construct falls; Iron Dominion for the Sovereign Crown fight. That matches "sense → control → shape → command".
- **PvE Horde and Boss Rush.** The full kit.
- **PvP.** The Story Bible asks for a normalized profile. Proposed: detection off or 8 m, fragments max 4, Dominion radius 550, Overdrive health cost 20%. Ranked stays restricted until balance is verified, as the Bible says.

## Multiplayer summary

Unchanged contract: a client sends only a slot number. The server checks round, alive, busy, cooldown, momentum, **fragments**, target, range and sight; it decides every hit, status and fragment change. New replicated state is one fragment count per fighter, plus the form preview (derivable on the client). Presentation uses the existing multicasts and delivery replication. Nothing Ayla does needs a second damage, status or health path.

## New work this would need

| Area | Work |
|---|---|
| Code | Fragment resource on the ability component (replicated, HUD pips, `Denied: Fragments`). Guard-held form selection. Distance-based Arsenal form. Perimeter projectile interception. Block reflection. Exposure on block/parry/perfect dodge. Overdrive's projectile dodge window. Dominion projectile capture |
| Art and animation | Orbiting fragment visual. Forged spear, striker and shield meshes. Dome and arming ring. Clips: hand-forward cast, spear thrust, two-arm Dominion raise, optional power-up |
| Audio | Metal sounds for fragments, forging, intercepts, the dome |
| Tests | One regression group per ability (hit/miss, refusal including fragments, form choice, interrupt, multiplayer presentation), plus Dominion counterplay (leaving during arming) and Overdrive's Burnout |

Suggested order, once approved: fragments and Iron Sense first (everything depends on them), then Thousand Blades, Living Arsenal, Cybernetic Overdrive, Iron Dominion.

## Canon differences

Recorded for a later canon decision. Nothing is deleted from the Story Bible, and nothing is added to the playable kit.

| Story Bible concept | Card equivalent | Note |
|---|---|---|
| **Iron Reversal**: perfect parry with formed metal; kinetic energy into a counterstrike | None by name | Close in spirit to Iron Sense's exposure on parry and to Living Arsenal's Shield reflection. Could become a parry upgrade later |
| **Savee's Intervention**: intercept, mark, precision metal bursts | None | Savee is her companion; not on the card. Overlaps Perimeter (intercept) and Iron Sense (mark) |
| **The Choosing** (ultimate): peak Resonance state; hostile restraint systems fracture; dismantles imposed control | Iron Dominion is the card's candidate | Different fantasies: The Choosing frees, Dominion commands metal. If The Choosing becomes her ultimate, Dominion falls back to its non-ultimate version above |
| Signature defense "Iron parry" | Her existing shared parry | Unchanged |

## Final decisions (author, 2026-11-28)

| # | Decision | Verdict |
|---|---|---|
| 1 | Iron Sense is a passive | Approved |
| 2 | Iron fragments are her resource | Approved: server-authoritative, cap 6 |
| 3 | Guard held picks the defensive form | Approved |
| 4 | Living Arsenal picks its form by distance | Approved with safeguards: Striker within 3 m, Spear at 3-6 m, Shield while guarding. Distance hysteresis at the 3 m boundary, a HUD preview of the next form, server-side targeting. With no valid target, an offensive cast is refused **without spending fragments or starting the cooldown** |
| 5 | Overdrive widens the projectile perfect-dodge window | **Declined.** Overdrive keeps speed, ability damage, faster fragments, the health cost and Burnout. The dodge timing contract is unchanged |
| 6 | Iron Dominion is the ultimate | Approved, 100 Divine Momentum |
| 7 | Iron Sense detection in PvP | **PvE only.** Horde and Story outline enemies within 12 m. Duel has no detection outline; exposure and fragments from real defensive counters stay |
| 8 | Proposed numbers | Approved as provisional defaults. Iron Dominion's worst-case damage and defensive coverage are measured by automated tests before any tuning. PvP normalization values are provisional too |

Corrections and requirements:

- **The per-attacker safeguard limits reward events, not fragments.** One eligible event per attacker per 1.5 s; a parry or perfect dodge event still gives 2.
- **A defensive cast never cancels the block or parry state.** Confirm the Blueprint's real input behavior before adding any exception.
- The threat threshold, plain-block cap and no-self-feeding rules stay.
- No new health, damage, status, projectile, dodge or cooldown ownership. Boss immunities and existing GAS rules apply.
- Iron Dominion captures only delivery projectiles. It never disables scripted boss attacks or other critical mechanics.
- Every temporary effect, fragment and forged visual is cleaned up through death, respawn and match transitions.
- Temporary stand-in assets are clearly named and documented, with no new paid tools.

Implementation order, each a focused checkpoint with its own verification (server authority, remote presentation, refusal, cost, cooldown, counterplay, interactions): (1) fragments and Iron Sense; (2) Thousand Blades; (3) Living Arsenal; (4) Cybernetic Overdrive and Burnout; (5) Iron Dominion; (6) full integration and packaged multiplayer verification.

## Approved so far (author, 2026-11-28)

| Decision | Verdict |
|---|---|
| Iron Sense as a passive | Approved |
| Iron fragments as her resource | Approved, server-authoritative, with a cap and anti-farming safeguards (below) |
| Guard held picks the defensive form | Approved, without changing the timing of block, parry or ability input |
| Iron Dominion as the ultimate | Approved |

Slots: passive Iron Sense; E Thousand Blades; R Living Arsenal; C Cybernetic Overdrive; V Iron Dominion (ultimate).

### Fragment safeguards (proposed, for approval)

- **Server only.** The server decides every gain and spend. The client receives a replicated count and draws it.
- **Cap.** 6.
- **Only real threats pay.** A block, parry or perfect dodge earns fragments only against a hostile combatant's attack that would have dealt at least 5 damage before blocking. Allies, harmless and zero-damage hits earn nothing.
  - **Blueprint attack exception (implemented in checkpoint 1, approved 2026-11-28).** A hit routed through C++ (`FGOTABlueprintCombat::ApplyDamage`) reports its amount, and anything below 5 is refused ("harmless"). A Blueprint melee attack reaches `OnBlocked` with no amount, so it is accepted as a real threat. That is only true because every Blueprint attack currently deals at least 5: slash 10, spin 10, combo 20, smash 25 and riposte 5 (`GOTA_COMBAT_TUNING.md`). **If a Blueprint attack is ever added or retuned below 5 damage, this exception becomes wrong and would pay fragments for a harmless hit.** In that case, report the amount to C++ (for example through `ApplyDamage`) or refuse that attack by name in `UGOTAIronFragmentComponent::NoteDefense`, and add a regression case for it. The code comment at that check repeats this warning.
- **Per attacker.** At most one fragment from the same attacker every 1.5 s, so a fast multi-hit or a stream of weak hits can't farm.
- **Blocking alone is capped.** Plain blocks earn at most 3 fragments in any 10 s. Parries and perfect dodges, which need timing, are limited only by the per-attacker rule.
- **No self-feeding.** Her own deliveries, zones and reflections never earn fragments.

### Guard and existing input

The form is read on the server from the block state it already has, when the ability is activated. Nothing about how block, parry or ability input is sent or timed changes. Before implementing, the activation check must be confirmed on blocking. If blocking currently counts as "busy" and refuses abilities, the exception applies only to the defensive forms of Thousand Blades and Living Arsenal. Those forms keep the block up, so the parry window is untouched. The parry and block regression cases are rerun with Ayla to prove it.

## Decisions needed from the author

1. Iron Sense as a passive (recommended), or a fifth active input.
2. The fragment resource (the system's spine): approve it, or change its sources.
3. "Guard held means the defensive form" as the rule for Thousand Blades and Living Arsenal.
4. Living Arsenal's distance-based form choice, or an explicit cycle.
5. Cybernetic Overdrive's wider projectile dodge window (a protection rule), or speed and power only.
6. Iron Dominion as the ultimate (recommended), or its non-ultimate version.
7. Iron Sense detection in PvP, or PvE only.
8. The proposed numbers, as starting points for playtesting.

## Implementation progress

### Checkpoint 1: iron fragments and Iron Sense (verified 2026-11-28)

Code: `UGOTAIronFragmentComponent` (`Source/WarOfGods/{Public,Private}/Abilities/GOTAIronFragmentComponent.*`), added by the server to a fighter whose ability set has `MaxIronFragments > 0` (Ayla: 6). Defensive successes are reported from `UGOTADuelFighterComponent` (`HandleBlocked` for block and parry, the perfect-dodge resolve). Exposure uses the existing `Vulnerable` status through `ApplyStatusTo`, so immunity, refresh and the overlay everyone sees all apply. The C++ hit amount comes from `FGOTABlueprintCombat::GetInFlightHitAmount`; the Blueprint attack exception is documented under the fragment safeguards above.

Temporary stand-ins (to replace with final art): the orbiting fragments are `/Engine/BasicShapes/Cone` with `BasicShapeMaterial`, and the HUD shows plain pips with `IRON n/6`. Both are drawn from the replicated count, on every peer. Ayla's ability set (`DA_AbilitySet_Ayla`) has no abilities yet.

Test commands (non-shipping): `gota.Iron.Dump`, `gota.Iron.Set`, `gota.Iron.Spend`, `gota.Iron.Note <block|parry|dodge> [self]`, `gota.Iron.Hit <amount>`, `gota.Iron.Regen on|off`.

Verification, editor, `--only AylaIron,AylaIronMP,Ayla,AylaDodgeMP`:

| Run | Result | Notes |
|---|---|---|
| 1 | 1 passed, 13 deferred (not run) | Ollama held the GPU at 95%; the gate stopped the suite |
| 2 (first full pass) | 13 passed, 1 failed | The rules case: `gota.Iron.Regen off` did not pause regeneration and `on` did not resume it. Cause: a stale editor binary (built before the final regeneration code). No source change; rebuilt |
| 3 (rebuilt, final code) | **14 passed**, 0 failed, 0 inconclusive, 0 deferred | GPU 0% throughout, no waiting. Logs `Saved/AbilityRegression/iron_ed3` |

Run 2's passes ran on the stale binary, so they are not counted as evidence; run 3 is the certification.

What run 3 shows:

- Exact rules (champion frozen, regeneration paused): block +1; the same attacker 0.5 s later refused; the plain-block cap at 3 in 10 s; parry +2 not capped; a perfect dodge clamped at 6/6; "full"; her own report refused as not hostile; spend 4, then 5 refused; regeneration off pauses it, on resumes it 3 s after the spend (2/6 at +2 s, 3/6 after); a blocked 3-damage C++ hit refused as harmless, an 8-damage one paid. Exactly 8 exposures at x0.15 for 3 s.
- Real blocks against the AI champion pay and expose it; Duel draws no marks.
- Another hero (UPA Warden) gets no component and no Iron Sense.
- Horde marks enemies within 12 m (0, 1, then 2 as they arrive); Story allows the sense.
- Multiplayer: the server pays a remote Ayla's block (+1) and parry (+2) against the host and exposes the host; her client shows 1/6 then 3/6 and draws no marks in Duel.
- The existing Ayla cases (clips, dodges, Stand Dodge, a whole Duel, multiplayer dodge) still pass.

### Checkpoint 2 pre-check: block and ability input

- Ability keys (E/R/C/V and the D-pad) are bound in C++ (`UGOTAHeroAbilityComponent::TryBindLocalInput`); the Blueprint does not gate them. The server's `Busy` refusal means only "another ability is active", so blocking never refuses a cast today.
- A cast sets the Blueprint's `Attacking` true and `CanMove` false until it finishes, and plays the cast clip on the visible body slot (not the character mesh).
- BP_Player's real block input, read from its graph with the editor-only, read-only `gota.Dev.DumpBlueprint` (2026-11-28):
  - RMB **Pressed** (melee stance) calls `StartBlock` once; nothing repeats while it is held. The server multicasts `MC_StartBlock`: a `Do Once` gate, then `Montage_Shield_Block` on the character mesh (stopping all other montages). Its `Block` notify sets `BPC_DamageSystem.IsBlocking` (about 0.09 s); its `ParryWindow` notify state sets `IsWithinParryWindow` (0.091 to 0.371 s).
  - The montage **completing** (1.38 s) calls `EndBlock`. **Holding RMB does not keep the guard: it expires on its timer** (the known limit in `GOTA_AI_DUEL_TEST_RESULTS.md`). The montage being **interrupted** also calls `EndBlock`, unless the guard is mid block-reaction.
  - RMB **Released** calls `EndBlock`: `IsBlocking` false, `ResetBlock` (re-arms the `Do Once`), stop the montage, parry window false. A second press during a guard does nothing.
- Measured: one `StartBlock` keeps `IsBlocking` for about 1.2 s and then it drops, with or without a cast in the middle (`probe_block_hold.txt` vs `probe_block_cast.txt`, Nyx Void Shield cast at 1.0 s). **A cast does not cancel the block.**
- Consequences for the guard forms, with no change to block, parry or input timing:
  - The server picks the defensive form when its own `IsBlocking || IsWithinParryWindow` is true at activation (the check `AGOTAPlayerCharacter` already uses). Otherwise the attack form. A guard that has expired under a still-held RMB is not a guard, so it gives the attack form.
  - A defensive cast leaves the Blueprint's `Attacking`, `CanMove` and movement alone and plays nothing on the character mesh, because any montage there would interrupt the guard and end it.
  - Note for test tooling only: `gota.Net.Hold block` re-presses `StartBlock` every 0.3 s, so it renews the guard after each expiry, which a player cannot do without releasing RMB. Tests that measure the guard's real length press once.

### Checkpoint 1 correction: the orbit was never drawn (found and fixed in checkpoint 2)

`UGOTAHeroBodyComponent::HideAttachedWeaponMeshes` hides every extra static or skeletal mesh on the pawn with `SetHiddenInGame` (meant for the shared prototype sword). It also hid the iron fragment orbit (`Hero Ayla: hid IronFragment0..5`), so in `2daf367` the orbit never rendered. Checkpoint 1's tests checked the rules and the replicated count, not drawability, so they passed. Fix: a hero's own presentation meshes carry the component tag `GOTAHeroVisual`, which the hide pass skips. `gota.Iron.Dump` now also logs `IRON DRAW` on every peer: pieces drawn, and pieces visible but hidden in game (`blocked`). Every Thousand Blades case asserts `blocked=0`.

### Checkpoint 2: Thousand Blades (verified 2026-11-28)

Code: `EGOTAAbilityKind::IronBlades`, guard-form fields on `FGOTAAbilityDef` (`FragmentCostMin`, `ProjectileSpeed/Radius`, `GuardCastTime/Cooldown/Duration/Radius/ShieldPerFragment`, `ProjectileFX`, `GuardFX`), the `Fragments` refusal (HUD "NOT ENOUGH IRON FRAGMENTS"), and the Perimeter on `UGOTAIronFragmentComponent` (replicated charges and radius, intercept, expiry, cleanup). Interception is one check in the existing server projectile sweep (`AGOTAProjectile::Tick`): a pawn with a ring is caught at the ring's radius, and a charge is spent instead of the hit. A perfect dodge is checked first and spends nothing. No new health, damage, status, projectile, dodge or cooldown system: the blades are `GOTAGAS::FireProjectile` deliveries, the protection is the existing `Shielded`, the cooldown is the slot's.

Behaviour as built (provisional numbers from the proposal):

| | Volley (not guarding) | Perimeter (guarding) |
|---|---|---|
| Form chosen by | the server's own `IsBlocking \|\| IsWithinParryWindow` at activation | same |
| Cost | all fragments, at least 2; fewer: refused, nothing spent, no cooldown | same |
| Effect | one blade per fragment, 0.08 s apart, 5 damage each, blockable, dodgeable, no stagger; target in a 40° cone within 12 m, exposed first; none: straight ahead | ring of 120 cm for 5 s, one intercept per fragment; `Shielded` 6 per fragment for 5 s |
| Cast | 0.2 s, interruptible (fragments already spent, like momentum), recovery 0.3 s | 0.1 s, not interruptible, no recovery; leaves `Attacking`, `CanMove`, movement and the character mesh alone; no body animation |
| Cooldown | 6 s | 10 s (same slot) |
| Ends | — | spent, expired, defeat, round over; cleared with the fragments on reset |

Temporary stand-ins: blades `P_Gideon_Primary_Projectile`, impacts `p_Countess_BladeSiphon_HitFX`, Perimeter cast `P_Countess_BladeSiphon_RingFX`, ring pieces the same engine cone as the orbit. Animation: Ayla's own `AS_Ayla_mage_soell_cast_4` for the Volley.

Test-only additions (non-shipping): `gota.Iron.Barrage <count> [interval] [seconds]` (once a Perimeter is up, its nearest hostile fires real delivery projectiles; reactive so multiplayer does not depend on script clocks) and the editor-only, read-only `gota.Dev.DumpBlueprint <asset> <filters>`.

Development runs before certification (not counted): Duel rules as designed first time; Horde, first try, the idle player died to the wave (the in-flight Volley was cancelled and fragments reset, correctly), so the script uses the usual setup `gota.Net.Sustain`; Story, first try, the guard did not rise because the player was not in melee stance, so the server correctly chose the Volley; the scripts now call `MeleeStance` first.

Verification, editor, first pass, `--only AylaBlades,AylaBladesMP,AylaIron,AylaIronMP,Ayla,AylaDodgeMP,Delivery,Heroes,Defense,CombatVisAyla`: **34 passed**, 0 failed, 0 inconclusive, 0 deferred; GPU 0%, no waiting. Logs `Saved/AbilityRegression/blades_ed1`.

- Duel rules: refusal at 1 fragment (nothing spent, cooldown 0.0); Volley of 4 hits for 20 (260 to 240); cooldown refusal keeps 3; an exposed target first (2 blades for 11.5, +15%); out of the cone, straight ahead, both blades end at max range; Perimeter cast inside the parry window, with block and parry state on the same timeline as without a cast (`blk=1 parryWin=1`, then `blk=1 parryWin=0`, montage ends on its timer); 3 projectiles intercepted at the ring, the 4th absorbed by the shield (10 of 18); an unspent ring expires after 5 s; defeat clears ring and fragments.
- Horde: Volley at the nearest enemy (a blade also hit an enemy in its path); guarded Perimeter intercepts an enemy's projectiles; expires with 2 unused.
- Story: Volley, then a guarded Perimeter that expires unspent.
- Another hero: no Thousand Blades, no iron.
- Multiplayer: the host's Volley at the remote Ayla; the remote's Volley through its own input (target none: the remote was not facing the host, which the test does not control); the remote's guarded Perimeter chosen by the server from its guard (6 charges), 3 intercepts, 3 expire. Her client logs 6, 5, 4, 3 charges and draws a 3-piece ring; the host draws the remote's ring (observer) the same.
- Regressions: Ayla, AylaDodgeMP, AylaIron, AylaIronMP, CombatVisAyla, Defense, Heroes, Delivery (projectile, zone, reset, caster death, multiplayer) all pass.

Not yet verified: packaged builds (checkpoint 6), and the Perimeter against a boss's projectile (MoltenBoulder) and under network latency.

### Checkpoint 3: Living Arsenal (verified 2026-11-29)

Code: `EGOTAAbilityKind::IronArsenal`, `EGOTAArsenalForm` and `FGOTAAbilityForm` (`NearForm`, `FarForm`, `FormSwitchDistance`, `FormHysteresis`, plus the guard fields `GuardRecoveryTime`, `GuardFragmentCost`, `GuardStatus`, `GuardStatusMagnitude`, `GuardReflectFraction`) in `GOTAAbilityTypes.h`; `EvaluateArsenal` and `ResolveArsenal` in `UGOTAHeroAbilityComponent`; the Shield's reflection on `UGOTAIronFragmentComponent` (`StartReflect`, `EndReflect`, pending reflections applied on the next server tick). No new damage, health, status or cooldown system: the strikes and the reflection go through `FGOTABlueprintCombat::ApplyDamage`, Striker through the existing `DamageInArc`, the protection is the existing `Fortified`, the cooldown is the slot's.

Behaviour as built (provisional numbers from the proposal):

| | Striker (near) | Spear (far) | Shield (guarding) |
|---|---|---|---|
| Chosen by | the server: the opponent within 3 m (hysteresis ±30 cm: stays Striker up to 3.3 m, switches back below 2.7 m) | the opponent from 3 m to 6 m, in line of sight | the server's own `IsBlocking \|\| IsWithinParryWindow` at activation |
| Cost | 3 fragments | 3 fragments | 2 fragments |
| Effect | 3 hits of 7, 0.2 s apart, 110° arc, 3 m; the last staggers | one thrust of 18, 6 m by 60 cm, knockback 400, staggers; blockable unless the target is exposed (Vulnerable), then it pierces the block | Fortified x0.25 for 4 s; each genuinely blocked hostile Blueprint melee hit reflects 50% of its real damage to the attacker |
| Cast / recovery | 0.15 s / 0.4 s | 0.35 s / 0.45 s | 0.1 s / 0.1 s; leaves `Attacking`, `CanMove`, movement and the character mesh alone |
| Refused | no opponent in reach (`NoTarget`/`OutOfRange`/`NoLineOfSight`), too few fragments, cooldown: nothing spent, no cooldown | same | too few fragments |

Cooldown 5 s for every form. Her own HUD previews the next form (`ARSENAL STRIKER/SPEAR/SHIELD`, replicated to the owner only).

**Shield reflection (the author's 2026-11-29 decision: the real 50%, not a flat value).** The blocked hit's real damage is only known inside the Blueprint, where blocking cancels it before C++ sees it. `BPC_DamageSystem.TakeDamage` now sets a new variable `GOTA_LastBlockedDamage` (double, default -1, category GOTA) from `S_DamageInfo.Amount` on the blocked branch only, immediately before `Call On Blocked`. Nothing else in the graph changed: block, parry, damage, Fortified and animation timing are as before. `UGOTADuelFighterComponent::HandleBlocked` reads it once, resets it to -1 (so a later block never reuses an old value) and passes it to `NoteDefense`. Rules:

- server only; only plain blocks (never parries) of a hostile, living opponent's Blueprint melee attack. A C++ hit (abilities, projectiles, reflections) is never reflected;
- at most once per attacker every 0.5 s;
- the reflection is applied on the next server tick through `ApplyDamage`, unblockable and unparryable, while a guard flag is set, so it can never be blocked and reflected again (no loops).

The Blueprint change was made with the editor-only `gota.Dev.PatchBlockedDamage [apply]` (dry run by default; idempotent; compiles and refuses to save on a compile error). Backup of the original asset: `Saved/Backups/BPC_DamageSystem_before_blocked_damage_2026-11-29.uasset` (SHA256 `81806EA40AA5CE0971DA595EB4E05CA31999C18CB161D7C4A1CF4F44A87F4334`). A fresh load of the graph with `gota.Dev.DumpBlueprint` confirmed the change. `BPC_DamageSystem` is shared by every character, so the final verification ran the whole suite.

Temporary stand-ins: Countess Blade Siphon effects for all three forms. Animations: Ayla's own `AS_Ayla_Triple_Combo_Attack_InPlace` (Striker, rate 1.3) and `AS_Ayla_Grip_and_Throw_Down` (Spear, rate 1.4); the Shield plays nothing on the body (it would end the guard).

Test-only additions (non-shipping): `gota.Iron.Provoke <Function> [seconds] [remote]` (once Ayla's Shield is up, the nearest hostile, or with `remote` the nearest non-local one, calls that Blueprint attack once, so multiplayer does not depend on script clocks), and `gota.Dev.PatchBlockedDamage`.

Melee damage values tested: the AI champion's slash (10, reflects 5.0, Duel) and a player's combo hit (20, reflects 10.0, multiplayer). The 20 case is player against player because the AI champion's fighter component never reports its own blocks (`OnBlocked` is not bound for it), so it cannot be a defender in a reflection test.

Verification, editor:

| Run | Build | Result | Notes |
|---|---|---|---|
| `arsenal_ed1` | provisional (flat 5) | 38 passed, 1 failed | All Living Arsenal cases passed, multiplayer included. The failure was the Thousand Blades rules case: its cooldown regex still expected one ability (`cd=[ThousandBlades:0.0]`). Test fixed; no gameplay change. Kept as evidence for the provisional version only |
| `arsenal_final_ed1` (first pass, whole suite) | final (50%) | 100 passed, 1 failed, 1 inconclusive, 11 deferred | Failed: `AylaArsenalMP`. The reflection was right (10.0 of 20.0) but the test was wrong in three ways: the "never another amount" pattern matched the Shield's own "reflects 50% of" line, the client's expected count of remote guard forms did not include the host's new Shield, and the host's Shield expired 35 ms before the reflection landed, so anti-recursion was not exercised. Inconclusive: `CombatVis` multiplayer (Cortado at 88% CPU). Deferred: `Delivery` and `EnemyPower` (busy again for over 5 min) |
| `arsenal_final_mp2` | final | `AylaArsenalMP` passed | The host now raises its Shield 1.5 s later; it was up from 36.1 s to 40.1 s, the reflection of 10.0 landed at 38.6 s and nothing came back. Asserted in order |
| `arsenal_final_rest` | final | **12 passed**, 0 failed, 0 inconclusive, 0 deferred | Reruns of `CombatVis` multiplayer and every `Delivery` and `EnemyPower` case; no waiting |

Together: every case of the suite passed on the final code (the 100 first-pass passes, then the 13 reruns); the first pass's failure, inconclusive and deferrals are recorded above as they were.

What the final runs show:

- Duel rules: out of range refused; too few fragments refused; Spear at 4.5 m for 18; cooldown refused; hysteresis at 3.2 m (Spear), 2.5 m (Striker), 3.2 m (stays Striker), 3.5 m (Spear); Striker 3 x 7; a Spear blocked by an unexposed guard (`landed=0`) and piercing an exposed one; Shield inside the parry window with block and parry on their usual timeline, Fortified x0.25 for 4 s; two shielded blocks of the champion's 10-damage slash reflect 5.0 each; under the Shield a parry and a blocked 8-damage C++ hit reflect nothing; expiry; defeat ends the Shield and resets fragments.
- Horde: an offensive form at the nearest enemy, then a guarded Shield. Story: no target in reach is refused with nothing spent; a guarded press makes the Shield. Another hero: no Living Arsenal, no reflection.
- Multiplayer: a remote Ayla's Spear, Striker and Shield chosen by the server from her own input; her client previews SPEAR, STRIKER and SHIELD; the host's 20-damage combo into her Shield reflects 10.0 while the host's own Shield is up, and is not reflected back.
- The rest of the suite (every hero, status, element, delivery, boss, combat visibility and multiplayer case) is unchanged by the Blueprint edit.

Not yet verified: packaged builds (checkpoint 6), reflection under network latency, and blocks of a boss's melee attack.

Possible follow-up (not done, outside this checkpoint): Iron Sense's 5-damage threat threshold could use `GOTA_LastBlockedDamage` for Blueprint attacks instead of the documented exception.
### Checkpoint 4: Cybernetic Overdrive and Burnout (verified 2026-12-03)

Code: `EGOTAAbilityKind::Overdrive` and its fields on `FGOTAAbilityDef` (`HealthCostFraction`, `FragmentRegenScale`, `BurnoutDuration`, `BurnoutStatus`/`BurnoutMagnitude`, `BurnoutBonusStatus`/`BurnoutBonusMagnitude`); `StartOverdrive`, `TickOverdrive`, `EndOverdrive` and `TryPayHealthCost` on `UGOTAHeroAbilityComponent`; `SetRegenScale` on `UGOTAIronFragmentComponent`. No new damage, health, status or cooldown system: the statuses are the existing Hasted, Empowered, Slowed and Vulnerable through `ApplyStatusTo`, the cost goes through her own `BPC_DamageSystem.TakeDamage`, the cooldown is the slot's. **The projectile perfect-dodge window is unchanged** (decision 5, declined).

Behaviour as built (provisional numbers from the proposal):

| | Value |
|---|---|
| Cast | 0.15 s, **while moving**: nothing rooted, no `Attacking`/`CanMove` change, no AI pause, no body clip (only its effect and sound), not interruptible. Slot C |
| Cost | 15% of her current health (an active shield excluded), when it resolves; never below 1 (at 1 health it is waived). If she cannot be damaged at that moment (dodge i-frames, Veiled) it is taken the moment she can |
| Overdrive, 6 s | Hasted 0.25 (walk x1.25), Empowered 0.20 (ability damage x1.2), fragment regeneration twice as fast (the 3 s delay after a spend is unchanged) |
| Burnout, 3 s, always | Slowed 0.30 (walk x0.70), Vulnerable 0.10 (incoming x1.1), no fragment regeneration; regeneration resumes 2 s after it ends |
| Cooldown | 20 s from Burnout's end (the slot shows 29 s from the cast). Refused while Overdrive or Burnout runs |
| Ends early | defeat, round end and reset clear it with no Burnout applied, and regeneration returns to normal |

**The cost is a price, not a hit.** It is applied as a final amount (no Fortified/Vulnerable scaling, unblockable, no forced interrupt), and the per-frame defence pass leaves it alone, so a shield, Fortified or Unbreakable never absorbs or refunds it. It is announced as non-hit health loss (`GOTAGAS::OnStatusDamage`, the status-tick rule), so it interrupts no cast and earns nobody "hit landed" momentum. **Hit reaction:** `BPC_DamageSystem.TakeDamage` calls `On Damage Response` whenever `IsInterruptible || ShouldForceInterrupt` (read with the dump tool, below), and BP_Player answers by playing `Montage_Sword_Hit` with **stop all montages**, which would end a block. For the cost's one call only, the damage system's `IsInterruptible` is held false and then restored exactly; no Blueprint was changed. The rules case proves a cast during a block keeps `Montage_Shield_Block` and `blk=1`.

Observation, not changed (outside this checkpoint): the same Blueprint rule means any non-forced C++ damage on an idle fighter, such as a Burning tick, plays `Montage_Sword_Hit` and stops its montages, a guard included.

Temporary stand-in: the cast effect is Greystone's `P_Greystone_Ultimate_Glow_Activate`; there is no power-up clip yet (a clip would fight her locomotion while moving; an upper-body one is an art need).

Tooling (editor-only, read-only): `gota.Dev.DumpBlueprint` now prints a pure node's own inputs (for example an `OR`), which is how the `IsInterruptible` condition was found (`Tools/Tests/probe_damage_response.txt`).

Development runs (not counted): `overdrive_dev1` passed a placeholder check but showed `Montage_Sword_Hit` playing right after the cost, which led to the `IsInterruptible` guard above; `overdrive_dev2` (the final code) passed all five cases.

Verification, editor, the whole suite on the final code (Overdrive touches the shared defence pass, activation and fragment regeneration):

| Run | Result |
|---|---|
| `overdrive_ed1`, first pass, whole suite (118 cases, report `overdrive_editor1.txt`) | 118 passed, 0 failed, 0 inconclusive, 0 deferred |
| Reruns | none needed |

One resource wait of about 100 s (other CPU at 54%) came before "Unbreakable: multiplayer"; the case then ran on a quiet machine and passed first time.

What the runs show:

- Duel rules: cast while walking away, the distance keeps growing, `atk=0` and no hit reaction; 19.5 of 130 (130 to 110.5); Hasted x0.25 and Empowered x0.20 (`walkx=1.25 dmgx=1.20`); the champion earns no momentum; a second press refused; the Spear does 21.6 (18 x 1.2); regeneration every 1 s; Burnout Slowed x0.30 and Vulnerable x0.10 (`walkx=0.70 inx=1.10`; the champion's slash 10 becomes 11) with no regeneration until it ends and the next 2 s later; 19.8 s of cooldown left at Burnout's end, a press refused; with Shielded 30, 15% of her own 99.5 and the shield keeps all 30; cast while blocking keeps the block montage; a reset clears it and its statuses; Veiled defers the cost until it ends; at 1 health the cost is waived; defeat clears it.
- Horde, under attack, and Story: cost, statuses, faster regeneration, Burnout and its end; in Story, pressed after Burnout, refused by its cooldown. Another hero: no Overdrive.
- Multiplayer: the remote Ayla's cast through her own input while walking; the server takes 15.0 of her 100, applies the statuses and Burnout and refuses her press after it; the host earns no momentum from her cost; her own HUD shows Hasted and Empowered, then Slowed and Vulnerable.

Not yet verified: packaged builds (checkpoint 6), and Overdrive under network latency.

### Checkpoint 5: Iron Dominion (verified 2026-12-03)

Code: `EGOTAAbilityKind::IronDominion` and its fields on `FGOTAAbilityDef` (`ZoneArmDelay`, `BossEffectScale`, `bCapturesProjectiles`, `ArsenalCooldownScale`, `ZoneShellMesh`, `ZoneShellMaterial`); `AGOTAIronDominionZone` (`GOTAIronDominion.h/.cpp`), a subclass of the existing `AGOTAEffectZone`; `StartDominion` and `IsIronFree` on `UGOTAHeroAbilityComponent`; `RefillFromDominion` on `UGOTAIronFragmentComponent`. The effect zone gained small hooks (`Pulse` and `OnShownArmed` made virtual, `OnExpired`, `Covers`, `CaptureAlong`/`OnCaptured`, an optional zone class for `GOTAGAS::SpawnZone`), and `GOTAGAS::AreOpposed` was split out of `CanAffect` unchanged. No new damage, status, projectile or cooldown system: the strikes go through `GOTAGAS::DeliverEffect`, the slow and exposure are the existing Slowed and Vulnerable through `ApplyStatusTo`, the cooldown and momentum cost are the slot's.

Behaviour as built (provisional numbers from the proposal):

| | Value |
|---|---|
| Cast | V, 100 Divine Momentum, 0.6 s, not interruptible; cooldown 45 s |
| Dome | radius 700 cm, centred where she stands at the cast's resolve, stationary |
| Arming | 0.8 s: nothing happens to anyone (no status, no strike, no capture). Threatened screens see the zone's amber warning decal and growing fill, plus 16 fragment shards rising and flickering round the edge |
| Active, 6 s | the steel shell appears; the shards orbit; a strike every second after arming (six in all) |
| Enemies inside | Slowed 0.30 and Vulnerable 0.15 (Iron Sense's value) as 1 s leases refreshed while inside, removed the moment they leave, are Veiled, die or the dome ends. A fragment strike of 6 each second through the delivery path: blockable, no stagger or interrupt (6.9 on an exposed target) |
| Bosses inside | slow 0.15 (the Quarry Behemoth's slow immunity still resists it), exposure 0.08 (Iron Sense's boss value), strikes 3 |
| Projectiles | hostile delivery projectiles crossing its edge, or fired from inside, are destroyed by the server (the Molten Boulder included). Her own, an ally's, and non-projectile boss attacks (melee, charge, slam, grab, hazards) are never touched |
| Ayla inside her own dome | refilled to 6 on entering and at every strike; Thousand Blades and Living Arsenal cost nothing (the volley uses all 6); Living Arsenal's cooldown halves (2.5 s). Outside it: no bonuses |
| Ends | after 6 s, on reset or round end, or when she is defeated; leases are released then |

**Leases never shorten other statuses.** The dome refreshes its slow and exposure only when they are about to run out (under 0.5 s left), so a longer slow from another source keeps its own duration, and on exit only a status with a lease's time or less is removed: a longer one stays. An immune target is asked once per visit (one "resists" line).

**Remote players under latency.** The arming is the zone's existing telegraph (each screen counts down less half its ping; the server's reliable arm turns it active if that arrives first). The shell, shard assets and zone decals are preloaded with the ability set on every peer, so the first cast loads nothing.

**A new dome replaces an older one** of the same caster (defensive: with a 45 s cooldown and a 7.4 s dome it cannot happen in play, and it is not covered by a test).

Temporary stand-ins (art needs): the cast clip `AS_Ayla_mage_soell_cast_3` (a two-arm raise is needed); Countess Blade Siphon ring and hit effects; the shell is the engine sphere with `M_GOTA_TEMP_IronDominionShell` (an unlit, translucent fresnel material made by the ability builder); the shards are her fragment cones. No metal audio yet.

Development runs (not counted): `dominion_dev1` (placeholder checks) showed that the script's block step came after the dome had ended, and that a reset clears an old dome before a recast (so "replaced" was not reachable from tests); the script was reordered. `dominion_dev2` (the final code and checks) passed all six cases.

Editor regression, 2026-12-03 (the final Iron Dominion code; machine idle throughout: GPU 0-1%, CPU at most 18%):

| Run | Scope | Result |
|---|---|---|
| First pass (`cp35_full`) | the complete suite, 124 cases | **122 passed, 2 failed**, 0 inconclusive, 0 deferred. All six Iron Dominion cases passed |
| Rerun 1 (`cp35_rerun`) | AylaBlades, AylaOverdrive (8) | 6 passed, 2 failed (different races, below) |
| Rerun 2 (`cp35_rerun2`) | AylaBlades, AylaOverdrive (8) | 7 passed, 1 failed (Blades Horde: a fault in my new setup, below) |
| Rerun 3 (`cp35_rerun3`) | AylaBlades (4) | 4 passed |

The first-pass failures, kept as they happened (neither is an Iron Dominion defect; no Dominion code is on either path, and no dome was active):

- **AylaOverdrive, Duel rules**: two checks expected the cooldown list to end at Overdrive; it now ends with Iron Dominion's slot (`CyberneticOverdrive:19.6 IronDominion:0.0]`). The values were right. The two checks now allow the new slot (test change only).
- **AylaBlades, Horde**: a live-wave race. A Ground Smash hit Ayla 0.2 s after her block press and broke her guard, so the next press was (correctly) a volley, not the guard form.

Rerun 1 found two more races in the same old scripts: in Blades Horde an enemy hugging her outside the volley's 40-degree arc gave "no target"; in Overdrive's Duel rules her hasted walk from step 1 was still going when the champion was placed at 4.5 m, so the Spear (range 6 m) was refused out of range. Test setup was hardened, no gameplay changed: Overdrive's script ends the walk (`gota.Net.Hold stop`) before the placement, with no timing change; Blades Horde holds the wave still (`gota.Net.Status ea Stunned`) for each press and faces her to the nearest enemy first. Rerun 2 showed the facing block press was still active at the volley (it cast the guard form), so the volley now waits 2 s after it. Only the affected groups were rerun, as instructed.

What the runs show:

- Duel rules: refused below 100 momentum; the champion inside at the cast leaves during the arming and is untouched; she is refilled 1 to 6 at arming; inside it gets Slowed x0.30 and Vulnerable x0.15 (`walkx=0.70 inx=1.15`), strikes of 6 (260 to 253.1), no hit montage; leaving removes both at once, a strike with nobody inside, re-entering gives them again; a second press refused by the cooldown; inside, Thousand Blades fires 6 and Living Arsenal strikes with nothing spent, Living Arsenal's cooldown 2.5 s; her own blades never captured; six strikes, then its leases removed; a test projectile torn apart where it crosses the edge (after 420) and one fired from inside (after 0), Ayla untouched; a guarding champion's strike blocked (`landed=0`, block reaction only); Veiled removes its leases; made immune to slows, the slow is resisted and the exposure applied; a 6 s slow from another source is kept on exit and on reset; a reset ends the dome; the champion's defeat and the round's end clean up.
- Boss: the Quarry Behemoth inside resists the slow, is exposed x0.08, takes six strikes of 3.0; its Molten Boulder is torn apart; its Earthshaker hits Ayla for 22 untouched by the dome.
- Horde, with the wave attacking: four enemies inside struck each second, she is refilled, Living Arsenal free with a 2.5 s cooldown, the dome ends on time. Story: refused without momentum, then cast, armed, refilled, ends on time, and refused by its cooldown. Another hero: no Iron Dominion.
- Multiplayer: the host's dome over the remote Ayla: the remote's screen shows the threat warning (`threat=1`), the telegraph shards and shell, the active dome and every strike; its HUD shows Slowed and Vulnerable. The remote's own dome through its own input: the server places it, strikes the host, makes the remote's Thousand Blades free, and tears apart the host's projectile.

Packaged and network-latency results: see Checkpoint 6 below.

### Checkpoint 6: packaged multiplayer certification of the whole kit (2026-12-04)

Package `B:\Unreal\GOTA_Builds\AYLA_CP3_9ada593` (a new folder; no earlier package touched), built once from the clean tree: game code 9ada593, HEAD 5e212de (test tooling only), stamp in `GOTA_REVISION.txt`. Build successful. No gameplay source changed during or after packaging. Machine idle throughout (GPU 0%, CPU at most 21%, no waiting).

New cases (5e212de): AylaKitDuelMP, AylaKitStoryMP, AylaKitHordeMP. A remote Ayla uses her whole kit through her own input: Stand Dodge, a guarded Thousand Blades (Perimeter), a guarded Living Arsenal (Shield), Cybernetic Overdrive and its Burnout, Iron Dominion, and a free Thousand Blades inside it. The server's decisions are checked on the host; her own screen (perimeter, preview, chips, dome telegraph and shell) is checked on the client. The runner can now add network emulation to both processes (`GOTA_MP_HOST_EXEC`, `GOTA_MP_CLIENT_EXEC`).

| Run | Scope | Result |
|---|---|---|
| First pass, no emulation (`cp36_pkg`) | every Ayla group, single-player and multiplayer, including the three kit cases (41) | **38 passed, 3 failed** (AylaDodgeSpamMP, AylaDominionMP, AylaBladesMP), 0 inconclusive, 0 deferred |
| First pass, latency and loss (`cp36_pkg_lag`): client 120 +/- 30 ms and 5% loss, host 60 ms and 3% loss | every Ayla multiplayer case and the three kit cases (11) | **7 passed, 4 failed** (AylaDodgeMP, AylaDominionMP, AylaBladesMP, AylaIronMP), 0 inconclusive, 0 deferred |
| Rerun 1, no emulation (`cp36_rr1`) | AylaBladesMP, AylaDominionMP after the test fixes | 2 passed |
| Rerun 1, latency and loss (`cp36_rr1_lag`) | the same two, plus one repeat of AylaDodgeMP and AylaIronMP | 3 passed, **AylaIronMP failed again** |
| Rerun 1, no emulation (`cp36_rr1_spam`) | AylaDodgeSpamMP | 1 passed |

All three kit cases passed on their first pass, both with and without emulation. AylaDodgeSpamMP was not run with emulation: it checks the server's 0.5 s limit on showing a remote dodge, and jitter would change what it measures.

The first-pass failures, as they happened:

- **AylaBladesMP (both runs): test fault.** Its 3.2 client script pressed `gota.Net.Ability 0`. A bare number is a player index. In the packaged client, index 0 was the host's pawn, so both presses went to the wrong fighter and nothing was cast. Every other client script already used `-1 <slot>` (this machine's own pawn); this one now does too.
- **AylaDominionMP (both runs): check fault.** Its checks named the casters `BP_Player_C_0` and `BP_Player_C_1`, the editor's object names. Packaged names differ (`BP_Player_C_2147482287`). Both casts, the remote's free Thousand Blades and the capture of the host's projectile all happened in both runs. The checks now count the casts (two; the host script presses once, so the second is the remote's input) without naming the casters.
- **AylaDodgeSpamMP (no emulation): intermittent, host hitch.** The server rejected the third cue (sent 0.75 s after the first) as "too soon". The host logged 9 frames in that 0.75 s, after 14 in the 0.2 s before it. The limit measures world time, which the engine clamps per frame, so about 0.95 s of real time counted as less than 0.5 s. It passed on rerun. Presentation only: the host misses one remote dodge animation; gameplay is unaffected. Possible fix (not made): measure the limit in real time.
- **AylaDodgeMP (latency and loss): intermittent, a real presentation effect.** Her second dodge cue reached the server about 0.69 s late. The server's echo then arrived at her own client after her local dodge had finished, so "already playing, skipped" did not apply, and **she saw the dodge play twice**. The server also did not keep the late montage playing for the host to see. It passed on rerun. Presentation only: the dodge's protection does not depend on the cue. Possible fix (not made): the owner never replays the dodge-cue echo, since it always plays it locally first.
- **AylaIronMP (latency and loss): reproduced on rerun; shared block handling, not Ayla's kit.** The test holds block with a helper that re-presses StartBlock every 0.3 s. Without lag the server ignores those presses during an active block. With lag, the server restarted her block montage every 0.3 to 0.6 s, and both host swings landed shortly after a restart (in the first pass, after two block starts in the same server frame). No block was recorded, so (correctly) no iron was paid. BP_Player's block (StartBlock, Montage_Shield_Block, IsBlocking) is shared by every hero. A real press starts one block, so a player is affected only when presses arrive close together under lag. Not fixed here; the Blueprint was not changed. Why a restart drops the guard was not confirmed in the Blueprint.

Test changes from this checkpoint: `ayla_blades_mp_client.txt` (presses on its own pawn) and the AylaDominionMP checks in the runner. No gameplay source or asset changed.

### Checkpoint 6 follow-up: the network findings closed (2026-12-04)

Approved: (1) an owner never replays the server's copy of its own dodge cue; (2) the server's 0.5 s dodge-display limit in monotonic real time; (3) find out whether AylaIronMP's guard loss is a test artifact or a shared block defect, without changing block mechanics.

Code (game code, verified in package `AYLA_CP36NET_2d54033_9a2c7e569b03`; the committed diff matches the stamp's hash `9a2c7e569b03`):

- `UGOTAMontageReplicator::Multicast_PlayMontage`: on the owning client, the dodge cue from the server is skipped ("played locally at the dodge, skipped"); its machine always plays it at the dodge. Observers still play it. Diagnostic: the server logs when a dodge cue ends and whether it was cut short.
- `AGOTAPlayerCharacter::Server_DodgePerformed`: the limit uses `FPlatformTime::Seconds()`. Duplicate suppression is unchanged (0.5 s); the dodge's gameplay is untouched (the cue is presentation only). The log shows real and game time for each accepted or refused cue.
- `AGOTAPlayerCharacter::ProcessEvent`: a diagnostic log of each remote `SR_StartBlock` / `SR_EndBlock` as the server receives it (guard state, position in its block montage). No behaviour change.
- Test commands: `gota.Net.HitchOnCue` (one long server frame right after a remote dodge cue) and `gota.Net.AttackWhenGuarded` (the host swings when the remote's guard rises on the server).

New cases: AylaDodgeLateEchoMP (the client adds 700 ms to everything it sends after watching the host's two dodges, so every echo of its own two back-to-back dodges returns after the local cue has ended) and AylaDodgeHitchMP (a 1 s server frame between two cues 0.75 s apart).

| Run | Package | Scope | Result |
|---|---|---|---|
| First pass, no emulation (`cp36net_pkg`) | `..._8f49e3df13f0` | AylaDodgeMP, AylaDodgeSpamMP, AylaDodgeLateEchoMP, AylaDodgeHitchMP, AylaIronMP, CombatVis (an existing hero, UPA Warden, for the shared montage replicator) | **4 passed, 2 failed** (AylaDodgeHitchMP, AylaIronMP) |
| First pass, client 120 +/- 30 ms and 5% loss, host 60 ms and 3% loss (`cp36net_lag`) | same | AylaDodgeMP, AylaDodgeLateEchoMP, AylaIronMP | 3 passed |
| Diagnostic, not certification (`cp36net_diag`) | same | the original AylaIronMP pair under the same latency | ran; evidence below |
| Final package, no emulation (`cp36net2_pkg`) | `..._9a2c7e569b03` (only `AttackWhenGuarded` changed) | the same six | **4 passed, 2 failed** (AylaDodgeSpamMP, AylaIronMP: check faults, below) |
| Final package, latency and loss (`cp36net2_lag`) | same | the same three | 3 passed |
| Final package, rerun (`cp36net2_rr1`) | same | AylaDodgeSpamMP, AylaIronMP with the corrected checks | 2 passed |

AylaDodgeSpamMP and AylaDodgeHitchMP were not run with emulation: both send unreliable cues at exact spacing, which random loss and jitter would change.

Failures, as they happened (none was a defect in the fixes):

- AylaDodgeHitchMP (first package): the server played both cues, but the trace showed one start. The first cue ended and the second began in the same frame, and the trace polls per frame by montage asset. The check now counts the server's sends and ends.
- AylaIronMP (first package): `AttackWhenGuarded` fired on a guard already 1.1 s into its 1.38 s block, which ended before the swing landed. It now waits for the guard to rise (second package).
- AylaDodgeSpamMP (final package): the server played both accepted cues, but its first ran 1.59 s on the host, so the second restarted it (interrupted, correctly) and the trace saw no new start. The same long server-side duration is in the 9ada593 first pass (0.97 s), so it predates these changes. The check now counts the server's sends.
- AylaIronMP (final package): both swings were blocked and paid iron. The check forbade any hit, and the remote's riposte on the host (5.0 and 0.8) is normal play. It now forbids only the swinging host's hits on her.

What the runs show:

- Late echo: with 700 ms added, both of the owner's echoes arrived after her local cue had ended and were skipped; she showed each dodge once; the host showed both (server sends, nothing cut short); her screen played the host's two dodges as an observer. Same result under 120 ms + 5% loss.
- Hitch: after the 1.00 s server frame, the second cue arrived 1.02 s real but **0.01 s game time** after the first (final package: 1.37 s real, 0.02 s game). The old rule would have refused it; it was shown. Without a hitch, the 0.2 s duplicate is still refused (0.22 s real, 0.22 s game).
- Existing hero: CombatVis (UPA Warden host, attacks, guards and hits on both screens) passed on both packages.

AylaIronMP guard loss: **a test artifact**, with a narrow shared quirk underneath. Evidence (`cp36net_diag`): the old helper `gota.Net.Hold block` calls StartBlock every 0.3 s for the whole hold. Her real input calls it once per press, and BP_Player's block ignores a press while guarding (a DoOnce in MC_StartBlock, reset by MC_EndBlock). Under latency the client's block runs one trip behind the server's. A re-press reaches the server after its block has ended, starts a new one, and the client's own end of the previous block (`SR_EndBlock`, sent when its montage finishes) then arrives and ends the new block: the server log shows `SR_EndBlock` arriving 0.00 to 0.31 s into a newer block with IsBlocking=1, repeatedly, and both swings landed in those gaps. With one press per block (the corrected test), no `SR_EndBlock` ever arrived during a server block, with or without latency, and every guarded swing was blocked.

The quirk for a real player: a second block press in the last round trip of her own block gets a server block that is cancelled about one trip later. Without latency the same press is ignored, so the outcome (no guard after the first block ends) is the same; the difference is a brief guard and block animation seen on the server and by observers. Possible fix (not made, shared by every hero): the server ignores an `SR_EndBlock` that arrives sooner after the current block began than the connection's round trip plus a margin (the client cannot yet have played that block); or the block events carry a block number and the server ignores an end for an older block.

Test changes: AylaIronMP (one StartBlock per press every 2.5 s; the host swings when the guard rises); the dodge checks for the new owner message and the server's sends; the original pair kept as `ayla_iron_hold_diag_*` (diagnostic only).

### Host-view Stand Dodge duration: cause found, no change made (2026-12-04)

The open item from Checkpoint 6: on the listen host, a remote Ayla's dodge cue (`AM_GOTA_DodgeCue`, 0.600 s) sometimes ran far past its length (0.97 s in the 9ada593 run, 1.59 s in `cp36net2_pkg`). Diagnostic package `AYLA_CP36NET_28b551a_809dea4141cb` (adds only the test command `gota.Net.CueWatch`, which logs every active dodge-cue instance on the host each frame: position, rate, weight, time dilation, whether the mesh ticked its pose).

| Run (packaged, diagnostic) | Host's copy of the remote's cue | Host's own cue |
|---|---|---|
| Spam pattern, no hitch (`cuewatch_pkg`) | 0.57 s and 0.55 s, rate 1.00, dilation 1.00, longest pause 0.03 s, ended normally | n/a |
| Real dodges, no hitch (`cuewatch_pkg`) | 0.56 s and 0.55 s, as above | 0.58 s and 0.58 s |
| Real dodges, the dodging client stalled 1.0 s right after its first dodge (`cuewatch_stall_pkg`) | **1.74 s: frozen 1.36 s** (pose ticked in 15 of 131 samples), then cut off by her next cue (`INTERRUPTED`) | 0.58 s and 0.57 s |

Cause: **none of the four candidates.** The server sent every cue on time and once (no delayed delivery, no duplicate), the rate was always 1.00, and the interruption is only a consequence. On a listen server, Unreal advances a remote player's character animation only when that player's movement updates arrive (the character movement component's autonomous pose tick, which keeps the server's root motion in step with the client), not every host frame. When the dodging player's own game hitches, it sends no movement, so the host holds her dodge pose until the updates resume, then plays the rest, and her next cue cuts it off. The `cp36net2_pkg` case matches exactly: the client advanced 5 frames in 0.92 s (a hitch on its machine) right after its first dodge, and the host released the late end and the next start together 28 host frames later.

Decision: no code change. The fix would not be targeted: the same rule drives every montage of every remote player on a listen host (attacks, blocks, casts), and overriding it would put the server's animation out of step with the client's movement. Players see it only when the dodging player's own game stalls. Diagnostic case kept: `AylaCueStallDiagMP` (with `AylaCueSpamDiagMP` and `AylaCueDodgeDiagMP`), not certification.

### Projectile warning and Iron Dominion (2026-12-04)

A hostile projectile's ground lane used to run its full length through an armed Iron Dominion, although the server destroys the projectile at the dome's edge. The lane now ends where the dome will capture it, and the mark under the projectile goes when it reaches the edge; a projectile captured where it is fired shows no lane. Presentation only: the capture rules, damage and networking are unchanged. The listen host asks the server's own capture test; a client, which knows neither the rules nor the teams, uses the dome shown active, a capture flag sent once with the dome, and the sides as the lane's threat test reads them. Verified in the editor, first pass: AylaDominionLaneMP (new: her lane stops 291 and 295 cm ahead for the server's captures at 320; the projectile before the dome keeps its full lane and hits) and AylaDominionMP. Not yet run in a package.

## Known issues (deferred, recorded 2026-12-04)

- **Rapid-repress block flicker (shared block system, every hero).** Under latency, a second block press in the last round trip of the player's own block starts a server block that the client's late `SR_EndBlock` for the previous block cancels about one trip later. The player's own outcome matches the no-latency case (no guard after the first block ends), but the server and observers briefly see a guard and the block animation. Evidence and the two candidate fixes (ignore an `SR_EndBlock` that arrives sooner than RTT plus a margin after the block began, or number the blocks) are in the Checkpoint 6 follow-up above. Not changed: the author decided to leave the shared block system alone during Ayla's polish.
