# American Vice - generador de animaciones procedurales (P14).
#
# Crea el esqueleto base (compatible en nombres con SK_Mannequin) y genera Actions horneadas desde
# config/procedural_anims.json: ciclos de locomocion (walk/jog/sprint parametrizados por velocidad,
# zancada y cadencia, con IK de piernas sin deslizamiento) y gestos por poses clave (saludar, senalar,
# encogerse de hombros, mirar el telefono, respiracion).
#
# Uso:
#   D:\Blender\blender.exe --background --python-exit-code 1 --python Tools/Blender/generate_procedural.py -- \
#       [--config config/procedural_anims.json] [--only Loco_Walk_Fwd,Social_Wave] [--no-export]
#       [--out Art/Export] [--save-blend C:/tmp/av_procedural.blend] [--skeleton] [--replace-manifest] [--list]

import math
import os
import sys

sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402
from mathutils import Matrix, Quaternion, Vector  # noqa: E402

import av_common as av  # noqa: E402

FWD = Vector((0.0, -1.0, 0.0))
LEFT = Vector((1.0, 0.0, 0.0))
UP = Vector((0.0, 0.0, 1.0))


# --------------------------------------------------------------------------------------------
# Poses

def side_vec(values, side):
    """[afuera, adelante, arriba] relativo al lado -> vector Blender."""
    sx = -1.0 if side == "r" else 1.0
    return Vector((values[0] * sx, -values[1], values[2]))


class ResolvedPose:
    def __init__(self):
        self.rot = {}       # hueso -> Quaternion local
        self.aim = {}       # hueso -> (dir Vector, z Vector) en espacio de armature
        self.pelvis_offset = Vector((0.0, 0.0, 0.0))

    def copy(self):
        p = ResolvedPose()
        p.rot = dict(self.rot)
        p.aim = dict(self.aim)
        p.pelvis_offset = self.pelvis_offset.copy()
        return p


def _apply_pose_dict(out, pose_lib, data, depth=0):
    if depth > 8:
        raise ValueError("Poses con include recursivo")
    for inc in data.get("include", []):
        _apply_pose_dict(out, pose_lib, _pose_by_name(pose_lib, inc), depth + 1)
    rot = dict(data.get("rot", {}))
    aim = dict(data.get("aim", {}))
    if data.get("mirror"):
        for name, val in list(rot.items()):
            if av.side_of(name) == "l" and av.mirror_name(name) not in rot:
                rot[av.mirror_name(name)] = av.mirror_euler(val)
        for name, val in list(aim.items()):
            if av.side_of(name) == "l" and av.mirror_name(name) not in aim:
                aim[av.mirror_name(name)] = val
    for name, val in rot.items():
        out.rot[name] = av.euler_deg_to_quat(val)
    for name, val in aim.items():
        side = av.side_of(name) or "l"
        d = side_vec(val["dir"], side).normalized()
        z = side_vec(val.get("z", [0, 1, 0]), side)
        out.aim[name] = (d, z)
    if "pelvis_offset" in data:
        out.pelvis_offset = side_vec(data["pelvis_offset"], "l")


def _pose_by_name(pose_lib, name):
    if name not in pose_lib:
        raise KeyError("Pose '%s' no existe en 'poses'" % name)
    return pose_lib[name]


def resolve_pose(pose_lib, names, inline=None):
    out = ResolvedPose()
    for n in names or []:
        _apply_pose_dict(out, pose_lib, _pose_by_name(pose_lib, n))
    if inline:
        _apply_pose_dict(out, pose_lib, inline)
    return out


def blend_poses(a, b, w):
    out = ResolvedPose()
    for name in set(a.rot) | set(b.rot):
        qa = a.rot.get(name, Quaternion())
        qb = b.rot.get(name, Quaternion())
        out.rot[name] = qa.slerp(qb, w)
    for name in set(a.aim) | set(b.aim):
        if name in a.aim and name in b.aim:
            da, za = a.aim[name]
            db, zb = b.aim[name]
            d = da.lerp(db, w)
            if d.length < 1e-4:
                d = db.copy()
            out.aim[name] = (d.normalized(), za.lerp(zb, w))
        else:
            out.aim[name] = a.aim.get(name) or b.aim.get(name)
    out.pelvis_offset = a.pelvis_offset.lerp(b.pelvis_offset, w)
    return out


