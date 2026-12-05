# American Vice - limpieza de animaciones (P14).
#
# 1) Picos: quita valores aislados (rotacion/ubicacion) que saltan respecto de sus vecinos.
# 2) Ruido: filtro gaussiano por canal (cuaterniones con continuidad de signo y renormalizados).
# 3) Loop: reparte la diferencia entre el ultimo y el primer frame (ciclos que no cierran).
# 4) Pies deslizando: detecta contactos (altura + velocidad bajo umbral, compensando la velocidad del
#    suelo en ciclos in-place), bloquea tobillo/punta en el suelo y corrige la pierna con IK analitico
#    (conserva el plano de la rodilla y la orientacion del pie).
# El resultado se hornea (1 clave por frame) en un Action con el mismo nombre y metadata.
#
# Uso:
#   D:\Blender\blender.exe --background --python-exit-code 1 --python Tools/Blender/clean_animation.py -- \
#       --input anim.fbx|anim.bvh|escena.blend [--action Nombre] [--preset default|light|mocap_noisy|...]
#       [--ground-speed auto|1.45] [--speed-threshold 0.3] [--height-threshold 0.045] [--sigma 1.0] [--loop auto|true|false]
#       [--save-blend out.blend] [--export --id AnimId --category Locomotion] [--report report.json]
# Sin --input trabaja sobre el .blend abierto (blender.exe escena.blend --background --python ...).

import math
import os
import sys

sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402
from mathutils import Matrix, Quaternion, Vector  # noqa: E402

import av_common as av  # noqa: E402

AXES = {"-Y": Vector((0, -1, 0)), "Y": Vector((0, 1, 0)), "X": Vector((1, 0, 0)), "-X": Vector((-1, 0, 0))}


def load_preset(name="default", overrides=None):
    cfg = av.load_config("clean_presets.json")
    base = cfg.get("default", {})
    if name and name != "default":
        if name not in cfg:
            raise KeyError("Preset '%s' no existe en clean_presets.json" % name)
        base = av.deep_merge(base, cfg[name])
    return av.deep_merge(base, overrides or {})


# --------------------------------------------------------------------------------------------
# Canales (por hueso: listas de Vector ubicacion y Quaternion rotacion)

def basis_to_channels(rig, basis_frames):
    ch = {}
    for n in rig.order:
        locs, rots = [], []
        for b in basis_frames:
            m = b.get(n, Matrix.Identity(4))
            loc, rot, _s = m.decompose()
            if rots:
                rot.make_compatible(rots[-1])
            locs.append(loc)
            rots.append(rot)
        ch[n] = {"loc": locs, "rot": rots}
    return ch


def channels_to_basis(rig, ch, count):
    out = []
    for i in range(count):
        b = {}
        for n in rig.order:
            c = ch[n]
            m = c["rot"][i].normalized().to_matrix().to_4x4()
            m.translation = c["loc"][i]
            b[n] = m
        out.append(b)
    return out


def _idx(i, n, loop):
    if loop:
        period = n - 1 if n > 1 else 1  # el ultimo frame repite al primero
        return i % period
    return min(max(i, 0), n - 1)


def gaussian_kernel(sigma):
    if sigma <= 0:
        return [1.0]
    r = max(1, int(math.ceil(sigma * 3.0)))
    k = [math.exp(-(x * x) / (2.0 * sigma * sigma)) for x in range(-r, r + 1)]
    s = sum(k)
    return [v / s for v in k]


def smooth_vectors(values, sigma, loop):
    n = len(values)
    if n < 3 or sigma <= 0:
        return values
    k = gaussian_kernel(sigma)
    r = len(k) // 2
    out = []
    for i in range(n):
        acc = Vector((0.0, 0.0, 0.0))
        for j, w in enumerate(k):
            acc += values[_idx(i + j - r, n, loop)] * w
        out.append(acc)
    if loop:
        out[-1] = out[0].copy()
    return out


