"""Divine Combat Pass 1: authors each hero's ability set (all balancing values live here) and the
status overlay materials, then links the sets to the hero definitions.

Values are conservative PROTOTYPE numbers (Docs/GOTA_HERO_ABILITIES.md). Context: Veteran challenger
health 130 (scaled per hero), champion 260; Divine Momentum max 100.

Run: UnrealEditor-Cmd <uproject> -ExecutePythonScript=<this> -unattended -nop4 -nosplash
Report: Saved/GOTA_BuildHeroAbilities.txt
"""
import os

import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
OUT = "/Game/Heroes/Abilities"
MAT = OUT + "/Materials"
log = []

G = "/Game/ParagonGreystone"
GA = G + "/Characters/Heroes/Greystone/Animations/"
GFX = G + "/FX/Particles/Greystone/"
C = "/Game/ParagonCountess"
CA = C + "/Characters/Heroes/Countess/Animations/"
S = "/Game/ParagonSevarog"
SA = S + "/Characters/Heroes/Sevarog/Animations/"

KW = "/Game/ParagonKwang"
KWA = KW + "/Characters/Heroes/Kwang/Animations/"
KWFX = KW + "/FX/Particles/Abilities/"
AU = "/Game/ParagonAurora"
AUA = AU + "/Characters/Heroes/Aurora/Animations/"
AUFX = AU + "/FX/Particles/Abilities/"
GD = "/Game/ParagonGideon"
GDA = GD + "/Characters/Heroes/Gideon/Animations/"
GDFX = GD + "/FX/Particles/Gideon/Abilities/"
STL = "/Game/ParagonSteel"
STLA = STL + "/Characters/Heroes/Steel/Animations/"

K = unreal.GOTAAbilityKind
ST = unreal.GOTAStatus
LOOK = unreal.GOTAAbilityLook

