# Ayla: playable (checkpoint 2)

Ayla is a playable, selectable GOTA fighter. Her own Meshy body and animation library sit on top of the shared combat frame. Her four signature abilities belong to checkpoint 3 and are not started: she uses the shared kit only.

## How she is built

GOTA heroes share one gameplay pawn, `BP_Player`. It owns movement, melee, block, parry, dodge and perfect dodge, Divine Counter, health and damage, death and respawn, and replication. Each hero wears a cosmetic body over that pawn. The pawn's own mesh, the mannequin, is hidden but keeps animating, so every montage, notify, hit window and socket runs unchanged. Ayla follows the same pattern, so none of those systems is duplicated or replaced.

| Piece | Asset | Notes |
|---|---|---|
| Hero definition | `/Game/Heroes/Data/DA_Hero_Ayla` (existing) | Now `PLAYABLE`, `BP_Player` pawn, body `SK_Ayla`, retargeter, clip set. Identity, card text and portrait unchanged |
| Body | `/Game/Characters/Ayla/Mesh/SK_Ayla` | Her own 28-bone skeleton, natural height (about 161 cm); not scaled, bind pose untouched |
| Retargeter | `/Game/Characters/Ayla/Rigs/IK_GOTA_Ayla`, `RTG_GOTA_Manny_Ayla` | Same method as the Paragon bodies (`Tools/Ayla/GOTA_BuildAylaRig.py`); the fallback for anything without her own clip |
| Her clips | `/Game/Characters/Ayla/Data/DA_AylaBodyAnimSet` | New data asset type `UGOTAHeroBodyAnimSet` (`Tools/Ayla/GOTA_BuildAylaAnimSet.py`) |
| In-place copies | `/Game/Characters/Ayla/Animations/InPlace/` | Six derived clips; the imported originals are unchanged |

**How her own clips play.** Hero bodies use a native anim graph: the pose is retargeted from the hidden mannequin, with a slot on top for divine abilities. A new layer sits between them and is active only for a body with a clip set:

- **Locomotion.** Her own Idle 9, Walking Woman and Run 02 blend by the capsule's real ground speed. Walking reaches its authored pace at 167 cm/s, and Run 02 at `BP_Player`'s top speed of 500 cm/s.
- **Jumping.** The airborne part of Regular Jump shows while the capsule is falling.
- **Death.** On defeat her Dead clip plays once and holds its last frame.
- **Combat.** Each mapped combat montage on the hidden frame shows her own clip at the same progress. Timing keys pin her strikes to the frame's hit notifies. Block and hit reactions affect only the spine, arms and head, so her legs keep moving with the capsule.
- **Anything else.** Any montage without a clip shows the retargeted frame, so no action is ever unanimated.

Every other hero has no clip set, and its body is unchanged.

| Combat frame montage | Ayla's clip | Notes |
|---|---|---|
| `Montage_SwordCombo` (player combo) | `Triple_Combo_Attack_InPlace` | The frame's hits at 0.70, 1.29 and 2.58 s are pinned to her strikes at 0.77, 1.53 and 2.23 s |
| `Montage_Shield_Block` | `Block5` | Upper body |
| `Montage_Shield_Block_React`, `..._NoRootMotion` | `Sword_Parry` | Blocked hit, parry |
| `Montage_Sword_Hit` | `Hit_Reaction_InPlace` | Upper body |
| `Montage_Hadouken` (magic stance) | `mage_soell_cast_3` | |
| `Montage_Sword_Slash` (AI frame) | `Double_Combo_Attack_InPlace` | When an AI plays Ayla |
| `Montage_Sword_SpinningAttack` (AI) | `Axe_Spin_Attack` | |
| `Montage_Melee_GroundSmash` (AI) | `Grip_and_Throw_Down` | |
| `Montage_Stagger` (AI) | `Hit_Reaction_InPlace` | |
| `Montage_Sword_Block_React` (AI) | `Sword_Parry` | |
| `AM_GOTA_DodgeCue` (every real dodge) | `Stand_Dodge`, shortened | Full body. See Stand Dodge below |
| Sheathe, unsheathe, AI jump attack | Retargeted frame | No matching clip. Jump Attack was not in the Meshy export |

