# American Vice - retarget al esqueleto base compatible con SK_Mannequin (P14).
#
# Toma una animacion de cualquier rig humanoide (.fbx/.bvh/.glb/.blend) y la transfiere al esqueleto base
# (root, pelvis, spine_01..05, neck_01/02, head, clavicle/upperarm/lowerarm/hand + dedos, thigh/calf/foot/ball,
# ik_foot_*, ik_hand_*). Metodo: rotaciones en espacio mundo como delta desde la pose de reposo, con
# alineacion previa de la direccion de cada hueso (corrige T-pose vs A-pose). La traslacion de la pelvis
# se escala por la relacion de alturas de cadera. Root motion: none | extract (XY de la pelvis al hueso root) | source.
# Despues se puede limpiar (pies) con --clean <preset> y exportar con --export.
#
# Uso:
#   D:\Blender\blender.exe --background --python-exit-code 1 --python Tools/Blender/retarget_to_base.py -- \
#       --input C:/capturas/caminar.bvh --id Loco_Walk_Mocap --category Locomotion [--loop true]
#       [--map auto|mixamo_style|bvh_cmu_style|rigify_deform|ue_names|ruta.json] [--root-motion none|extract|source]
#       [--in-place] [--scale auto|1.0] [--align direction|none] [--relax-fingers] [--clean default] [--export]
#       [--action NombreTake | --all-actions] [--save-blend out.blend]

import math
import os
import sys

sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402
from mathutils import Matrix, Quaternion, Vector  # noqa: E402

import av_common as av  # noqa: E402

BONE_MAPS_DIR = os.path.join(av.CONFIG_DIR, "bone_maps")


# --------------------------------------------------------------------------------------------
# Mapas de huesos

def _norm(name, strip_ns, ci):
    if strip_ns and ":" in name:
        name = name.split(":")[-1]
    return name.lower() if ci else name


def load_bone_map(path_or_name):
    path = path_or_name
    if not os.path.exists(path):
        cand = os.path.join(BONE_MAPS_DIR, path_or_name if path_or_name.endswith(".json") else path_or_name + ".json")
        path = cand if os.path.exists(cand) else av.resolve_path(path_or_name)
    data = av.load_json(path)
    bones = dict(data.get("bones", {}))
    if data.get("identity"):
        for n in av.expected_base_bone_names():
            if n not in av.IK_BONES and n != av.ROOT:
                bones.setdefault(n, n)
    # Completar el lado derecho desde el izquierdo.
    for tgt, src in list(bones.items()):
        if av.side_of(tgt) == "l":
            rt = av.mirror_name(tgt)
            if rt not in bones:
                rs = src
                for a, b in data.get("mirror_replace", []):
                    rs = rs.replace(a, b)
                if rs != src or data.get("identity"):
                    bones[rt] = rs if not data.get("identity") else rt
    data["bones"] = bones
    data.setdefault("name", os.path.splitext(os.path.basename(path))[0])
    return data


def resolve_map(bone_map, src_arm):
    """Devuelve {target: nombre_real_en_source} con los huesos que existen en el rig fuente."""
    strip = bone_map.get("strip_namespace", True)
    ci = bone_map.get("case_insensitive", True)
    lookup = {_norm(b.name, strip, ci): b.name for b in src_arm.data.bones}
    out = {}
    for tgt, src in bone_map["bones"].items():
        if not src:
            continue
        real = lookup.get(_norm(src, strip, ci))
        if real:
            out[tgt] = real
    root = bone_map.get("root")
    root_real = lookup.get(_norm(root, strip, ci)) if root else None
    return out, root_real


def auto_bone_map(src_arm):
    best, best_score = None, 0
    for fn in sorted(os.listdir(BONE_MAPS_DIR)):
        if not fn.endswith(".json"):
            continue
        bm = load_bone_map(os.path.join(BONE_MAPS_DIR, fn))
        resolved, _r = resolve_map(bm, src_arm)
        if len(resolved) > best_score:
            best, best_score = bm, len(resolved)
    if best is None or best_score < 6:
        raise ValueError("No se reconoce el rig fuente (ningun mapa con >= 6 huesos). Usar --map con un JSON propio.")
    av.log("Mapa de huesos detectado: %s (%d huesos)" % (best["name"], best_score))
    return best