# id, name, short, kind, dict(values)
HEROES = {
    # Card-aligned sets (Docs/GOTA_HERO_ABILITIES_PLAN.md, "Card alignment"). Names and descriptions follow the hero
    # cards (Tools/GOTA_HeroContent.py); mechanics map onto existing kinds. Unimplemented card effects are noted per entry.
    "Drakon": dict(health=1.15, gap=4.0, look=LOOK.TITAN, abilities=[
        # Card: "Burst damage. Ignites enemies." Fire: every enemy the swing lands on is set Burning. The burn's
        # numbers (2 damage per second for 3 s) are the Fire element's, in Project Settings > GOTA Elements.
        dict(id="MoltenStrike", name="Molten Strike", short="Molten Strike", kind=K.MELEE_ARC,
             desc="Burst damage. A heavy molten swing across a wide arc in front of Drakon. Ignites enemies: "
                  "they burn for 2 damage per second for 3 s.",
             damage=22, cooldown=6, cast=0.55, recovery=0.6, range=300, arc=150, element="GOTA.Element.Fire", ignite=True,
             anim=GA + "Ability_Q", cast_fx=None, impact_fx=GFX + "P_Greystone_ClearAPath_Impact", fx_scale=1.0,
             cast_sfx="/Game/ParagonGreystone/Audio/Cues/Greystone_Effort_Ability_Q", kick=1.3,
             ai=dict(priority=1.0, min=0, max=320)),
        # Card: "High movement. Breaks guard." Signature ability. Unblockable (breaks guard).
        dict(id="TitanCharge", name="Titan Charge", short="Titan Charge", kind=K.CHARGE,
             desc="High movement. Drakon charges forward and breaks guard: the first enemy struck cannot block it "
                  "and is knocked back. Sidestep the line to avoid it.",
             damage=14, cooldown=10, cast=0.3, recovery=0.5, range=750, interval=0.45, magnitude=900, blockable=False,
             anim=GA + "Attack_RMB", cast_fx=GFX + "P_Greystone_Trail_OnlyWind", impact_fx=GFX + "P_Greystone_Primary_Impact", fx_scale=1.2,
             cast_sfx="/Game/ParagonGreystone/Audio/Cues/Greystone_Effort_Ability_RMB", kick=1.5,
             ai=dict(priority=1.2, min=380, max=760)),
        # Card: "Area control. Knock back enemies." (replaces the non-card Unbreakable guard)
        dict(id="DragonRoar", name="Dragon Roar", short="Dragon Roar", kind=K.AREA_BURST,
             desc="Area control. Drakon roars: enemies within 4 m are knocked back.",
             damage=6, cooldown=12, cast=0.4, recovery=0.5, radius=400, magnitude=850,
             anim=GA + "Ability_E", cast_fx=GFX + "P_Greystone_Deflect_Looping", impact_fx=GFX + "P_Greystone_LeapAOE_GroundSmash", fx_scale=0.9,
             cast_sfx="/Game/ParagonGreystone/Audio/Cues/Greystone_Effort_Block", kick=1.2,
             ai=dict(priority=1.1, min=0, max=380)),
        # Card: "Ultimate. Massive area damage."
        dict(id="UnchainedFury", name="Unchained Fury", short="Unchained Fury", kind=K.AREA_BURST, ult=True,
             desc="Ultimate. Massive area damage: after a long, visible wind-up Drakon slams the ground, throws back "
                  "everything nearby and sets it burning. Leave the radius or dodge through it.",
             damage=45, cooldown=40, momentum=100, cast=1.0, recovery=1.0, radius=450, magnitude=700, blockable=False, interruptible=False,
             element="GOTA.Element.Fire", ignite=True,  # GAS D: Drakon's fire, everything it lands on burns
             anim=GA + "Ability_Ultimate", cast_fx=GFX + "P_Greystone_Ultimate_Glow_Activate", impact_fx=GFX + "P_Greystone_LeapAOE_GroundSmash", fx_scale=1.3, fx_life=2.0,
             cast_sfx="/Game/ParagonGreystone/Audio/Cues/Greystone_Effort_Ability_Ultimate_Rebirth", kick=2.4,
             ai=dict(priority=2.0, min=0, max=380)),
    ]),
    "Nyx": dict(health=0.85, gap=3.0, look=LOOK.SHADOW, abilities=[
        # Card: "Short-range teleportation." Signature ability.
        dict(id="ShadowStep", cast_sfx="/Game/ParagonCountess/Characters/Heroes/Countess/Sounds/SoundCues/Countess_Effort_Ability_RMB", impact_sfx="/Game/Audio/teleport-sound", name="Shadow Step", short="Shadow Step", kind=K.TELEPORT,
             desc="Short-range teleportation: Nyx blinks behind the enemy (or forward). The destination is checked "
                  "for navmesh, sight and collision.",
             cooldown=7, cast=0.15, recovery=0.25, range=650, interruptible=False,
             anim=CA + "Ability_RMB", rate=1.2, cast_fx=C + "/FX/Particles/Abilities/Blink/FX/P_Countess_TeleportBegin", impact_fx=C + "/FX/Particles/Abilities/Blink/FX/P_Countess_TeleportArrive", fx_scale=1.0, kick=0.0,
             ai=dict(priority=1.0, min=300, max=650)),
        # Card: "Stuns and disrupts." The first two strikes stagger; the last one that lands stuns for 0.8 s (GAS Stunned:
        # hard crowd control, bosses immune, 2 s recovery immunity, so it cannot chain).
        dict(id="MindSpike", cast_sfx="/Game/ParagonCountess/Characters/Heroes/Countess/Sounds/SoundCues/Countess_Effort_Ability_Q", name="Mind Spike", short="Mind Spike", kind=K.MULTI_HIT,
             desc="Stuns and disrupts: three rapid psychic strikes on the target in front of Nyx. The last strike stuns "
                  "for 0.8 s (bosses are immune).",
             damage=9, hits=3, interval=0.22, cooldown=7, cast=0.25, recovery=0.45, range=260, arc=110,
             status=ST.STUNNED, status_duration=0.8,
             anim=CA + "Ability_Q", rate=1.15, impact_fx=C + "/FX/Particles/Abilities/BlinkStrike/FX/P_Countess_BlinkStrike_HitFX", fx_scale=0.8, kick=0.5,
             ai=dict(priority=1.3, min=0, max=280)),
        # Card: "Absorbs damage and negates control."
        dict(id="VoidShield", cast_sfx="/Game/ParagonCountess/Characters/Heroes/Countess/Sounds/SoundCues/Countess_Effort_Ability_E", name="Void Shield", short="Void Shield", kind=K.SELF_GUARD,
             desc="Absorbs damage and negates control: usable even while stunned or frozen, it breaks Nyx free of control "
                  "and slows, wraps her in void for 1.3 s (untargetable, immune to hits), then a 25-point shield holds "
                  "for 4 s.",
             cooldown=14, cast=0.05, recovery=0.0, status=ST.VEILED, status_duration=1.3, interruptible=False,
             bonus_status=ST.SHIELDED, bonus_duration=4.0, bonus_magnitude=25, cleanse=True, break_free=True,
             anim=CA + "Ability_E", rate=1.3, cast_fx=C + "/FX/Particles/Abilities/ShadowClone/FX/p_Countess_ShadowCloneBurst", fx_scale=1.0, kick=0.0,
             ai=dict(priority=1.5, min=0, max=400, max_hp=0.7)),
        # Card: "Steals energy and weakens." Ultimate here. (energy steal not implemented yet: drains health + weakens)
        dict(id="SoulDrain", cast_sfx="/Game/ParagonCountess/Characters/Heroes/Countess/Sounds/SoundCues/Countess_Effort_Ability_Ultimate", name="Soul Drain", short="Soul Drain", kind=K.AURA, ult=True,
             desc="Ultimate. Nyx drains the souls around her: enemies within 4.5 m take damage, are weakened "
                  "(Dread: slower, softer divine abilities) for 4 s, and lose up to 20 Divine Momentum to her.",
             damage=18, cooldown=40, momentum=100, cast=0.6, recovery=0.6, radius=450, status=ST.DREAD, status_duration=4.0, magnitude=0.35,
             momentum_steal=20, blockable=False, interruptible=False,
             anim=CA + "Ability_Ultimate", cast_fx=C + "/FX/Particles/Abilities/Ultimate/FX/p_CountessUlt_CastFX", impact_fx=C + "/FX/Particles/Abilities/Ultimate/FX/p_CountessUlt_SlashFX", fx_scale=0.9, kick=0.9,
             ai=dict(priority=2.0, min=0, max=430)),
    ]),
    "Varoth": dict(health=1.05, gap=4.0, look=LOOK.VOID, abilities=[
        # Card: "Area damage. Launch enemies." Signature ability.
        dict(id="InfernoSlam", cast_sfx="/Game/ParagonSevarog/Characters/Heroes/Sevarog/Sounds/SoundCues/Sevarog_Effort_Ability_Q", impact_sfx="/Game/Audio/ground-smash-explode", name="Inferno Slam", short="Inferno Slam", kind=K.AREA_BURST,
             desc="Area damage. Varoth slams the ground: enemies within 3.5 m are hit and launched away.",
             damage=22, cooldown=8, cast=0.6, recovery=0.6, radius=350, magnitude=650,
             anim=SA + "Swing3_Slow", cast_fx=None, impact_fx=S + "/FX/Particles/Abilities/Subjugate/FX/P_Sevarog_Subjugate_Blast", fx_scale=0.9, kick=1.6,
             ai=dict(priority=1.0, min=0, max=330)),
        # Card: "High-impact rush attack." (replaces the non-card Grasp of the Void pull)
        dict(id="AshenCharge", cast_sfx="/Game/ParagonSevarog/Characters/Heroes/Sevarog/Sounds/SoundCues/Sevarog_Effort_Ability_RMB", name="Ashen Charge", short="Ashen Charge", kind=K.CHARGE,
             desc="High-impact rush: Varoth bursts forward; the first enemy struck is knocked back. Sidestep the line.",
             damage=16, cooldown=11, cast=0.3, recovery=0.5, range=700, interval=0.4, magnitude=950,
             anim=SA + "Speedburst", cast_fx=S + "/FX/Particles/Abilities/SoulSiphon/FX/P_SiphonCasting", impact_fx=S + "/FX/Particles/Abilities/Primary/FX/P_Sevarog_Melee_SucessfulImpact", fx_scale=1.0, kick=1.5,
             ai=dict(priority=1.2, min=400, max=700)),
        # Card: "Burning area. Damage over time." (DoT not implemented yet: one burn tick + Dread)
        dict(id="WorldBurn", cast_sfx="/Game/ParagonSevarog/Characters/Heroes/Sevarog/Sounds/SoundCues/Sevarog_Effort_Ability_E", impact_sfx="/Game/Audio/ground-smash-cast", name="World Burn", short="World Burn", kind=K.AURA,
             desc="Burning area: enemies within 5 m are set burning and gripped by dread for 4 s - 35% slower and "
                  "their divine abilities hit softer. The ground keeps burning for 4 s.",
             damage=5, cooldown=16, cast=0.5, recovery=0.4, radius=500, status=ST.DREAD, status_duration=4.0, magnitude=0.35,
             element="GOTA.Element.Fire", ignite=True, zone_duration=4.0, zone_interval=1.0,  # GAS E: the ground keeps burning
             anim=SA + "Cast", cast_fx=S + "/FX/Particles/Abilities/Subjugate/FX/P_SubjugateSwirls", impact_fx=S + "/FX/Particles/Abilities/Subjugate/FX/P_Sub_Cast", fx_scale=1.2, kick=0.6,
             ai=dict(priority=1.1, min=0, max=480)),
        # Card: "Increased power, defense, and area damage." (defense part: Unbreakable; power/area bonus not implemented yet)
        dict(id="ColossusForm", cast_sfx="/Game/ParagonSevarog/Characters/Heroes/Sevarog/Sounds/SoundCues/Sevarog_Effort_Ability_Ultimate", name="Colossus Form", short="Colossus Form", kind=K.SELF_GUARD, ult=True,
             desc="Ultimate. Varoth becomes the colossus for 6 s: half of all damage is shrugged off, he cannot "
                  "be staggered, and his divine abilities hit 25% harder.",
             cooldown=40, momentum=100, cast=0.4, recovery=0.3, status=ST.UNBREAKABLE, status_duration=6.0, magnitude=0.5, interruptible=False,
             bonus_status=ST.EMPOWERED, bonus_duration=6.0, bonus_magnitude=0.25,
             anim=SA + "Subjugation", cast_fx=S + "/FX/Particles/Abilities/Ultimate/FX/P_UltActivate", fx_scale=1.4, fx_life=6.0, kick=1.0,
             ai=dict(priority=2.0, min=0, max=500, max_hp=0.8)),
    ]),
    # Signature-ability milestone (Docs/GOTA_HERO_ABILITIES_PLAN.md): one card ability per new god, slot 0.
    "Zephyr": dict(health=0.95, gap=3.5, look=LOOK.SHADOW, abilities=[
        dict(id="GaleRush", cast_sfx="/Game/ParagonKwang/Characters/Heroes/Kwang/Sounds/SoundCues/Kwang_Effort_Ability_RMB", name="Gale Rush", short="Gale Rush", kind=K.CHARGE,
             desc="High-speed dash attack. Zephyr rides the storm straight at the enemy; the first one struck is "
                  "knocked away and shocked (takes 20% more damage for 3 s). Sidestep the line to avoid it.",
             damage=16, cooldown=8, cast=0.15, recovery=0.35, range=700, interval=0.3, magnitude=750,
             element="GOTA.Element.Lightning", ignite=True,
             anim=KWA + "Ability_RMB", cast_fx=KWFX + "Ultimate/FX/P_KwangAfterImage",
             impact_fx=KWFX + "Primary/FX/P_Kwang_Primary_Impact", fx_scale=1.0, kick=1.2,
             ai=dict(priority=1.2, min=350, max=700)),
    ]),
    "Lysara": dict(health=1.0, gap=3.5, look=LOOK.VOID, abilities=[
        dict(id="GravityWell", cast_sfx="/Game/ParagonAurora/Audio/Cues/Aurora_Effort_Ability_E", name="Gravity Well", short="Gravity Well", kind=K.PULL,
             desc="Lysara bends gravity around a visible enemy and drags them to her through the cold of the void, "
                  "staggering and chilling them. Needs line of sight; breaking sight or leaving range during the cast "
                  "makes it fizzle.",
             damage=10, cooldown=12, cast=0.5, recovery=0.4, range=850, magnitude=1600,
             element="GOTA.Element.Frost", ignite=True,
             anim=AUA + "Ability_R_InPlace", cast_fx=AUFX + "Ultimate/FX/P_Aurora_Ultimate_Warmup",
             impact_fx=AUFX + "Freeze/FX/P_Aurora_Freeze_Whrilwind", fx_scale=1.0, kick=0.8,
             ai=dict(priority=1.3, min=380, max=840)),
    ]),
    "Kairos": dict(health=1.0, gap=3.5, look=LOOK.VOID, abilities=[
        dict(id="TimeLash", cast_sfx="/Game/ParagonGideon/Audio/Cues/Gideon_Effort_Ability_E", name="Time Lash", short="Time Lash", kind=K.AURA,
             desc="Area control. Kairos lashes time around him: enemies within 4.5 m take light damage and are "
                  "Slowed (40% movement speed) for 3 seconds. Their attacks and abilities are unaffected.",
             damage=6, cooldown=12, cast=0.5, recovery=0.4, radius=450, status=ST.SLOWED, status_duration=3.0,
             magnitude=0.4, anim=GDA + "Burden", cast_fx=GDFX + "Portal/FX/P_Portal_Cast",
             impact_fx=GDFX + "Portal/FX/P_Portal_Entrance", fx_scale=1.2, kick=0.6,
             ai=dict(priority=1.2, min=0, max=430)),
    ]),
    # Gravity Slam: close-range, telegraphed area crush (not a second pull). Steel's GroundSmash_End lands at 0.16 s;
    # played at 0.229x the slam lands exactly at the end of the 0.7 s wind-up (the server's damage moment).
    "Orion": dict(health=1.1, gap=3.5, look=LOOK.TITAN, abilities=[
        dict(id="GravitySlam", cast_sfx="/Game/ParagonSteel/Audio/Cues/Steel_Effort_Ability_Q_Charge", impact_sfx="/Game/Audio/ground-smash-explode", name="Gravity Slam", short="Gravity Slam", kind=K.AREA_BURST,
             desc="Orion charges gravity overhead, then crushes the ground around him: everything within 3.3 m is "
                  "staggered. Clearly telegraphed and unblockable - get out of range or dodge through the impact.",
             damage=20, cooldown=10, cast=0.7, recovery=0.6, radius=330, magnitude=0, blockable=False,
             interruptible=True, anim=STLA + "Steel_Ability_GroundSmash_End", rate=0.229,
             cast_fx=STL + "/FX/Particles/Steel/Abilities/Melee/FX/P_Steel_Melee_Charge_A",
             impact_fx=STL + "/FX/Particles/Steel/Abilities/Ultimate/FX/P_Steel_Ultimate_Impact", fx_scale=0.8, kick=1.8,
             ai=dict(priority=1.3, min=0, max=300)),
    ]),
    # Ayla, Checkpoint 3 (Docs/GOTA_AYLA_ABILITIES_PROPOSAL.md, author-approved 2026-11-28). Her resource is iron
    # fragments (cap 6, UGOTAIronFragmentComponent); Iron Sense is passive and needs no slot. Abilities are added one
    # checkpoint at a time: E Thousand Blades, R Living Arsenal, C Cybernetic Overdrive, V Iron Dominion (ultimate).
    # Health stays 1.0 until the integration checkpoint (the proposal's 0.95 is provisional).
    # The fragment mesh and material are TEMPORARY engine stand-ins until final art.
    "Ayla": dict(health=1.0, gap=3.5, look=LOOK.TITAN, iron_fragments=6,
                 iron_mesh="/Engine/BasicShapes/Cone.Cone", iron_material="/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial",
                 abilities=[
        # Checkpoint 3.2. Card: "Control metal fragments." Spends ALL fragments (at least 2). Not guarding: Volley, one
        # 5-damage blockable, dodgeable, non-staggering projectile per fragment, 0.08 s apart, at the target in a 40 deg
        # cone within 12 m (an exposed one first; none: straight ahead); cast 0.2 s interruptible, recovery 0.3 s,
        # cooldown 6 s. Guarding (the server's own block state): Perimeter, a 120 cm ring for 5 s that intercepts one
        # hostile delivery projectile per fragment, plus Shielded 6 per fragment; cast 0.1 s, not interruptible,
        # cooldown 10 s (shared slot). Provisional numbers. FX are TEMPORARY stand-ins from the Paragon packs.
        dict(id="ThousandBlades", name="Thousand Blades", short="Thousand Blades", kind=K.IRON_BLADES,
             desc="Control metal fragments. Spends every fragment: fire them at the target, or, while guarding, lock them into a ring that intercepts projectiles.",
             damage=5, cooldown=6, cast=0.2, recovery=0.3, range=1200, arc=40, interval=0.08, hit_response="None",
             fragments_min=2, projectile_speed=2400, projectile_radius=20,
             guard_cast=0.1, guard_cooldown=10, guard_duration=5, guard_radius=120, guard_shield=6,
             anim="/Game/Characters/Ayla/Animations/AS_Ayla_mage_soell_cast_4", rate=1.6,
             projectile_fx=GDFX + "Primary/FX/P_Gideon_Primary_Projectile",
             impact_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/p_Countess_BladeSiphon_HitFX",
             guard_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/P_Countess_BladeSiphon_RingFX", fx_scale=0.6, kick=0.2,
             ai=dict(priority=1.0, min=200, max=1100)),
        # Checkpoint 3.3. Card: "Shape metal weapons and defenses." The server picks the form: guarding -> Shield
        # (2 fragments: Fortified 0.25 for 4 s, and each plain block of a hostile Blueprint melee hit reflects 50% of its real
        # damage, reported by BPC_DamageSystem before the block cancels it, at most once per attacker per 0.5 s; never parries,
        # abilities, projectiles or reflections). Otherwise by the target's distance, hysteresis 30 cm at 3 m:
        # Striker within 3 m (3 fragments, three strikes 0.2 s apart, 7 each, 110 deg, the last staggers), Spear at
        # 3-6 m (3 fragments, a 600 x 60 cm line, 18, knockback 400, pierces an exposed target's block). No valid target:
        # refused, nothing spent, no cooldown. Cooldown 5 s shared. Provisional numbers; FX are TEMPORARY stand-ins.
        dict(id="LivingArsenal", name="Living Arsenal", short="Living Arsenal", kind=K.IRON_ARSENAL,
             desc="Shape metal weapons and defenses: a striker up close, a spear at range, a shield while guarding.",
             damage=0, cooldown=5, cast=0.15, recovery=0.4, range=600, hit_response="Stagger", fragments_min=2,
             form_switch=300, form_hysteresis=30,
             near=dict(damage=7, cast=0.15, recovery=0.4, range=300, arc=110, hits=3, interval=0.2, fragments=3, early_response="None",
                       anim="/Game/Characters/Ayla/Animations/InPlace/AS_Ayla_Triple_Combo_Attack_InPlace", rate=1.3),
             far=dict(damage=18, cast=0.35, recovery=0.45, range=600, width=60, hits=1, knockback=400, fragments=3,
                      anim="/Game/Characters/Ayla/Animations/AS_Ayla_Grip_and_Throw_Down", rate=1.4),
             guard_cast=0.1, guard_recovery=0.1, guard_duration=4, guard_fragments=2,
             guard_status=ST.FORTIFIED, guard_status_magnitude=0.25, guard_reflect=0.5,
             impact_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/p_Countess_BladeSiphon_HitFX",
             guard_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/P_Countess_BladeSiphon_RingFX", fx_scale=0.8, kick=0.5,
             ai=dict(priority=1.1, min=0, max=600)),
        # Checkpoint 3.4. Card: "Increase speed, strength and reflexes." Self, cast 0.15 s while moving (nothing rooted,
        # no body clip, not interruptible). Costs 15% of her current health (shield excluded, never below 1), taken
        # through her own damage system as a final cost. For 6 s: Hasted 0.25, Empowered 0.20 (ability damage) and
        # fragment regeneration twice as fast. Then Burnout, always, 3 s: Slowed 0.30, Vulnerable 0.10, no regeneration.
        # Cooldown 20 s from Burnout's end. The projectile perfect-dodge window is NOT changed (author, 2026-11-28).
        # Provisional numbers; the cast FX is a TEMPORARY Paragon stand-in (no power-up clip yet).
        dict(id="CyberneticOverdrive", name="Cybernetic Overdrive", short="Overdrive", kind=K.OVERDRIVE,
             desc="Increase speed, strength and reflexes for 6 s at the cost of 15% of her health. Burnout follows: slowed and vulnerable for 3 s.",
             damage=0, cooldown=20, cast=0.15, recovery=0.0, interruptible=False,
             status=ST.HASTED, status_duration=6.0, magnitude=0.25,
             bonus_status=ST.EMPOWERED, bonus_duration=6.0, bonus_magnitude=0.20,
             health_cost=0.15, regen_scale=2.0,
             burnout=3.0, burnout_status=ST.SLOWED, burnout_magnitude=0.30, burnout_bonus_status=ST.VULNERABLE, burnout_bonus_magnitude=0.10,
             cast_fx=GFX + "P_Greystone_Ultimate_Glow_Activate", fx_scale=0.7, fx_life=1.5, kick=0.0,
             ai=dict(priority=0.8, min=0, max=900, max_hp=1.0)),
        # Checkpoint 3.5. Card: "Control all metal in the arena." Ultimate (V): 100 Divine Momentum, cooldown 45 s, cast
        # 0.6 s not interruptible. A stationary dome of 7 m where she casts it: harmless for 0.8 s (the telegraph: leave it
        # now), then 6 s active. Enemies inside: Slowed 0.30 and exposed (Vulnerable, Iron Sense's 0.15) for as long as
        # they stay, and a 6-damage fragment strike every second (blockable, no stagger); bosses: slow 0.15 (their slow
        # immunity still decides), strikes 3, exposure 0.08. Hostile delivery projectiles entering it are destroyed; boss
        # melee, slams, charges, grabs and hazards are never touched. Inside it Ayla is refilled to 6 every second,
        # Thousand Blades and Living Arsenal cost nothing, and Living Arsenal's cooldown halves.
        # Provisional numbers. TEMPORARY stand-ins: the cast clip mage_soell_cast_3 (a two-arm raise is needed), the
        # Countess Blade Siphon effects, the engine sphere shell with M_GOTA_TEMP_IronDominionShell, and the fragment cones.
        dict(id="IronDominion", name="Iron Dominion", short="Iron Dominion", kind=K.IRON_DOMINION, ult=True,
             desc="Ultimate. Control all metal around her: a 7 m dome arms after 0.8 s and holds for 6 s. Enemies inside are slowed, "
                  "exposed and struck by fragments every second (blockable); their projectiles entering it are torn apart. "
                  "Inside it her fragments refill every second, Thousand Blades and Living Arsenal cost nothing and Living Arsenal's cooldown halves.",
             damage=6, cooldown=45, momentum=100, cast=0.6, recovery=0.4, radius=700, interruptible=False, hit_response="None",
             status=ST.SLOWED, status_duration=6.0, magnitude=0.30,
             bonus_status=ST.VULNERABLE, bonus_duration=6.0, bonus_magnitude=0.15,
             zone_duration=6.0, zone_interval=1.0, zone_arm=0.8, boss_scale=0.5, captures=True, arsenal_cd_scale=0.5,
             shell_mesh="/Engine/BasicShapes/Sphere.Sphere", shell_material=MAT + "/M_GOTA_TEMP_IronDominionShell",
             anim="/Game/Characters/Ayla/Animations/AS_Ayla_mage_soell_cast_3", rate=1.0,
             cast_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/P_Countess_BladeSiphon_RingFX",
             impact_fx=C + "/FX/Particles/Abilities/BladeSiphon/FX/p_Countess_BladeSiphon_HitFX", fx_scale=0.8, fx_life=1.5, kick=0.8,
             ai=dict(priority=1.6, min=0, max=600)),
    ]),
}