def smooth_quats(values, sigma, loop):
    n = len(values)
    if n < 3 or sigma <= 0:
        return values
    k = gaussian_kernel(sigma)
    r = len(k) // 2
    out = []
    for i in range(n):
        ref = values[i]
        acc = [0.0, 0.0, 0.0, 0.0]
        for j, w in enumerate(k):
            q = values[_idx(i + j - r, n, loop)].copy()
            if q.dot(ref) < 0.0:
                q.negate()
            for c in range(4):
                acc[c] += q[c] * w
        qo = Quaternion(acc)
        if qo.magnitude < 1e-8:
            qo = ref.copy()
        out.append(qo.normalized())
    if loop:
        out[-1] = out[0].copy()
    return out


def remove_spikes(ch, rot_deg, loc_m, loop):
    """Reemplaza un frame aislado que se aparta de la interpolacion de sus vecinos."""
    fixed = 0
    lim = math.radians(rot_deg)
    for c in ch.values():
        rots, locs = c["rot"], c["loc"]
        n = len(rots)
        rng = range(n) if loop else range(1, n - 1)
        for i in rng:
            a, b = _idx(i - 1, n, loop), _idx(i + 1, n, loop)
            pred = rots[a].slerp(rots[b], 0.5)
            if rots[i].rotation_difference(pred).angle > lim and rots[a].rotation_difference(rots[b]).angle < lim:
                rots[i] = pred
                fixed += 1
            pl = locs[a].lerp(locs[b], 0.5)
            if (locs[i] - pl).length > loc_m and (locs[a] - locs[b]).length < loc_m:
                locs[i] = pl
                fixed += 1
        if loop and n > 1:
            rots[-1] = rots[0].copy()
            locs[-1] = locs[0].copy()
    return fixed


def fix_loop(ch, skip_root_loc=True, root_name=av.ROOT):
    """Reparte linealmente la diferencia ultimo->primero para que el ciclo cierre."""
    for n, c in ch.items():
        rots, locs = c["rot"], c["loc"]
        count = len(rots)
        if count < 2:
            continue
        dq = rots[0] @ rots[-1].inverted()
        if dq.w < 0:
            dq.negate()
        dl = locs[0] - locs[-1]
        for i in range(count):
            t = i / float(count - 1)
            rots[i] = Quaternion().slerp(dq, t) @ rots[i]
            if not (skip_root_loc and n == root_name):
                locs[i] = locs[i] + dl * t


# --------------------------------------------------------------------------------------------
# Bloqueo de pies

def _segments(flags, loop):
    """Lista de (inicio, fin) inclusive de tramos True. Con loop une el tramo final con el inicial."""
    n = len(flags)
    segs = []
    i = 0
    while i < n:
        if flags[i]:
            j = i
            while j + 1 < n and flags[j + 1]:
                j += 1
            segs.append([i, j])
            i = j + 1
        else:
            i += 1
    if loop and len(segs) > 1 and segs[0][0] == 0 and segs[-1][1] >= n - 2:
        last = segs.pop()
        segs[0] = [last[0] - (n - 1), segs[0][1]]  # inicio negativo = cruza el borde
    return segs


def _clean_flags(flags, min_len, max_gap):
    n = len(flags)
    f = list(flags)
    # Rellenar huecos cortos.
    i = 0
    while i < n:
        if not f[i]:
            j = i
            while j < n and not f[j]:
                j += 1
            if 0 < i and j < n and (j - i) <= max_gap:
                for k in range(i, j):
                    f[k] = True
            i = j
        else:
            i += 1
    # Quitar contactos muy cortos.
    i = 0
    while i < n:
        if f[i]:
            j = i
            while j < n and f[j]:
                j += 1
            if (j - i) < min_len:
                for k in range(i, j):
                    f[k] = False
            i = j
        else:
            i += 1
    return f