# --------------------------------------------------------------------------------------------
# Piernas (IK analitico compartido por locomocion y gestos)

class LegSolver:
    def __init__(self, rig, side):
        self.rig = rig
        self.side = side
        self.thigh = av.sided("thigh", side)
        self.calf = av.sided("calf", side)
        self.foot = av.sided("foot", side)
        self.ball = av.sided("ball", side)
        self.l1 = rig.length[self.thigh]
        self.l2 = rig.length[self.calf]
        rest = rig.rest
        self.rest_ankle = rest[self.foot].translation.copy()
        self.rest_ball = rest[self.ball].translation.copy()
        self.rest_hip = rest[self.thigh].translation.copy()
        self.rest_foot_rot = rest[self.foot].to_3x3()
        self.clamped = 0
        self._knee = None
        self._ankle = None

    def overrides(self, ankle_target, foot_rot3, forward=FWD):
        """Overrides para Rig.solve: muslo y pantorrilla por IK, pie con rotacion dada."""
        state = {}

        def thigh_fn(rig, pose, pf):
            hip = pf.translation.copy()
            pole = (hip + ankle_target) * 0.5 + forward * 1.0
            if (ankle_target - hip).length > self.l1 + self.l2 - 1e-3:
                self.clamped += 1
            knee, ankle = av.solve_two_bone(hip, hip + forward * 0.1, ankle_target, self.l1, self.l2, pole=pole)
            state["knee"], state["ankle"] = knee, ankle
            return av.compose(hip, av.frame_from_y_z(knee - hip, forward))

        def calf_fn(rig, pose, pf):
            knee = pf.translation.copy()
            return av.compose(knee, av.frame_from_y_z(state["ankle"] - knee, forward))

        def foot_fn(rig, pose, pf):
            return av.compose(pf.translation.copy(), foot_rot3)

        return {self.thigh: thigh_fn, self.calf: calf_fn, self.foot: foot_fn}


def aim_override(direction, z_hint):
    def fn(rig, pose, pf):
        return av.compose(pf.translation.copy(), av.frame_from_y_z(direction, z_hint))
    return fn


def head_stabilize_override(target_rot3, amount):
    def fn(rig, pose, pf):
        fk_rot = pf.to_quaternion()
        rot = fk_rot.slerp(target_rot3.to_quaternion(), amount).to_matrix()
        return av.compose(pf.translation.copy(), rot)
    return fn


# --------------------------------------------------------------------------------------------
# Locomocion

def smin(a, b, k=0.02):
    h = max(k - abs(a - b), 0.0) / k
    return min(a, b) - h * h * k * 0.25


def locomotion_timing(d, fps):
    speed = d.get("speed")
    cadence = d.get("cadence")
    stride = d.get("stride_length")
    if speed and cadence:
        cycle_s = 2.0 / (cadence / 60.0)
        if stride:
            av.warn("%s: speed+cadence definen la zancada; stride_length ignorado" % d["id"])
    elif speed and stride:
        cycle_s = stride / speed
    elif stride and cadence:
        cycle_s = 2.0 / (cadence / 60.0)
        speed = stride / cycle_s
    else:
        raise ValueError("%s: definir dos de speed / cadence / stride_length" % d["id"])
    n = max(8, int(round(cycle_s * fps)))
    cycle_s = n / float(fps)
    stride = speed * cycle_s
    return speed, stride, n, cycle_s