def P(*a):
    line = " ".join(str(x) for x in a)
    log.append(line)
    unreal.log("GOTA_HeroAbilities: " + line)


def find_asset(path_hint, cls_name):
    """Exact path if it exists, else search the pack by asset name (folder layouts differ per pack)."""
    if not path_hint:
        return None
    if EAL.does_asset_exist(path_hint):
        return unreal.load_asset(path_hint)
    name = path_hint.split("/")[-1]
    root = "/".join(path_hint.split("/")[:3])
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    for a in ar.get_assets_by_path(root, recursive=True):
        if str(a.asset_name) == name:
            return unreal.load_asset(str(a.package_name))
    P("  MISSING", cls_name, path_hint)
    return None


def overlay_material(name, color, strength):
    path = MAT + "/" + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MAT, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("used_with_skeletal_mesh", True)
    fres = MEL.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, 0)
    fres.set_editor_property("exponent", 2.2)
    col = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, -200)
    col.set_editor_property("constant", unreal.LinearColor(color[0] * strength, color[1] * strength, color[2] * strength, 1))
    mul = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -100)
    MEL.connect_material_expressions(col, "", mul, "A")
    MEL.connect_material_expressions(fres, "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    op = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 150)
    k = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -600, 250)
    k.set_editor_property("r", 0.85)
    MEL.connect_material_expressions(fres, "", op, "A")
    MEL.connect_material_expressions(k, "", op, "B")
    MEL.connect_material_property(op, "", unreal.MaterialProperty.MP_OPACITY)
    MEL.recompile_material(mat)
    EAL.save_asset(path)
    P("overlay", name)