def estimate_ground_speed(points_world, fwd, fps, height_thr):
    """Velocidad del suelo en un ciclo in-place: mediana de la velocidad hacia atras del pie apoyado."""
    samples = []
    for pts in points_world:
        zs = [p.z for p in pts]
        ground = min(zs)
        for i in range(1, len(pts) - 1):
            if pts[i].z - ground < height_thr:
                v = (pts[i + 1] - pts[i - 1]) * (fps * 0.5)
                back = -v.dot(fwd)
                if back > 0.05:
                    samples.append(back)
    if len(samples) < 4:
        return 0.0
    samples.sort()
    return samples[len(samples) // 2]


def foot_lock(rig, basis_frames, worlds, fps, cfg, loop):
    """Modifica basis_frames en el lugar. Devuelve dict con estadisticas."""
    n = len(basis_frames)
    poses = [rig.fk(b) for b in basis_frames]
    fwd_local = AXES.get(cfg.get("forward_axis", "-Y"), AXES["-Y"])
    fwd = (worlds[0].to_3x3() @ fwd_local)
    fwd.z = 0.0
    fwd = fwd.normalized() if fwd.length > 1e-6 else Vector((0, -1, 0))
    h_thr = float(cfg.get("height_threshold", 0.045))
    v_thr = float(cfg.get("speed_threshold", 0.3))
    blend = int(cfg.get("blend_frames", 3))
    lock_vertical = bool(cfg.get("lock_vertical", False))
    legs = [lg for lg in cfg.get("legs", []) if all(rig.has(lg[k]) for k in ("thigh", "calf", "foot"))]
    stats = {"legs": len(legs), "contact_frames": 0, "segments": 0, "ground_speed": 0.0, "max_offset": 0.0}
    if not legs:
        av.warn("foot_lock: no se encontraron las cadenas de pierna configuradas; se omite")
        return stats

    def world_pts(bone):
        return [worlds[i] @ poses[i][bone].translation for i in range(n)]

    ankles = {lg["foot"]: world_pts(lg["foot"]) for lg in legs}
    toes = {lg["foot"]: (world_pts(lg["toe"]) if lg.get("toe") and rig.has(lg["toe"]) else None) for lg in legs}

    gs = cfg.get("ground_speed", "auto")
    if gs == "auto":
        gs = estimate_ground_speed(list(ankles.values()), fwd, fps, h_thr)
    gs = float(gs)
    stats["ground_speed"] = round(gs, 4)

    def comp(pts):
        return [p + fwd * (gs * i / fps) for i, p in enumerate(pts)]

    def speeds(pts):
        out = []
        for i in range(n):
            a, b = _idx(i - 1, n, loop), _idx(i + 1, n, loop)
            if loop and i == 0:
                prev = pts[n - 2] - fwd * (gs * (n - 1) / fps) if n > 2 else pts[0]
                out.append((pts[1] - prev).length * fps * 0.5)
                continue
            if loop and i == n - 1:
                nxt = pts[1] + fwd * (gs * (n - 1) / fps) if n > 2 else pts[-1]
                out.append((nxt - pts[n - 2]).length * fps * 0.5)
                continue
            out.append((pts[b] - pts[a]).length * fps / float(max(1, b - a)))
        return out

    ground_cfg = cfg.get("ground_height", "auto")
    offsets_all = {}
    for lg in legs:
        key = lg["foot"]
        a_c = comp(ankles[key])
        t_c = comp(toes[key]) if toes[key] else None
        a_sp = speeds(a_c)
        t_sp = speeds(t_c) if t_c else None
        a_ground = min(p.z for p in ankles[key]) if ground_cfg == "auto" else float(ground_cfg)
        t_ground = (min(p.z for p in toes[key]) if ground_cfg == "auto" else float(ground_cfg)) if t_c else 0.0
        a_flag = [(ankles[key][i].z - a_ground < h_thr and a_sp[i] < v_thr) for i in range(n)]
        t_flag = [(toes[key][i].z - t_ground < h_thr and t_sp[i] < v_thr) for i in range(n)] if t_c else [False] * n
        a_flag = _clean_flags(a_flag, int(cfg.get("min_contact_frames", 3)), int(cfg.get("fill_gap_frames", 2)))
        t_flag = _clean_flags(t_flag, int(cfg.get("min_contact_frames", 3)), int(cfg.get("fill_gap_frames", 2)))
        union = [a or t for a, t in zip(a_flag, t_flag)]
        if loop and n > 1:
            union[-1] = union[0] = union[0] or union[-1]
        segs = _segments(union, loop)
        stats["segments"] += len(segs)
        stats["contact_frames"] += sum(1 for u in union if u)

        offsets = [Vector((0.0, 0.0, 0.0)) for _ in range(n)]
        weights = [0.0] * n
        raw_a = ankles[key]
        raw_t = toes[key]

        def comp_at(raw, f):
            # Frame f < 0 = periodo anterior del loop: misma pose, tiempo negativo.
            i = f % (n - 1) if f < 0 else f
            return raw[i] + fwd * (gs * f / fps)

        for s0, s1 in segs:
            frames = list(range(s0, s1 + 1))
            idxs = [f % (n - 1) if (loop and f < 0) else f for f in frames]

            def lock_target(flag, raw, sp):
                cands = [(f, i) for f, i in zip(frames, idxs) if flag[i]]
                if not cands:
                    return None
                f_best, _i = min(cands, key=lambda fi: sp[fi[1]])
                return comp_at(raw, f_best)

            a_lock = lock_target(a_flag, raw_a, a_sp)
            t_lock = lock_target(t_flag, raw_t, t_sp) if t_c else None
            seg_off = []
            for f, i in zip(frames, idxs):
                if a_flag[i] and a_lock is not None:
                    off = a_lock - comp_at(raw_a, f)
                elif t_c and t_flag[i] and t_lock is not None:
                    off = t_lock - comp_at(raw_t, f)
                elif a_lock is not None:
                    off = a_lock - comp_at(raw_a, f)
                else:
                    off = t_lock - comp_at(raw_t, f)
                if not lock_vertical:
                    off.z = 0.0
                seg_off.append(off)
            seg_off = smooth_vectors(seg_off, 0.8, False) if len(seg_off) > 2 else seg_off
            for k, i in enumerate(idxs):
                offsets[i] = seg_off[k]
                weights[i] = 1.0
            # Mezcla de entrada/salida.
            for b in range(1, blend + 1):
                w = av.smoothstep(1.0 - b / float(blend + 1))
                for edge, idx in ((idxs[0], s0 - b), (idxs[-1], s1 + b)):
                    j = _idx(idx, n, loop) if loop else idx
                    if 0 <= j < n and w > weights[j]:
                        offsets[j] = offsets[edge] * w
                        weights[j] = w
        if loop and n > 1:
            offsets[-1] = offsets[0].copy()
        offsets_all[key] = offsets
        stats["max_offset"] = max(stats["max_offset"], max(o.length for o in offsets))

    # Aplicar IK por frame.
    for i in range(n):
        basis = basis_frames[i]
        pose = poses[i]
        w_inv = worlds[i].inverted_safe()
        w_rot_inv = w_inv.to_3x3()
        changed = False
        for lg in legs:
            off = offsets_all[lg["foot"]][i]
            if off.length < 1e-6:
                continue
            changed = True
            th, ca, ft = lg["thigh"], lg["calf"], lg["foot"]
            hip = pose[th].translation.copy()
            knee = pose[ca].translation.copy()
            ankle = pose[ft].translation.copy()
            target = ankle + w_rot_inv @ off
            l1 = (knee - hip).length
            l2 = (ankle - knee).length
            knee_n, ankle_n = av.solve_two_bone(hip, knee, target, l1, l2)
            th_rot = av.realign_rotation(pose[th].to_3x3(), knee - hip, knee_n - hip)
            th_des = av.compose(hip, th_rot)
            basis[th] = rig.basis_for(th, th_des, pose)
            old_calf_rot = pose[ca].to_3x3()
            old_foot_rot = pose[ft].to_3x3()
            pose[th] = th_des
            pf = rig.parent_frame(ca, pose)
            ca_des = av.compose(pf.translation, av.realign_rotation(old_calf_rot, ankle - knee, ankle_n - knee_n))
            basis[ca] = pf.inverted_safe() @ ca_des
            pose[ca] = ca_des
            pf = rig.parent_frame(ft, pose)
            ft_des = av.compose(pf.translation, old_foot_rot)
            basis[ft] = pf.inverted_safe() @ ft_des
        if changed:
            poses[i] = rig.fk(basis)
    return stats


# --------------------------------------------------------------------------------------------

def is_loop(action, setting):
    if setting in (True, False):
        return setting
    if str(setting).lower() in ("true", "false"):
        return str(setting).lower() == "true"
    return bool(action.get("av_loop", getattr(action, "use_cyclic", False)))


def clean_action(arm, action, cfg, fps=None):
    """Limpia 'action' sobre 'arm'. Devuelve (action_nuevo, stats)."""
    scene = bpy.context.scene
    fps = fps or float(action.get("av_fps", 0) or 0) or av.scene_fps(scene)
    av.assign_action(arm, action)
    start, end = av.action_frame_range(action)
    frames = list(range(start, end + 1))
    # loop: "auto" = metadata del Action (av_loop / use_cyclic).
    loop = is_loop(action, cfg.get("loop", "auto"))
    rig = av.Rig(arm)
    poses, worlds = av.sample_pose(arm, frames, visual=True)
    basis = av.poses_to_basis(rig, poses)
    n = len(basis)
    stats = {"frames": n, "loop": loop}

    ch = basis_to_channels(rig, basis)
    sp = cfg.get("spikes", {})
    if sp.get("enabled", True):
        stats["spikes_fixed"] = remove_spikes(ch, float(sp.get("rot_deg", 20)), float(sp.get("loc_m", 0.04)), loop)
    sm = cfg.get("smooth", {})
    if sm.get("enabled", True):
        skip = set(sm.get("skip_bones", []))
        prefixes = tuple(sm.get("skip_prefixes", []))
        for name, c in ch.items():
            if name in skip or (prefixes and name.startswith(prefixes)):
                continue
            c["rot"] = smooth_quats(c["rot"], float(sm.get("sigma_frames", 1.0)), loop)
            c["loc"] = smooth_vectors(c["loc"], float(sm.get("location_sigma_frames", 1.0)), loop)
    lf = cfg.get("loop_fix", {})
    if loop and str(lf.get("enabled", "auto")).lower() in ("true", "auto"):
        fix_loop(ch, skip_root_loc=not lf.get("fix_root", False))
    basis = channels_to_basis(rig, ch, n)

    fl = cfg.get("foot_lock", {})
    if fl.get("enabled", True):
        stats["foot_lock"] = foot_lock(rig, basis, worlds, fps, fl, loop)
    if cfg.get("sync_ik_bones", True) and all(rig.has(b) for b in av.IK_SYNC):
        for b in basis:
            rig.sync_ik_bones(b, rig.fk(b))

    meta = {k: action[k] for k in action.keys()}
    name = action.name
    rec = av.ActionRecorder(arm, name, start_frame=start)
    rec.add_all(basis)
    new_action = rec.write(replace=True)
    for k, v in meta.items():
        new_action[k] = v
    if hasattr(new_action, "use_cyclic"):
        new_action.use_cyclic = loop
    new_action.use_fake_user = True
    return new_action, stats


def foot_slide_metric(arm, action, foot_bones=("foot_l", "foot_r", "ball_l", "ball_r"), ground_speed=0.0,
                      height_thr=0.045, forward=Vector((0, -1, 0)), fps=None):
    """Deslizamiento horizontal medio (m/s) de tobillos/puntas mientras siguen apoyados (frame anterior,
    actual y siguiente cerca del suelo), compensando la velocidad del suelo en ciclos in-place."""
    fps = fps or av.scene_fps()
    av.assign_action(arm, action)
    start, end = av.action_frame_range(action)
    poses, worlds = av.sample_pose(arm, range(start, end + 1))
    total, count = 0.0, 0
    for fb in foot_bones:
        if fb not in poses[0]:
            continue
        pts = [worlds[i] @ poses[i][fb].translation + forward * (ground_speed * i / fps) for i in range(len(poses))]
        ground = min(p.z for p in pts)
        for i in range(1, len(pts) - 1):
            if all(pts[j].z - ground < height_thr for j in (i - 1, i, i + 1)):
                v = (pts[i + 1] - pts[i - 1]) * (fps * 0.5)
                v.z = 0.0
                total += v.length
                count += 1
    return total / count if count else 0.0


def main():
    parser = av.new_arg_parser("Limpia animaciones: picos, ruido, cierre de loop y pies deslizando.")
    parser.add_argument("--input", default=None, help=".fbx/.bvh/.glb/.blend (sin esto usa el .blend abierto)")
    parser.add_argument("--fps", type=float, default=None, help="fps de trabajo/salida (default: el del archivo)")
    parser.add_argument("--armature", default=None)
    parser.add_argument("--action", action="append", default=[], help="Nombre de Action (repetible). Default: todas las del rig")
    parser.add_argument("--preset", default="default")
    parser.add_argument("--ground-speed", default=None)
    parser.add_argument("--speed-threshold", type=float, default=None)
    parser.add_argument("--height-threshold", type=float, default=None)
    parser.add_argument("--sigma", type=float, default=None, help="Sigma del suavizado (frames)")
    parser.add_argument("--loop", default=None, help="auto|true|false")
    parser.add_argument("--legs", default=None, help="JSON con cadenas de pierna (rigs no base)")
    parser.add_argument("--save-blend", default=None)
    parser.add_argument("--export", action="store_true", help="Exportar FBX + manifest al terminar")
    parser.add_argument("--id", default=None, help="AnimId (si la Action no tiene metadata)")
    parser.add_argument("--category", default=None)
    parser.add_argument("--root-motion", default=None)
    parser.add_argument("--out", default=None)
    parser.add_argument("--report", default=None, help="Escribir estadisticas JSON")
    args = av.parse_args(parser)

    overrides = {"foot_lock": {}, "smooth": {}}
    if args.ground_speed is not None:
        overrides["foot_lock"]["ground_speed"] = args.ground_speed if args.ground_speed == "auto" else float(args.ground_speed)
    if args.speed_threshold is not None:
        overrides["foot_lock"]["speed_threshold"] = args.speed_threshold
    if args.height_threshold is not None:
        overrides["foot_lock"]["height_threshold"] = args.height_threshold
    if args.sigma is not None:
        overrides["smooth"]["sigma_frames"] = args.sigma
        overrides["smooth"]["location_sigma_frames"] = args.sigma
    if args.legs:
        overrides["foot_lock"]["legs"] = av.load_json(av.resolve_path(args.legs))
    if args.loop is not None:
        overrides["loop"] = args.loop
    cfg = load_preset(args.preset, overrides)

    if args.input:
        path = av.resolve_path(args.input)
        if not path.lower().endswith(".blend"):
            av.reset_scene()
        arms = av.import_file(path, fps=args.fps)
        if not arms:
            av.fail("Sin armature en %s" % path)
    arm = av.find_armature(args.armature)
    actions = [bpy.data.actions[a] for a in args.action] if args.action else []
    if not actions:
        ad = arm.animation_data
        marked = [a for a in bpy.data.actions if "av_id" in a.keys()]
        actions = marked or ([ad.action] if ad and ad.action else [])
    if not actions:
        av.fail("No hay Actions para limpiar")

    report = {}
    cleaned = []
    for act in actions:
        if args.id and len(actions) == 1 and "av_id" not in act.keys():
            cat = av.validate_category(args.category or "Locomotion")
            av.set_anim_metadata(act, args.id, cat, is_loop(act, cfg.get("loop", "auto")),
                                 av.str2bool(args.root_motion or False), av.scene_fps(),
                                 os.path.basename(args.input or bpy.data.filepath))
        new_act, stats = clean_action(arm, act, cfg)
        cleaned.append(new_act)
        report[new_act.name] = stats
        av.log("Limpio %s: %s" % (new_act.name, stats))

    if args.report:
        av.save_json(av.resolve_path(args.report), report)
    if args.save_blend:
        bpy.ops.wm.save_as_mainfile(filepath=av.resolve_path(args.save_blend))
    if args.export:
        import batch_export_fbx as bx
        export_root = av.resolve_path(args.out) if args.out else av.EXPORT_ROOT
        settings = bx.load_export_settings()
        entries = []
        for act in cleaned:
            meta = av.get_anim_metadata(act)
            if not meta["category"]:
                av.warn("%s sin categoria: usar --id/--category; no se exporta" % act.name)
                continue
            rel = av.anim_rel_path(meta["category"], meta["id"])
            fps = meta["fps"] or av.scene_fps()
            s, e = bx.export_action_fbx(arm, act, os.path.join(export_root, rel), settings, fps=fps)
            entries.append(av.make_manifest_entry(meta["id"], meta["category"], rel, e - s + 1, fps, meta["loop"],
                                                  meta["root_motion"], export_root, "clean_animation"))
        if entries:
            av.update_manifest(entries, av.manifest_path(export_root))


if __name__ == "__main__":
    main()