# --------------------------------------------------------------------------------------------

def _rot(m):
    return m.to_3x3().normalized().to_quaternion()


def _snap_axis(v):
    """Eje principal (+-X/Y/Z) mas cercano a v."""
    i = max(range(3), key=lambda k: abs(v[k]))
    out = Vector((0.0, 0.0, 0.0))
    out[i] = 1.0 if v[i] >= 0 else -1.0
    return out


def source_orientation(samples, mapping, tgt_rest_w, facing="auto"):
    """Matriz 4x4 que lleva el rig fuente a 'arriba = +Z' y al mismo frente que el esqueleto base.
    Usa promedios sobre el clip (no la pose de reposo, que en FBX de animacion suele ser el primer frame)."""
    up_z = Vector((0.0, 0.0, 1.0))
    if facing in (None, "none"):
        return Matrix.Identity(4)
    if facing != "auto":
        return Matrix.Rotation(math.radians(float(facing)), 4, 'Z')
    pelvis = mapping[av.PELVIS]
    top = mapping.get(av.HEAD) or mapping.get("neck_01") or mapping.get("spine_05")
    left = Vector((0.0, 0.0, 0.0))
    up = Vector((0.0, 0.0, 0.0))
    for m in samples:
        left += m[mapping["thigh_l"]].translation - m[mapping["thigh_r"]].translation
        if top:
            up += m[top].translation - m[pelvis].translation
    tilt = Matrix.Identity(4)
    if up.length > 1e-5:
        snapped = _snap_axis(up)
        if snapped.dot(up_z) < 0.99:
            tilt = snapped.rotation_difference(up_z).to_matrix().to_4x4()
            av.log("Rig fuente con 'arriba' = %s: se corrige a +Z" % (tuple(int(c) for c in snapped),))
    left = tilt.to_3x3() @ left
    left.z = 0.0
    tl = tgt_rest_w["thigh_l"].translation - tgt_rest_w["thigh_r"].translation
    tl.z = 0.0
    yaw = 0.0
    if left.length > 1e-5 and tl.length > 1e-5:
        f_s = left.normalized().cross(up_z)
        f_t = tl.normalized().cross(up_z)
        yaw = math.atan2(f_s.cross(f_t).z, f_s.dot(f_t))
        if abs(yaw) > 1e-3:
            av.log("Rig fuente girado %.1f grados para alinear el frente" % math.degrees(yaw))
    return Matrix.Rotation(yaw, 4, 'Z') @ tilt