## Stand Dodge

The frame's dodge is the Blueprint's own teleport and 0.2 s invulnerability, not a montage. Ayla now shows `Stand_Dodge` on every real dodge (`d1dddde`).

- **Trigger.** `BP_Player`'s `DodgeToLocation` calls `NotifyDodgePerformed` once its DoOnce passes, so the cue comes from the dodge itself, never from invulnerability. Divine Counter, Veiled and the boss's Phase II roar make her invulnerable but never play it.
- **Cue.** `AM_GOTA_DodgeCue` is a 0.6 s cosmetic montage on its own slot (`GOTACosmetic`), so an attack on the combat frame keeps playing. Ayla's body set maps it to a shortened Stand Dodge: deepest at 0.2 s, when the invulnerability ends, then recovery, so the pose does not suggest protection after it ends. A hero whose body set has no mapping plays nothing.
- **Network.** The owner plays it at once. A client's dodge reaches the server by an unreliable RPC. The server checks it itself (alive, not incapacitated, at least 0.5 s after the last; 0.9 s until `d373488`), and the existing montage replicator shows it to everyone else. The owner skips the server's copy as "already playing".
- **Unchanged.** Teleport, invulnerability, perfect-dodge timing, collision and damage stay in the Blueprint, which only gained the one call. `Quick_Step_and_Spin_Dodge` and Backflip stay unused imports.

Tools: `Tools/GOTA_BuildDodgeCue.py` (montage, slot and the Blueprint call), `Tools/Ayla/GOTA_BuildAylaAnimSet.py` (mapping and timing), `Tools/Ayla/GOTA_AylaDodgeProfile.py` (clip profile).

## Root motion

Ayla's skeleton has no root bone, so travel baked into a clip moves her pelvis and would carry her body away from the capsule the server moves and hits. `Tools/Ayla/GOTA_AylaClipAudit.py` measured every clip's pelvis travel. `Tools/Ayla/GOTA_AylaInPlace.py` made in-place copies of the ones that travel. Each copy removes only the slow horizontal travel (a 1 s moving average) and keeps her sway, height and every rotation.

| Clip | Largest pelvis distance from bind: original → in-place |
|---|---|
| Triple Combo Attack | 151 cm → 16 cm |
| Double Combo Attack | 116 cm (starts 1.1 m to the side) → 9 cm |
| Hit Reaction | 93 cm → 25 cm (the quick flinch is kept) |
| Quick Step and Spin Dodge | 169 cm → 37 cm (still ends turned 46°, so it is not used) |
| Basic Jump | 119 cm → 16 cm |
| Regular Jump | Rise above standing height removed (the capsule carries her up), crouch kept |

The locomotion, block, parry, spell and spin clips were already in place. Dead keeps its natural 60 cm fall. A defeated fighter is no longer hit, and the drift check counts only living fighters.

Nothing else was changed to keep her on the capsule. There is no blanket invulnerability, no change to hit timing, and the capsule does not follow the animation.

**Measured** with `gota.Test.BodyDrift`: the largest horizontal distance between her visible pelvis and her capsule while she is alive. Single player, combo, block, hits and spell: Ayla 23 cm (mean 6). For comparison, the existing retargeted bodies measured Nyx 28 cm and UPA Warden 24 cm. Listen server with a remote Ayla, on the client: 8 cm.

## Weapon

Her card's weapon is **Dual Cybernetic Gauntlets**, and her model already has armoured cybernetic forearms and hands. She fights with them: no weapon was added or invented. The shared frame's prototype sword and shield stay hidden on her, as on every hero, and its hit traces are unchanged.

Her Meshy clips named for an axe or sword (Axe Spin Attack, Sword Parry) read as gauntlet strikes and guards, because nothing is in her hands. Her hands are single bones with no fingers, so grips cannot be posed. That is not needed for gauntlets.