def shell_material(path):
    """A see-through steel shell for a dome (TEMPORARY stand-in): unlit, translucent, two-sided, bright at its rim.
    Made once; an existing one is kept (the ability set references it)."""
    if EAL.does_asset_exist(path):
        return EAL.load_asset(path)
    folder, name = path.rsplit("/", 1)
    EAL.make_directory(folder)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    fres = MEL.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, 0)
    fres.set_editor_property("exponent", 3.0)
    fres.set_editor_property("base_reflect_fraction", 0.04)
    col = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, -200)
    col.set_editor_property("constant", unreal.LinearColor(0.55 * 3.0, 0.72 * 3.0, 1.0 * 3.0, 1))
    mul = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -100)
    MEL.connect_material_expressions(col, "", mul, "A")
    MEL.connect_material_expressions(fres, "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    op = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 150)
    k = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -600, 250)
    k.set_editor_property("r", 0.45)
    MEL.connect_material_expressions(fres, "", op, "A")
    MEL.connect_material_expressions(k, "", op, "B")
    MEL.connect_material_property(op, "", unreal.MaterialProperty.MP_OPACITY)
    MEL.recompile_material(mat)
    EAL.save_asset(path)
    P("shell material", path)
    return mat


def build_set(hero, cfg):
    name = "DA_AbilitySet_" + hero
    path = OUT + "/" + name
    # Update in place: DA_Hero_<Hero> references the set, so deleting it fails and create_asset returns None.
    da = EAL.load_asset(path) if EAL.does_asset_exist(path) else None
    if not da:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.GOTAAbilitySet)
        da = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, OUT, unreal.GOTAAbilitySet, factory)
    defs = []
    for a in cfg["abilities"]:
        d = unreal.GOTAAbilityDef()
        d.set_editor_property("ability_id", a["id"])
        d.set_editor_property("display_name", unreal.Text(a["name"]))
        d.set_editor_property("short_label", unreal.Text(a["short"]))
        d.set_editor_property("description", unreal.Text(a["desc"]))
        d.set_editor_property("kind", a["kind"])
        d.set_editor_property("ultimate", bool(a.get("ult", False)))
        d.set_editor_property("damage", float(a.get("damage", 0)))
        d.set_editor_property("cooldown", float(a["cooldown"]))
        d.set_editor_property("momentum_cost", float(a.get("momentum", 0)))
        d.set_editor_property("cast_time", float(a["cast"]))
        d.set_editor_property("recovery_time", float(a["recovery"]))
        d.set_editor_property("range", float(a.get("range", 300)))
        d.set_editor_property("radius", float(a.get("radius", 0)))
        d.set_editor_property("arc_degrees", float(a.get("arc", 120)))
        d.set_editor_property("hit_count", int(a.get("hits", 1)))
        d.set_editor_property("hit_interval", float(a.get("interval", 0.15)))
        d.set_editor_property("status", a.get("status", ST.NONE))
        d.set_editor_property("status_duration", float(a.get("status_duration", 0)))
        d.set_editor_property("magnitude", float(a.get("magnitude", 0)))
        d.set_editor_property("can_be_blocked", bool(a.get("blockable", True)))
        d.set_editor_property("interruptible", bool(a.get("interruptible", True)))
        if a.get("element"):
            tag = unreal.GameplayTag()
            tag.import_text('(TagName="%s")' % a["element"])
            d.set_editor_property("element", tag)
            if a["element"] not in d.get_editor_property("element").export_text():
                raise RuntimeError("element tag %s did not import" % a["element"])
        d.set_editor_property("inflicts_element_status", bool(a.get("ignite", False)))
        # GAS milestone D extensions (defaults change nothing)
        d.set_editor_property("bonus_status", a.get("bonus_status", ST.NONE))
        d.set_editor_property("bonus_status_duration", float(a.get("bonus_duration", 0)))
        d.set_editor_property("bonus_magnitude", float(a.get("bonus_magnitude", 0)))
        d.set_editor_property("cleanses_control", bool(a.get("cleanse", False)))
        d.set_editor_property("usable_while_incapacitated", bool(a.get("break_free", False)))
        d.set_editor_property("momentum_steal", float(a.get("momentum_steal", 0)))
        d.set_editor_property("zone_duration", float(a.get("zone_duration", 0)))
        d.set_editor_property("zone_interval", float(a.get("zone_interval", 1.0)))
        d.set_editor_property("look", cfg["look"])
        d.set_editor_property("impact_kick", float(a.get("kick", 1.0)))
        d.set_editor_property("anim_play_rate", float(a.get("rate", 1.0)))
        d.set_editor_property("fx_scale", float(a.get("fx_scale", 1.0)))
        d.set_editor_property("fx_lifetime", float(a.get("fx_life", 1.5)))
        anim = find_asset(a.get("anim"), "anim")
        if anim:
            d.set_editor_property("animation", anim)
            # Fit the hero animation into the ability window (cast + recovery; the server blends it out at the
            # end). Explicit "rate" in the table wins; otherwise speed up long sequences, never slow them down.
            if "rate" not in a or a.get("auto_rate"):
                window = float(a["cast"]) + float(a["recovery"]) + float(a.get("hits", 1) - 1) * float(a.get("interval", 0.15))
                rate = min(max(anim.get_play_length() / max(window, 0.2), 1.0), 2.2)
                d.set_editor_property("anim_play_rate", rate)
        # Ayla, Checkpoint 3: iron fragments and guard forms (unused by every other kind).
        d.set_editor_property("fragment_cost_min", int(a.get("fragments_min", 0)))
        d.set_editor_property("projectile_speed", float(a.get("projectile_speed", 2400)))
        d.set_editor_property("projectile_radius", float(a.get("projectile_radius", 20)))
        d.set_editor_property("guard_cast_time", float(a.get("guard_cast", 0.1)))
        d.set_editor_property("guard_cooldown", float(a.get("guard_cooldown", 0)))
        d.set_editor_property("guard_duration", float(a.get("guard_duration", 5)))
        d.set_editor_property("guard_radius", float(a.get("guard_radius", 120)))
        d.set_editor_property("guard_shield_per_fragment", float(a.get("guard_shield", 0)))
        if a.get("hit_response"):
            d.set_editor_property("hit_response", a["hit_response"])
        d.set_editor_property("guard_recovery_time", float(a.get("guard_recovery", 0)))
        d.set_editor_property("guard_fragment_cost", int(a.get("guard_fragments", 0)))
        d.set_editor_property("guard_status", a.get("guard_status", ST.NONE))
        d.set_editor_property("guard_status_magnitude", float(a.get("guard_status_magnitude", 0)))
        d.set_editor_property("guard_reflect_fraction", float(a.get("guard_reflect", 0)))
        d.set_editor_property("form_switch_distance", float(a.get("form_switch", 300)))
        d.set_editor_property("form_hysteresis", float(a.get("form_hysteresis", 30)))
        d.set_editor_property("health_cost_fraction", float(a.get("health_cost", 0)))
        d.set_editor_property("fragment_regen_scale", float(a.get("regen_scale", 1.0)))
        d.set_editor_property("burnout_duration", float(a.get("burnout", 0)))
        d.set_editor_property("burnout_status", a.get("burnout_status", ST.NONE))
        d.set_editor_property("burnout_magnitude", float(a.get("burnout_magnitude", 0)))
        d.set_editor_property("burnout_bonus_status", a.get("burnout_bonus_status", ST.NONE))
        d.set_editor_property("burnout_bonus_magnitude", float(a.get("burnout_bonus_magnitude", 0)))
        d.set_editor_property("zone_arm_delay", float(a.get("zone_arm", 0)))
        d.set_editor_property("boss_effect_scale", float(a.get("boss_scale", 1.0)))
        d.set_editor_property("captures_projectiles", bool(a.get("captures", False)))
        d.set_editor_property("arsenal_cooldown_scale", float(a.get("arsenal_cd_scale", 1.0)))
        if a.get("shell_mesh"):
            shell_mesh = EAL.load_asset(a["shell_mesh"])
            shell_mat = shell_material(a["shell_material"]) if a.get("shell_material") else None
            if not shell_mesh or (a.get("shell_material") and not shell_mat):
                raise RuntimeError("dome shell missing: %s %s" % (a["shell_mesh"], a.get("shell_material")))
            d.set_editor_property("zone_shell_mesh", shell_mesh)
            if shell_mat:
                d.set_editor_property("zone_shell_material", shell_mat)
        for key, prop in (("near", "near_form"), ("far", "far_form")):
            fd = a.get(key)
            if not fd:
                continue
            form = unreal.GOTAAbilityForm()
            form.set_editor_property("damage", float(fd.get("damage", 0)))
            form.set_editor_property("cast_time", float(fd["cast"]))
            form.set_editor_property("recovery_time", float(fd["recovery"]))
            form.set_editor_property("range", float(fd.get("range", 300)))
            form.set_editor_property("width", float(fd.get("width", 0)))
            form.set_editor_property("arc_degrees", float(fd.get("arc", 110)))
            form.set_editor_property("hit_count", int(fd.get("hits", 1)))
            form.set_editor_property("hit_interval", float(fd.get("interval", 0.2)))
            form.set_editor_property("magnitude", float(fd.get("knockback", 0)))
            form.set_editor_property("fragment_cost", int(fd.get("fragments", 0)))
            form.set_editor_property("early_hit_response", fd.get("early_response", "None"))
            form.set_editor_property("anim_play_rate", float(fd.get("rate", 1.0)))
            fanim = find_asset(fd.get("anim"), "anim")
            if fanim:
                form.set_editor_property("animation", fanim)
            d.set_editor_property(prop, form)
            P("   ", a["id"], key, "anim=%s" % bool(fanim))
        for key, prop, cls in (("cast_fx", "cast_fx", "fx"), ("impact_fx", "impact_fx", "fx"), ("cast_sfx", "cast_sound", "sound"), ("impact_sfx", "impact_sound", "sound"),
                               ("projectile_fx", "projectile_fx", "fx"), ("guard_fx", "guard_fx", "fx")):
            asset = find_asset(a.get(key), cls)
            if asset:
                ok_type = isinstance(asset, unreal.ParticleSystem) if cls == "fx" else isinstance(asset, unreal.SoundBase)
                if ok_type:
                    d.set_editor_property(prop, asset)
                else:
                    P("  wrong type for", prop, asset.get_class().get_name())
        ai = a.get("ai", {})
        d.set_editor_property("ai_priority", float(ai.get("priority", 1.0)))
        d.set_editor_property("ai_min_distance", float(ai.get("min", 0)))
        d.set_editor_property("ai_max_distance", float(ai.get("max", 400)))
        d.set_editor_property("ai_max_own_health_fraction", float(ai.get("max_hp", 1.0)))
        defs.append(d)
        P(" ", hero, a["id"], "anim=%s castfx=%s impactfx=%s element=%s ignite=%s" % (bool(anim), bool(d.get_editor_property("cast_fx")),
          bool(d.get_editor_property("impact_fx")), d.get_editor_property("element").export_text(), d.get_editor_property("inflicts_element_status")))
    da.set_editor_property("abilities", defs)
    da.set_editor_property("max_health_scale", float(cfg["health"]))
    da.set_editor_property("ai_global_gap", float(cfg["gap"]))
    da.set_editor_property("max_iron_fragments", int(cfg.get("iron_fragments", 0)))
    if cfg.get("iron_fragments"):
        mesh, mat = EAL.load_asset(cfg["iron_mesh"]), EAL.load_asset(cfg["iron_material"])
        if not mesh or not mat:
            raise RuntimeError("iron fragment mesh/material missing: %s %s" % (cfg["iron_mesh"], cfg["iron_material"]))
        da.set_editor_property("iron_fragment_mesh", mesh)
        da.set_editor_property("iron_fragment_material", mat)
    # A running game/editor holding the package makes the save fail silently: report it.
    if not EAL.save_asset(path, only_if_is_dirty=False):
        raise RuntimeError("could not save %s (is a game or editor holding it open?)" % path)
    hero_def = EAL.load_asset("/Game/Heroes/Data/DA_Hero_" + hero)
    hero_def.set_editor_property("ability_set", da)
    EAL.save_asset("/Game/Heroes/Data/DA_Hero_" + hero, only_if_is_dirty=False)
    P(hero, "set saved with", len(defs), "abilities; linked to DA_Hero_" + hero)


if not EAL.does_asset_exist(MAT + "/M_GOTA_Overlay_Slowed"):
    EAL.make_directory(MAT)
    overlay_material("M_GOTA_Overlay_Slowed", (0.25, 0.55, 1.0), 4.0)  # time-blue, Kairos' Time Lash
# GOTA_HEROES=Zephyr builds only those sets (and leaves the status overlay materials alone).
ONLY = [h.strip() for h in os.environ.get("GOTA_HEROES", "").split(",") if h.strip()]
EAL.make_directory(MAT)
if not ONLY:
    overlay_material("M_GOTA_Overlay_Unbreakable", (1.0, 0.72, 0.25), 6.0)
    overlay_material("M_GOTA_Overlay_Veiled", (0.35, 0.08, 0.55), 4.0)
    overlay_material("M_GOTA_Overlay_Dread", (0.25, 1.0, 0.35), 4.0)
for hero, cfg in HEROES.items():
    if ONLY and hero not in ONLY:
        continue
    try:
        build_set(hero, cfg)
    except Exception as e:
        P(hero, "FAIL", e)
open(os.path.join(unreal.Paths.project_saved_dir(), "GOTA_BuildHeroAbilities.txt"), "w").write("\n".join(log))