def retarget_action(src_arm, tgt_arm, mapping, src_root, frames, opts):
    """Devuelve lista de basis por frame para tgt_arm. 'frames' puede tener frames fraccionarios
    (remuestreo a otro fps)."""
    rig = av.Rig(tgt_arm)
    scene = bpy.context.scene
    scene.frame_set(int(math.floor(frames[0])))
    ws = src_arm.matrix_world.copy()
    wt = tgt_arm.matrix_world.copy()
    wt_rot_inv = _rot(wt).inverted()

    src_rest_w = {s: ws @ src_arm.data.bones[s].matrix_local for s in set(mapping.values())}
    if src_root:
        src_rest_w[src_root] = ws @ src_arm.data.bones[src_root].matrix_local
    tgt_rest_w = {t: wt @ rig.rest[t] for t in mapping}

    # Pasada 1: muestrear el rig fuente (espacio mundo, sin corregir).
    samples = []
    for f in frames:
        fi = int(math.floor(f + 1e-6))
        scene.frame_set(fi, subframe=max(0.0, f - fi))
        w = src_arm.matrix_world
        samples.append({s: w @ src_arm.pose.bones[s].matrix for s in src_rest_w})

    # Orientacion: corregir eje arriba (archivos Y-up mal convertidos) y girar para mirar como el esqueleto base.
    face = source_orientation(samples, mapping, tgt_rest_w, opts.get("source_facing", "auto"))
    src_rest_w = {s: face @ m for s, m in src_rest_w.items()}
    samples = [{s: face @ m for s, m in mats.items()} for mats in samples]

    align = {}
    for t, s in mapping.items():
        if opts.get("align", "direction") == "direction" and t != av.ROOT:
            d_t = tgt_rest_w[t].to_3x3().normalized().col[1]
            d_s = src_rest_w[s].to_3x3().normalized().col[1]
            align[t] = d_t.rotation_difference(d_s)
        else:
            align[t] = Quaternion()

    pelvis_src = mapping.get(av.PELVIS)
    if not pelvis_src:
        raise ValueError("El mapa no resuelve 'pelvis' en el rig fuente")
    tgt_hip_rest = tgt_rest_w[av.PELVIS].translation.copy()

    def leg_length(rest, thigh, calf, foot):
        return ((rest[calf].translation - rest[thigh].translation).length +
                (rest[foot].translation - rest[calf].translation).length)

    scale = opts.get("scale", "auto")
    if scale in (None, "auto"):
        # Relacion de largo de piernas (robusto aunque la cadera del rig fuente este en el origen, ej. BVH).
        ls = sum(leg_length(src_rest_w, mapping["thigh_" + s], mapping["calf_" + s], mapping["foot_" + s])
                 for s in av.SIDES)
        lt = sum(leg_length(tgt_rest_w, "thigh_" + s, "calf_" + s, "foot_" + s) for s in av.SIDES)
        scale = (lt / ls) if ls > 1e-5 else 1.0
    scale = float(scale)
    av.log("Escala de traslacion: %.4f" % scale)

    src_rest_rot = {s: _rot(m) for s, m in src_rest_w.items()}
    tgt_rest_rot = {t: _rot(m) for t, m in tgt_rest_w.items()}

    # Pelvis (mundo): horizontal relativo al primer frame; vertical relativo al piso del rig fuente.
    n = len(frames)
    hips = [m[pelvis_src].translation.copy() for m in samples]
    ground = opts.get("source_ground", "auto")
    if ground in (None, "auto"):
        ankle_min = min(min(m[mapping["foot_l"]].translation.z, m[mapping["foot_r"]].translation.z) for m in samples)
        ground = ankle_min - (tgt_rest_w["foot_l"].translation.z - wt.translation.z) / scale
    ground = float(ground)
    p0 = hips[0]
    pelvis_w = [Vector((tgt_hip_rest.x + (h.x - p0.x) * scale, tgt_hip_rest.y + (h.y - p0.y) * scale,
                        wt.translation.z + (h.z - ground) * scale)) for h in hips]
    if opts.get("in_place"):
        drift = pelvis_w[-1] - pelvis_w[0]
        for i in range(n):
            t = i / float(max(1, n - 1))
            pelvis_w[i] = pelvis_w[i] - Vector((drift.x * t, drift.y * t, 0.0))
    root_mode = opts.get("root_motion", "none")
    root_w = []
    for i in range(n):
        if root_mode == "extract":
            root_w.append(Matrix.Translation(Vector((pelvis_w[i].x - tgt_hip_rest.x,
                                                      pelvis_w[i].y - tgt_hip_rest.y, 0.0))) @ (wt @ rig.rest[av.ROOT]))
        elif root_mode == "source" and src_root:
            m = samples[i][src_root]
            delta_rot = _rot(m) @ src_rest_rot[src_root].inverted()
            loc = (m.translation - src_rest_w[src_root].translation) * scale
            loc.z = 0.0 if opts.get("root_flat", True) else loc.z
            rr = (wt @ rig.rest[av.ROOT])
            root_w.append(Matrix.Translation(rr.translation + loc) @ delta_rot.to_matrix().to_4x4() @
                          _rot(rr).to_matrix().to_4x4())
        else:
            root_w.append(wt @ rig.rest[av.ROOT])

    relax = opts.get("relax_pose")
    out = []
    wt_inv = wt.inverted_safe()
    for i in range(n):
        mats = samples[i]
        overrides = {}
        basis = {}
        if relax:
            for name, q in relax.items():
                if name not in mapping and rig.has(name):
                    basis[name] = q.to_matrix().to_4x4()
        root_pose = wt_inv @ root_w[i]
        overrides[av.ROOT] = (lambda m: (lambda r, p, pf: m))(root_pose)
        for t, s in mapping.items():
            if t == av.ROOT:
                continue
            delta = _rot(mats[s]) @ src_rest_rot[s].inverted()
            tw = delta @ align[t] @ tgt_rest_rot[t]
            tp = (wt_rot_inv @ tw).to_matrix()
            if t == av.PELVIS:
                pos = wt_inv @ pelvis_w[i]
                overrides[t] = (lambda pos_, rot_: (lambda r, p, pf: av.compose(pos_, rot_)))(pos, tp)
            else:
                overrides[t] = (lambda rot_: (lambda r, p, pf: av.compose(pf.translation.copy(), rot_)))(tp)
        basis, pose = rig.solve(basis, overrides)
        rig.sync_ik_bones(basis, pose)
        out.append(basis)
    return out