## Hero selection

She is selected through the existing frontend: the menu's selection, then a request the server validates. Ayla is `PLAYABLE` because she was verified through a full match. Every other roster hero stays `IN_DEVELOPMENT`.

Before promotion, the menu sent `Hero=Ayla` and the server rejected her ("In development ... cannot be selected") and substituted UPA Warden. After promotion, with no developer flag, the server accepted her and her body and clips appeared.

## Verification

Regression cases in `Tools/GOTA_AbilityRegression.py`, all in the editor. The packaged results are recorded in a following docs commit, against the committed code.

| Case | What it checks | Result |
|---|---|---|
| Ayla combat (`ayla_combat.txt`) | Combo, quiet guard, guard under attack, blocked hit, hit, spell; her own clip for each; drift under 45 cm | Pass (quiet machine) |
| Ayla boss (`ayla_boss.txt`) | Boss dodge, hit and death clip, drift | Pass |
| Ayla perfect dodge (`power_dodge.txt`) | Shared perfect dodge and Divine Counter with her body | Pass after the boss stall fix (`12c4358`); it had failed only when a stalled frame dropped the boss's attack |
| Ayla whole match | A full Duel to a winner, her block and death clips | Pass |
| AylaMP (listen server, remote Ayla) | Body and clips on the client, drift 8 cm | Pass |
| AylaHorde (host plus Ayla clients) | Remote Ayla dies and comes back at the next wave | Pass, after its setup fix (host kept alive until the clients join) |
| CombatVisAyla (UPA Warden host, Ayla client) | Each sees the other's and its own attacks, guards and hits | Pass on the clean machine. Inconclusive earlier with a starved client |
| Menu selection (`ayla_menu_select.txt` from the frontend, no developer flag; a scripted run, not a suite case) | Server accepts `Hero=Ayla` and applies her body | Pass |

The clean-machine full suite (`GOTA_MULTIPLAYER_COMBAT_ANIMATION.md`) included every Ayla case above: none failed.

### Checkpoint certification (2026-11-25 to 26)

Final game code `dae0804` (stance fix on top of `7e55756`). Test scripts and harness up to `021b0e1`; they are test tools only and not part of the package. Every timing-sensitive case ran behind the resource gate (`Tools/GOTA_ResourceHealth.py`), because another project's local LLM workload shared the PC. First passes and reruns are kept apart. DEFERRED means not run: neither a pass nor a failure.

| Run | Code | Result | Notes |
|---|---|---|---|
| Editor first pass | `7e55756` | 81 passed, 5 failed, 4 inconclusive | Started before the gate; the run went from about 50 fps to 2-5 fps at about 11:55. Resource conditions for the failures are unknown (not measured). Kept as recorded |
| Packaged first pass, `AYLA_CP2_7e55756` | `7e55756` | 89 passed, 1 failed | Quiet. The failure is a **real, pre-existing defect**: Molten Boulder's first launch loads an asset synchronously (`FlushAsyncLoading`), once about 410 ms (normally about 12 ms), so the boulder landed before the dodge. Separate fix approved |
| 4 packaged visibility sessions | `7e55756` | Every player saw every fighter's attacks, guards and hits; 0 duplicate starts | Found a stance reversal under latency, fixed in `dae0804` |
| Editor first pass | `dae0804` | **88 passed, 1 failed, 1 deferred** | Failure: AylaHorde test setup (the host was defeated before the client joined, so the match ended). Deferred: CombatVis (60 min wait during LLM load) |
| Editor reruns | `dae0804` | CombatVis pass; AylaHorde pass (healing on throughout, so not counted as respawn evidence) | |
| Packaged first pass, `AYLA_CP2_dae0804` | `dae0804` | **88 passed, 0 failed, 2 deferred** | The 2 deferred cases (GaleRush) waited out the LLM load; the rest ran quiet. This run's Ayla perfect dodge passed; the boulder stall is intermittent and still a defect |
| Packaged rerun of the deferred group | `dae0804` | GaleRush 4/4 pass | Quiet |
| 4 packaged visibility sessions | `dae0804` | All quiet, all processes exited by themselves. Clients saw every other fighter's combos, guards and hits, plus their own; Ayla's own clips on her screen and on others'. **0 duplicate starts; every stance correction was 0 -> 2 (no reversal)** | Duel UPA Warden and Duel Ayla client at 120 +/- 30 ms and 5% loss; three-player Story with a late joiner, and lagged |
| Unaided death and respawn (AylaHorde, revised) | `dae0804` | **Pass in the editor and packaged** | Healing off ("NET sustain off") and the match still running (`ended=0`) before the remote Ayla's death; death clip; respawned at the next wave; the respawned fighter's attack reached the server and showed her clip |

