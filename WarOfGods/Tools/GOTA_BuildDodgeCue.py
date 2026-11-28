"""Dodge presentation (2026-11-27, Docs/GOTA_AYLA_PLAYABLE.md "Dodge"): what a hero's body shows when BP_Player dodges.

1. /Game/Animations/Cosmetic/AM_GOTA_DodgeCue: a 0.6 s cosmetic montage on the combat frame's skeleton, in slot
   GOTACosmetic of its own group GOTACosmeticGroup, so playing it never stops a combat montage (attacks keep their
   hit windows). Its pose on the hidden frame is unused: the frame's anim graph has no node for that slot.
2. BP_Player DodgeToLocation: a call to AGOTAPlayerCharacter::NotifyDodgePerformed right after its DoOnce gate, so the
   cue is triggered by the dodge itself (never by invulnerability). Nothing else in the graph changes.
Ayla's clip set maps the cue to her Stand Dodge (Tools/Ayla/GOTA_BuildAylaAnimSet.py). Idempotent.
Run: UnrealEditor-Cmd <uproject> -run=pythonscript -script=<this> -unattended -nosplash -nullrhi
"""
import unreal

LIB = unreal.GOTAEditorUIBuilderLibrary
EAL = unreal.EditorAssetLibrary


def load(path):
    a = unreal.load_asset(path)
    if not a:
        raise RuntimeError("missing " + path)
    return a


src = load("/Game/Animations/Melee/sword-idle")
combo = load("/Game/Animations/Melee/Montage_SwordCombo")
if src.get_editor_property("skeleton") != combo.get_editor_property("skeleton"):
    raise RuntimeError("sword-idle is not on the combat frame's skeleton")
montage = LIB.build_cosmetic_montage(src, "/Game/Animations/Cosmetic", "AM_GOTA_DodgeCue", "GOTACosmetic", "GOTACosmeticGroup", 0.6, 0.05, 0.15)
if not montage:
    raise RuntimeError("cue montage not built")
unreal.log("DODGECUE montage %s length %.2f" % (montage.get_path_name(), montage.get_play_length()))

bp = load("/Game/Player/BP_Player")
cls = unreal.load_class(None, "/Script/WarOfGods.GOTAPlayerCharacter")
r = LIB.insert_call_after_macro(bp, "DodgeToLocation", "Completed", cls, "NotifyDodgePerformed")
if r < 0:
    raise RuntimeError("hook not inserted (%d)" % r)
EAL.save_asset("/Game/Player/BP_Player", only_if_is_dirty=False)
unreal.log("DODGECUE BP_Player hook %s" % ("inserted" if r == 1 else "already present"))