def gen_locomotion(rig, d, pose_lib, fps):
    speed, stride, n, cycle_s = locomotion_timing(d, fps)
    duty = float(d.get("duty_factor", 0.6))
    stance_len = stride * duty
    lift = float(d.get("foot_lift", 0.1))
    heel = math.radians(d.get("heel_strike_deg", 15))
    toe = math.radians(d.get("toe_off_deg", 25))
    toe_out = math.radians(d.get("toe_out_deg", 5))
    step_w = float(d.get("step_width", 0.0))
    crouch = float(d.get("crouch", 0.02))
    bob = float(d.get("pelvis_bob", 0.02))
    bob_off = float(d.get("bob_offset", 0.0))
    sway = float(d.get("pelvis_sway", 0.02))
    yaw_a = math.radians(d.get("pelvis_yaw_deg", 5))
    roll_a = math.radians(d.get("pelvis_roll_deg", 3))
    lean = math.radians(d.get("lean_forward_deg", 3))
    counter = float(d.get("spine_counter_ratio", 1.3))
    head_stab = float(d.get("head_stabilize", 0.8))
    arm_swing = math.radians(d.get("arm_swing_deg", 20))
    arm_out = math.radians(d.get("arm_out_deg", 8))
    elbow_base = math.radians(d.get("elbow_base_deg", 15))
    elbow_swing = math.radians(d.get("elbow_swing_deg", 10))
    max_ext = float(d.get("max_leg_extension", 0.985))
    heel_end = float(d.get("heel_strike_phase", 0.12))
    toe_start = float(d.get("toe_off_start", 0.6))
    fwd_offset = float(d.get("foot_forward_offset", 0.0))
    root_motion = bool(d.get("root_motion", False))
    hand_pose = resolve_pose(pose_lib, [d["hand_pose"]]) if d.get("hand_pose") else ResolvedPose()

    legs = {s: av_leg for s, av_leg in ((s, LegSolver(rig, s)) for s in av.SIDES)}
    pelvis_rest = rig.rest[av.PELVIS]
    pelvis_rest_rot = pelvis_rest.to_3x3()
    head_rest_rot = rig.rest[av.HEAD].to_3x3()
    root_rest = rig.rest[av.ROOT]
    leg_len = legs["l"].l1 + legs["l"].l2
    spine_bones = [b for b in av.SPINE if rig.has(b)]

    def foot_target(side, phase, root_off):
        leg = legs[side]
        sx = 1.0 if side == "l" else -1.0
        yaw = av.rot_axis(UP, toe_out * sx).to_3x3()
        lateral_axis = yaw @ LEFT
        ball_off = yaw @ (leg.rest_ball - leg.rest_ankle)
        base = Vector((leg.rest_ankle.x + step_w * sx, 0.0, leg.rest_ankle.z)) + root_off
        if phase < duty:
            u = phase / duty
            x = stance_len * 0.5 - u * stance_len + fwd_offset
            ankle_flat = base + FWD * x
            ball_flat = ankle_flat + ball_off
            if u < heel_end:
                pitch = -heel * (1.0 - av.smoothstep(u / heel_end))
                pivot = ankle_flat
            elif u > toe_start:
                pitch = toe * av.smoothstep((u - toe_start) / (1.0 - toe_start))
                pivot = ball_flat
            else:
                pitch, pivot = 0.0, ankle_flat
            ball_bend = pitch if pitch > 0 else 0.0
        else:
            s = (phase - duty) / (1.0 - duty)
            # Hermite: la velocidad del pie al despegar/aterrizar coincide con la del suelo (sin patinar).
            p0, p1 = -stance_len * 0.5, stance_len * 0.5
            m = -speed * cycle_s * (1.0 - duty)
            s2, s3 = s * s, s * s * s
            x = ((2 * s3 - 3 * s2 + 1) * p0 + (s3 - 2 * s2 + s) * m + (-2 * s3 + 3 * s2) * p1 +
                 (s3 - s2) * m) + fwd_offset
            ankle_flat = base + FWD * x + UP * (lift * math.sin(math.pi * s) ** 0.8)
            ball_flat = ankle_flat + ball_off
            w = av.smoothstep(s)
            pitch = av.lerp(toe, -heel, w)
            pivot = ball_flat.lerp(ankle_flat, w)
            ball_bend = toe * (1.0 - av.smoothstep(s * 3.0))
        r = av.rot_axis(lateral_axis, pitch).to_3x3()
        ankle = pivot + r @ (ankle_flat - pivot)
        foot_rot = r @ yaw @ leg.rest_foot_rot
        return ankle, foot_rot, ball_bend

    frames = []
    for i in range(n + 1):
        t = (i % n) / float(n)
        time_s = i / float(fps)
        root_off = FWD * (speed * time_s) if root_motion else Vector((0.0, 0.0, 0.0))
        phases = {"l": t, "r": (t + 0.5) % 1.0}
        targets = {s: foot_target(s, phases[s], root_off) for s in av.SIDES}

        mid = duty * 0.5
        pz = pelvis_rest.translation.z - crouch - bob * math.cos(4.0 * math.pi * (t - bob_off))
        side_shift = sway * math.cos(2.0 * math.pi * (t - mid))
        # Bajar la pelvis si algun pie no se alcanza (evita piernas estiradas de mas / deslizamiento).
        for s in av.SIDES:
            leg = legs[s]
            ankle = targets[s][0]
            hip_xy = Vector((leg.rest_hip.x + side_shift, root_off.y, 0.0))
            h = Vector((ankle.x - hip_xy.x, ankle.y - hip_xy.y, 0.0)).length
            reach = max_ext * leg_len
            max_z = ankle.z + math.sqrt(max(0.0, reach * reach - h * h)) + (pelvis_rest.translation.z - leg.rest_hip.z)
            pz = smin(pz, max_z)
        pelvis_pos = Vector((side_shift, root_off.y, pz))
        yaw = -yaw_a * math.cos(2.0 * math.pi * t)
        roll = -roll_a * math.cos(2.0 * math.pi * (t - mid))
        pelvis_rot = (av.rot_axis(UP, yaw) @ av.rot_axis(Vector((0, 1, 0)), roll) @
                      av.rot_axis(LEFT, lean * 0.3)).to_3x3() @ pelvis_rest_rot

        basis = {}
        overrides = {}
        overrides[av.ROOT] = (lambda off: (lambda rig_, pose, pf: Matrix.Translation(off) @ root_rest))(root_off)
        overrides[av.PELVIS] = (lambda pos, rot: (lambda rig_, pose, pf: av.compose(pos, rot)))(pelvis_pos, pelvis_rot)
        for s in av.SIDES:
            ankle, foot_rot, ball_bend = targets[s]
            overrides.update(legs[s].overrides(ankle, foot_rot))
            basis[av.sided("ball", s)] = Quaternion(Vector((1, 0, 0)), ball_bend).to_matrix().to_4x4()
        # Columna: contra-rotacion y lean.
        nsp = max(1, len(spine_bones))
        for b in spine_bones:
            basis[b] = av.euler_to_matrix_xyz((lean * 0.7 / nsp, -yaw * counter / nsp, roll * 0.8 / nsp))
        # Cabeza estabilizada.
        overrides[av.HEAD] = head_stabilize_override(av.rot_axis(LEFT, lean * 0.2).to_3x3() @ head_rest_rot, head_stab)
        # Brazos opuestos a las piernas.
        for s in av.SIDES:
            sx = 1.0 if s == "l" else -1.0
            phase_arm = t - (0.5 if s == "l" else 0.0)
            c = math.cos(2.0 * math.pi * phase_arm)
            swing = arm_swing * c
            base_dir = Vector((math.sin(arm_out) * sx, 0.0, -math.cos(arm_out)))
            direction = av.rot_axis(LEFT, -swing).to_3x3() @ base_dir
            overrides[av.sided("upperarm", s)] = aim_override(direction, FWD)
            elbow = elbow_base + elbow_swing * max(0.0, c)
            basis[av.sided("lowerarm", s)] = Quaternion(Vector((1, 0, 0)), elbow).to_matrix().to_4x4()
        for name, q in hand_pose.rot.items():
            if rig.has(name):
                basis[name] = q.to_matrix().to_4x4()
        basis, pose = rig.solve(basis, overrides)
        rig.sync_ik_bones(basis, pose)
        frames.append(basis)
    clamped = sum(l.clamped for l in legs.values())
    if clamped:
        av.warn("%s: %d frames con pierna al limite de alcance (revisar stride/duty/crouch)" % (d["id"], clamped))
    av.log("%s: %.2f m/s, zancada %.2f m, ciclo %d frames (%.3f s)" % (d["id"], speed, stride, n, cycle_s))
    return frames


