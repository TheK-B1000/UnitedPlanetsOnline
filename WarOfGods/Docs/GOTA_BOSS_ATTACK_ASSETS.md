# Boss attack assets: no loading at the release (2026-11-26)

**Defect (every hero, pre-existing).** The first Molten Boulder of a fight could land before anyone could dodge it. The Quarry Behemoth preloaded its animations, impact effects and sounds, but not the effect the boulder flies with. That effect loaded synchronously in the frame the boulder was released. The load usually took about 12 ms, but once took about 410 ms in a package (`AYLA_CP2_7e55756`, Ayla perfect dodge). The boulder then crossed its whole 572-unit flight in that single frame and hit before the scripted dodge.

**Assets that loaded synchronously during the fight** (packaged streaming log, `LogStreaming Verbose`, first boulder):

| When | Package | What it is |
|---|---|---|
| Release frame | `/Game/ParagonRampage/FX/Particles/Abilities/RipNToss/FX/P_Rampage_Rock_Flying` | The boulder's flying effect (the attack's `PowerFX`). **The stall** |
| Next frame | `/Game/AOE/Decals/Decal_AOE` | The ground warning mark |
| On the hit | `/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Fire/P_Fire_Small` | The Fire element's burn effect |
| After a perfect dodge | `/Game/Audio/UI/S_GOTA_UI_Confirm` | A UI feedback sound (not a boss asset; left as it is) |

Clients have the same problem: the projectile's effect reaches them as a replicated asset reference, which loads when it arrives.

## Fix (`6ad2f15`, `UGOTABossComponent`)

- **Load in the background when the boss is set up.** When the boss is set up (`ApplyBody`, on the server and on every client), it requests every asset an attack shows at its release, asynchronously:
  - projectile and zone effects;
  - impact effects;
  - the attack element's status effect;
  - the delivery's ground mark and flames (`AGOTAEffectDelivery::AddPresentationAssets`).

  The streamable handle is held for the whole encounter, so nothing unloads between throws.
- **No attack before its assets are ready.** The server's `ChooseAttack` (forced test attacks included) starts no attack until the load completes. An attack is therefore never shortened or cut: telegraph, wind-up, hit window and dodge opportunity run as before. The release uses `Get()` only and never loads anything; a missing effect there logs a warning and is drawn without it.
- **Failures never stall the boss.** If a warning-critical asset (the projectile or zone effect, the ground mark) fails to load, that attack is removed with an error, and the boss still uses the others. A missing cosmetic asset (the impact effect) only logs a warning. A 10 s limit ends any wait.
- **Unchanged:** speed, damage, cooldowns, phases, hit windows, the perfect-dodge window and authority. Removing the boss (death, match end) cancels a pending load.
- **Test hooks:**
  - `gota.Boss.ReloadAttackAssets [hold seconds]` loads the assets again and holds readiness back, as a slow disk would.
  - Boss test commands now prefer a living boss.

## Verification

Every timing-sensitive run was behind the resource gate, on a quiet machine.

| Check | Editor | Packaged (`BOSSFIX_6ad2f15`) |
|---|---|---|
| Boss-related groups: EnemyPower, Boss, Burning, Control, Ayla, BossColdMP | EnemyPower, Boss, Ayla: 12 passed. BossColdMP passed after its setup fix: the first run had the host spectating, so the client left before the throw | **24/24 first pass** |
| Cold load: readiness held 2 s, boulder forced at once | Boss waits ("holds its attack"), then attack start → release **0.967 s**, the same as a normal throw | Pass |
| Boss killed while his assets load | Nothing released, no crash | Pass |
| Fresh-process first boulder: synchronous loads between attack start and release | Checked by the suite (`NO_RELEASE_LOAD`) | Pass. Streaming log: no boss asset loads during the fight; the perfect-dodge UI sound is the only load |
| Re-entry: boss defeated, GC, a fresh boss in a live Horde match | First throw 0.948 s | No synchronous load at all |
| Remote defender, cold first boulder (Duel `?Defender=Remote`) | Pass: client assets ready, warning lanes drawn, first boulder perfect-dodged | Pass. At **120 ± 30 ms and 5% loss**: held 2.0 s, then a full attack, perfect-dodged; all 3 throws dodged and all 3 lanes drawn on the client |

On a fresh boss the assets were ready 0.3–2.4 s after it spawned (the editor is slowest), before its intro ended.

**Not covered.** The Duel boss match ends after one round, so "match reset" was tested as re-entry in a live Horde match. A slow disk is simulated with the hold; it was not reproduced on real hardware. The remaining first-use UI sound load is outside the boss.
