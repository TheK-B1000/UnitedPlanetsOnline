"""Read-only: the motion profile of Ayla's Stand Dodge, to time its shortened cosmetic version against the gameplay dodge.

For each frame: pelvis and head position in component space relative to the first frame, and the head's distance from
its start (how far she has evaded). Report: Saved/GOTA_AylaDodgeProfile.json and a table in the log.
Run: UnrealEditor-Cmd <uproject> -run=pythonscript -script=<this> -unattended -nosplash -nullrhi
"""
import json
import math
import os

import unreal

SEQ = "/Game/Characters/Ayla/Animations/AS_Ayla_Stand_Dodge"
seq = unreal.EditorAssetLibrary.load_asset(SEQ)
skel = seq.get_editor_property("skeleton")
names = [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(unreal.AnimPoseExtensions.get_reference_pose(skel))]
head = next((n for n in names if n.lower() in ("head", "neck_01", "neck")), names[-1])
opts = unreal.AnimPoseEvaluationOptions()
n = unreal.AnimationLibrary.get_num_frames(seq)
length = seq.get_play_length()
rows = []
base = None
for f in range(n + 1):
    t = min(length, f * length / max(1, n))
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq, t, opts)
    p = unreal.AnimPoseExtensions.get_bone_pose(pose, "pelvis", unreal.AnimPoseSpaces.WORLD).translation
    h = unreal.AnimPoseExtensions.get_bone_pose(pose, head, unreal.AnimPoseSpaces.WORLD).translation
    if base is None:
        base = (p, h)
    rows.append({"t": round(t, 3),
                 "pelvis": [round(p.x - base[0].x, 1), round(p.y - base[0].y, 1), round(p.z - base[0].z, 1)],
                 "head": [round(h.x - base[1].x, 1), round(h.y - base[1].y, 1), round(h.z - base[1].z, 1)],
                 "head_dist": round(math.sqrt((h.x - base[1].x) ** 2 + (h.y - base[1].y) ** 2 + (h.z - base[1].z) ** 2), 1)})
out = os.path.join(unreal.Paths.project_saved_dir(), "GOTA_AylaDodgeProfile.json")
with open(out, "w", encoding="utf-8") as fh:
    json.dump({"bones": names, "head_bone": head, "length": length, "frames": rows}, fh, indent=1)
unreal.log("DODGEPROFILE %s length %.2fs, %d frames, head bone %s" % (seq.get_name(), length, n, head))
for r in rows:
    unreal.log("DODGEPROFILE t=%.3f pelvis=%s head=%s head_dist=%.1f" % (r["t"], r["pelvis"], r["head"], r["head_dist"]))