# --------------------------------------------------------------------------------------------
# Gestos

def osc_value(o, frame, fps):
    start = o.get("start", None)
    end = o.get("end", None)
    if start is not None and frame < start:
        return 0.0
    if end is not None and frame > end:
        return 0.0
    if "period_frames" in o:
        freq = 1.0 / float(o["period_frames"])
    else:
        freq = float(o.get("frequency_hz", 1.0)) / float(fps)
    t0 = start or 0
    phase = float(o.get("phase", 0.0))
    v = math.sin(2.0 * math.pi * (freq * (frame - t0) + phase))
    fade = float(o.get("fade_frames", 0))
    w = 1.0
    if fade > 0:
        if start is not None:
            w = min(w, av.smoothstep((frame - start) / fade))
        if end is not None:
            w = min(w, av.smoothstep((end - frame) / fade))
    return math.radians(float(o.get("amplitude_deg", 0.0))) * v * w


def gen_gesture(rig, d, pose_lib, fps):
    duration = int(d.get("duration_frames", 60))
    base_names = d.get("base_pose", [])
    keys = sorted(d.get("keys", [{"frame": 0}]), key=lambda k: k["frame"])
    resolved = []
    for k in keys:
        pose = resolve_pose(pose_lib, list(base_names) + list(k.get("pose", [])), k.get("inline"))
        resolved.append((int(k["frame"]), pose))
    legs = {s: LegSolver(rig, s) for s in av.SIDES}
    pelvis_rest = rig.rest[av.PELVIS]
    root_rest = rig.rest[av.ROOT]
    oscs = d.get("oscillations", [])
    loop = bool(d.get("loop", False))
    last = duration if loop else duration - 1

    frames = []
    for f in range(last + 1):
        ff = f % duration if loop else f
        # Pose interpolada entre claves (suavizado smoothstep).
        if ff <= resolved[0][0]:
            pose = resolved[0][1]
        elif ff >= resolved[-1][0]:
            pose = resolved[-1][1]
        else:
            pose = resolved[0][1]
            for (fa, pa), (fb, pb) in zip(resolved[:-1], resolved[1:]):
                if fa <= ff <= fb:
                    w = av.smoothstep((ff - fa) / float(max(1, fb - fa)))
                    pose = blend_poses(pa, pb, w)
                    break
        basis = {}
        overrides = {av.ROOT: (lambda rig_, p, pf: root_rest.copy())}
        pelvis_pos = pelvis_rest.translation + pose.pelvis_offset
        overrides[av.PELVIS] = (lambda pos: (lambda rig_, p, pf: av.compose(pos, pelvis_rest.to_3x3())))(pelvis_pos)
        for s in av.SIDES:
            leg = legs[s]
            overrides.update(leg.overrides(leg.rest_ankle.copy(), leg.rest_foot_rot.copy()))
        for name, q in pose.rot.items():
            if rig.has(name):
                basis[name] = q.to_matrix().to_4x4()
        for name, (direction, z) in pose.aim.items():
            if rig.has(name):
                overrides[name] = aim_override(direction, z)
                # Una rotacion 'rot' sobre un hueso con aim se aplica encima (post-multiplicada).
        osc_rot = {}
        for o in oscs:
            ang = osc_value(o, ff, fps)
            if ang == 0.0 or not rig.has(o["bone"]):
                continue
            axis = {"X": (1, 0, 0), "Y": (0, 1, 0), "Z": (0, 0, 1)}[o.get("axis", "X").upper()]
            q = Quaternion(Vector(axis), ang)
            osc_rot[o["bone"]] = osc_rot.get(o["bone"], Quaternion()) @ q
        for name, q in osc_rot.items():
            m = q.to_matrix().to_4x4()
            basis[name] = basis[name] @ m if name in basis else m
        basis, posed = rig.solve(basis, overrides)
        rig.sync_ik_bones(basis, posed)
        frames.append(basis)
    return frames