**Certified:** Ayla is playable and selectable, with her own clips, in single player and in multiplayer (host, owning client and remote observers), on game code `dae0804`, in the editor and packaged.

**Her guard check cannot hide a wrong clip.** Under load, an AI hit landing in the same frame as her block replaced the block montage with the block reaction, and the guard check was briefly loosened to accept either clip. It is now strict. The script first raises a quiet guard with nothing incoming, so there is no race. The check then requires `Montage_Shield_Block -> own clip AS_Ayla_Block5 (upper body)`. It fails on any line mapping the block to another Ayla clip, or the block reaction to anything but `Sword_Parry`.

### Stand Dodge certification (2026-11-27 to 28)

Game code `d1dddde`, package `B:\Unreal\GOTA_Builds\DODGE_d1dddde` (stamped `d1dddde`, no tracked changes). Every run went behind the resource gate. All records are kept, including runs that did not count.

| Run | Result | Notes |
|---|---|---|
| Editor, first attempt (before the commit) | 1 failed, 6 deferred | Startup over 5 min (the skeleton edit rebuilt animation data) failed the first case; the LLM load deferred the rest |
| Editor, two queued runs | 7 deferred each | The gate found no 5 quiet minutes in either 3 h window (Ollama 55-100% of the GPU) |
| Editor, quiet machine | **Invalid**: 7 "failed" | A harness error: a relative log folder sent every log under the engine's folder, so the runner scored empty files. The runner now makes it absolute. Checked afterwards, the six single-player logs pass; the multiplayer run was invalid (the client joined 3 min late) |
| Editor, first valid pass | **8 passed** | Ayla group with the new boss-roar case, and AylaDodgeMP |
| Packaged, first pass | **7 passed, 1 deferred** | Ayla group; AylaDodgeMP deferred when Ollama reloaded |
| Packaged, AylaDodgeMP | **Pass** | |
| Packaged, lagged (client 120 +/- 30 ms and 5% loss, host 5% loss) | **Pass** | Both players dodged twice, 1.3 s apart; both processes exited by themselves |
| Packaged teleport distance, movement input held (`ayla_dodge_dist.txt`) | **Same with and without the cue** | Ayla +446 / +468 cm, UPA Warden (no cue) +445 / +469 cm. A lagged attempt (`ayla_dodge_dist_host/client.txt`) measured nothing: `gota.Net.Hold away` walks only from AI enemies, so neither player moved. Kept as a record |
| Packaged dodge re-arm (`ayla_dodge_rearm.txt`) | 1.0 s | See Known limits |

What they show:

- **One clip per dodge.** Every dodge played Stand Dodge exactly once on the host and on the client, including consecutive dodges, with lag and loss. The owner showed its own dodge at once and skipped the server's copy. The other player saw it through the replicator. The server rejected no remote dodge. Under lag, a client's dodge reached the server about 150 ms after it played on the client.
- **Not from invulnerability.** Divine Counter, Veiled and the boss's Phase II roar played no cue. Neither did another hero's dodges.
- **Attacks kept.** A dodge during her combo left the combo playing on the frame.
- **Protection unchanged.** Invulnerable 0.05 s and 0.16 s after a dodge, not by 0.5 s, the same for Ayla and UPA Warden. Earthshaker was dodged and perfect-dodge timing passed, in the editor and packaged.
- **Teleport unchanged.** With movement input held, her dodge moved her as far as UPA Warden's, within 1 cm. The cue adds no root motion. A scripted dodge with no movement input barely moves anyone, the same before this change.