def main():
    parser = av.new_arg_parser("Retarget de una animacion al esqueleto base (compatible con SK_Mannequin).")
    parser.add_argument("--input", default=None, help=".fbx/.bvh/.glb/.blend (sin esto: escena abierta)")
    parser.add_argument("--fps", type=float, default=None, help="fps de trabajo/salida (default: el del archivo)")
    parser.add_argument("--source-armature", default=None)
    parser.add_argument("--map", default="auto")
    parser.add_argument("--action", default=None, help="Action/take del rig fuente (default: la activa)")
    parser.add_argument("--all-actions", action="store_true", help="Retarget de todas las Actions del rig fuente")
    parser.add_argument("--id", default=None, help="AnimId de salida (default: nombre del archivo o de la Action)")
    parser.add_argument("--id-prefix", default="")
    parser.add_argument("--category", default="Locomotion")
    parser.add_argument("--loop", default="false")
    parser.add_argument("--root-motion", default="none", choices=["none", "extract", "source"])
    parser.add_argument("--in-place", action="store_true", help="Quitar la deriva horizontal de la pelvis")
    parser.add_argument("--scale", default="auto")
    parser.add_argument("--source-ground", default="auto", help="Altura del piso del rig fuente (m) o auto")
    parser.add_argument("--source-facing", default="auto", help="auto | none | grados de giro (yaw) del rig fuente")
    parser.add_argument("--align", default="direction", choices=["direction", "none"])
    parser.add_argument("--relax-fingers", action="store_true", help="Dedos no mapeados en pose relajada")
    parser.add_argument("--clean", default=None, help="Preset de clean_animation a aplicar despues")
    parser.add_argument("--export", action="store_true")
    parser.add_argument("--out", default=None)
    parser.add_argument("--save-blend", default=None)
    args = av.parse_args(parser)

    av.validate_category(args.category)
    if args.input:
        path = av.resolve_path(args.input)
        if not path.lower().endswith(".blend"):
            av.reset_scene()
        av.import_file(path, fps=args.fps)
    src = av.find_armature(args.source_armature)
    if src.name == av.ARMATURE_OBJECT_NAME:
        src.name = "AV_Source"
    bone_map = auto_bone_map(src) if args.map == "auto" else load_bone_map(args.map)
    mapping, src_root = resolve_map(bone_map, src)
    missing = [t for t in (av.PELVIS, "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_l", "foot_r") if t not in mapping]
    if missing:
        av.fail("Faltan huesos esenciales en el mapeo: %s" % ", ".join(missing))
    av.log("Huesos mapeados: %d (root fuente: %s)" % (len(mapping), src_root))

    tgt = av.build_base_armature()
    ad = src.animation_data
    if args.all_actions:
        src_bones = set(b.name for b in src.data.bones)
        actions = []
        for a in list(bpy.data.actions):
            av.assign_action(src, a)
            paths = [fc.data_path for fc in av.action_fcurves(src, a)]
            if any(p.startswith('pose.bones["') and p[12:].split('"]', 1)[0] in src_bones for p in paths):
                actions.append(a)
        if not actions:
            av.fail("No hay Actions compatibles con el rig fuente")
    else:
        act = bpy.data.actions.get(args.action) if args.action else (ad.action if ad else None)
        if act is None:
            av.fail("El rig fuente no tiene animacion (usar --action)")
        actions = [act]

    relax = None
    if args.relax_fingers:
        import generate_procedural as gp
        cfg = av.load_config("procedural_anims.json")
        relax = gp.resolve_pose(cfg.get("poses", {}), ["relaxed_hands"]).rot

    base_name = os.path.splitext(os.path.basename(args.input))[0] if args.input else None
    # El importador FBX puede imponer el fps del archivo: si se pide otro, se remuestrea.
    src_fps = av.scene_fps()
    out_fps = float(args.fps or src_fps)
    results = []
    for act in actions:
        av.assign_action(src, act)
        start, end = av.action_frame_range(act)
        count = int(round((end - start) * out_fps / src_fps)) + 1
        frames = [start + i * src_fps / out_fps for i in range(count)]
        anim_id = args.id if (args.id and len(actions) == 1) else args.id_prefix + (
            base_name if (base_name and len(actions) == 1) else act.name.split("|")[-1])
        anim_id = "".join(c if (c.isalnum() or c in "_-") else "_" for c in anim_id)
        opts = {"root_motion": args.root_motion, "in_place": args.in_place, "scale": args.scale,
                "align": args.align, "relax_pose": relax, "source_ground": args.source_ground,
                "source_facing": args.source_facing}
        basis_frames = retarget_action(src, tgt, mapping, src_root, frames, opts)
        rec = av.ActionRecorder(tgt, anim_id, start_frame=0)
        rec.add_all(basis_frames)
        new_act = rec.write()
        av.set_anim_metadata(new_act, anim_id, args.category, av.str2bool(args.loop), args.root_motion != "none",
                             out_fps, "retarget:%s" % (base_name or act.name))
        new_act.use_fake_user = True
        if args.clean:
            import clean_animation as ca
            new_act, stats = ca.clean_action(tgt, new_act, ca.load_preset(args.clean), fps=out_fps)
            av.log("Limpieza %s: %s" % (anim_id, stats))
        results.append(new_act)
        av.log("Retarget %s -> %s (%d frames)" % (act.name, anim_id, len(frames)))

    av.set_fps(bpy.context.scene, out_fps)
    if args.save_blend:
        bpy.ops.wm.save_as_mainfile(filepath=av.resolve_path(args.save_blend))
    if args.export:
        import batch_export_fbx as bx
        export_root = av.resolve_path(args.out) if args.out else av.EXPORT_ROOT
        settings = bx.load_export_settings()
        entries = []
        # El rig fuente no se exporta (use_selection solo toma el esqueleto base).
        for act in results:
            meta = av.get_anim_metadata(act)
            rel = av.anim_rel_path(meta["category"], meta["id"])
            s, e = bx.export_action_fbx(tgt, act, os.path.join(export_root, rel), settings, fps=meta["fps"])
            entries.append(av.make_manifest_entry(meta["id"], meta["category"], rel, e - s + 1, meta["fps"],
                                                  meta["loop"], meta["root_motion"], export_root, meta["source"]))
        bx.ensure_base_skeleton_fbx(export_root, settings)
        av.update_manifest(entries, av.manifest_path(export_root))


if __name__ == "__main__":
    main()