# --------------------------------------------------------------------------------------------

GENERATORS = {"locomotion": gen_locomotion, "gesture": gen_gesture}


def expand_definitions(cfg):
    defaults = cfg.get("defaults", {})
    by_id = {}
    result = []
    for d in cfg.get("animations", []):
        if "extends" in d:
            parent = by_id.get(d["extends"])
            if parent is None:
                raise ValueError("%s extiende '%s' que no esta definido antes" % (d["id"], d["extends"]))
            merged = dict(parent)
            merged.update({k: v for k, v in d.items() if k != "extends"})
            d = merged
        d = av.deep_merge(defaults, d)
        av.validate_category(d["category"])
        if d.get("type") not in GENERATORS:
            raise ValueError("%s: tipo '%s' desconocido" % (d["id"], d.get("type")))
        by_id[d["id"]] = d
        result.append(d)
    return result


def generate(cfg, only=None, arm=None):
    """Genera las Actions en la escena actual. Devuelve (armature, [(action, definicion)])."""
    if arm is None:
        arm = av.build_base_armature()
    rig = av.Rig(arm)
    pose_lib = cfg.get("poses", {})
    out = []
    for d in expand_definitions(cfg):
        if only and d["id"] not in only:
            continue
        if not only and not d.get("enabled", True):
            continue
        fps = float(d.get("fps", 30))
        frames = GENERATORS[d["type"]](rig, d, pose_lib, fps)
        rec = av.ActionRecorder(arm, d["id"], start_frame=0)
        rec.add_all(frames)
        action = rec.write()
        av.set_anim_metadata(action, d["id"], d["category"], d.get("loop", False), d.get("root_motion", False),
                             fps, "generate_procedural:%s" % d["type"])
        action.use_fake_user = True
        out.append((action, d))
        av.log("Generado %s (%s, %d frames)" % (d["id"], d["category"], len(frames)))
    return arm, out