### Anti-spam margin widened (`d373488`, 2026-11-28)

The server's check on a remote dodge cue went from 0.9 s to 0.5 s, approved by the author. The Blueprint re-arms 1.0 s after a dodge, so back-to-back dodges now have 0.5 s of jitter margin instead of 0.1 s. The cue's RPC is unreliable and never delivered twice, so the check only stops a client sending cues faster than it can dodge. Package `B:\Unreal\GOTA_Builds\DODGE_d373488`, stamped `d373488`, no tracked changes.

| Run | Result | Notes |
|---|---|---|
| Editor, first pass | **9 passed** | Ayla group, AylaDodgeMP and the new AylaDodgeSpamMP |
| Packaged, first pass | **9 passed** | Same cases |
| Packaged, lagged (client 120 +/- 30 ms and 5% loss, host 5% loss) | **Pass** | Two players, two back-to-back dodges each: 4 cues on the server, one per dodge, none refused, none duplicated |
| Packaged spam case, same lag | **Pass** | The client sent the cue directly at 0, 0.2 and 0.75 s: the server refused the 0.2 s one and showed the other two once each |
| Packaged teleport and invulnerability | **Unchanged** | Ayla +446 / +457 cm, UPA Warden +446 / +465 cm (the second dodge varies with the AI's own movement); invulnerable at +0.05 s and +0.16 s, not at +0.5 s |
| Packaged re-arm | 1.0 s | Unchanged |

The packaging command did not copy `Tools/Tests` into the package, as earlier packages had. The test scripts were copied in after packaging; they are test data, not game code.

Collision was not measured separately. The cue does not touch it: it runs on a cosmetic slot and the Blueprint's teleport is unchanged.

## Known limits

- **Remote combat animation.** Found during this checkpoint: clients saw no player's combat montages, for every hero. Fixed separately in `3c1ec50` (`GOTA_MULTIPLAYER_COMBAT_ANIMATION.md`). Ayla's own clips now show on every client.
- **Her visible hands are 70 to 110 cm from the hidden frame's hands during her own clips.** Nothing is held, so nothing depends on it. A weapon-holding hero would need her retargeted pose instead.
- **Untested combat clips.** Grip and Throw Down, Axe Spin Attack and Double Combo are mapped for an AI-controlled Ayla, with proportional timing (no hit pinning yet).
- **Dodge effects for other players.** The Blueprint's dodge effects (hiding the mesh, its particles and sound) run only where the dodge was called, as before this change. Other players see her Stand Dodge but not those effects.
- **Remote dodge rate.** The server shows a client's dodges at most once per 0.5 s, and the Blueprint re-arms after 1.0 s (measured with `ayla_dodge_rearm.txt`). Only jitter that compresses two back-to-back dodges by more than 0.5 s could hide one from other players. Its own screen and its protection are unaffected. Until `d373488` the check was 0.9 s, leaving 0.1 s.
- **Molten Boulder first-use stall (every hero, pre-existing).** The boss loaded the boulder's effect synchronously on its first launch; a slow load could make the first boulder undodgeable. Fixed separately in `6ad2f15` (`GOTA_BOSS_ATTACK_ASSETS.md`).
- **Engine startup crash, unresolved.** One editor start crashed in a DDC/Zen thread (`InheritedContext.cpp` assertion) under heavy machine load before any map loaded. Not reproduced since; not investigated on a quiet machine.
- **Jump Attack** is missing from the Meshy export.
- **No human has played her.** Feel, readability of her strikes and animation quality need a human eye.