def main():
    parser = av.new_arg_parser("Genera animaciones procedurales y las exporta a FBX.")
    parser.add_argument("--config", default="procedural_anims.json")
    parser.add_argument("--only", default="")
    parser.add_argument("--no-export", action="store_true")
    parser.add_argument("--out", default=None)
    parser.add_argument("--settings", default=None)
    parser.add_argument("--save-blend", default=None)
    parser.add_argument("--skeleton", action="store_true", help="Regenerar Characters/SK_AV_Base.fbx aunque exista")
    parser.add_argument("--replace-manifest", action="store_true")
    parser.add_argument("--list", action="store_true")
    args = av.parse_args(parser)

    cfg = av.load_config(args.config)
    if args.list:
        for d in expand_definitions(cfg):
            av.log("%-28s %-12s %-10s %s" % (d["id"], d["category"], d["type"],
                                             "" if d.get("enabled", True) else "(deshabilitada)"))
        return
    only = set(x.strip() for x in args.only.split(",") if x.strip()) or None
    av.reset_scene()
    arm, generated = generate(cfg, only)
    if not generated:
        av.fail("Nada para generar (revisar --only)")
    if args.save_blend:
        path = av.resolve_path(args.save_blend)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        bpy.ops.wm.save_as_mainfile(filepath=path)
        av.log("Guardado %s" % path)
    if args.no_export:
        return
    import batch_export_fbx as bx
    export_root = av.resolve_path(args.out) if args.out else av.EXPORT_ROOT
    settings = bx.load_export_settings(args.settings)
    entries = []
    for action, d in generated:
        rel = av.anim_rel_path(d["category"], d["id"])
        start, end = bx.export_action_fbx(arm, action, os.path.join(export_root, rel), settings, fps=d.get("fps", 30))
        entries.append(av.make_manifest_entry(d["id"], d["category"], rel, end - start + 1, d.get("fps", 30),
                                              d.get("loop", False), d.get("root_motion", False), export_root,
                                              "generate_procedural:%s" % d["type"]))
        av.log("Exportado %s" % rel)
    bx.ensure_base_skeleton_fbx(export_root, settings, force=args.skeleton)
    av.update_manifest(entries, av.manifest_path(export_root), replace=args.replace_manifest)


if __name__ == "__main__":
    main()
