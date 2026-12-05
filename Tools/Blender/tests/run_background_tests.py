# American Vice - pruebas del pipeline de Blender en modo background (P14).
#
# Uso:
#   D:\Blender\blender.exe --background --factory-startup --python-exit-code 1 \
#       --python Tools/Blender/tests/run_background_tests.py -- [--out C:/tmp/av_blender_tests] [--only skeleton,procedural]
# Escribe todo en una carpeta temporal (no toca Art/Export). Codigo de salida 1 si alguna prueba falla.

import json
import math
import os
import random
import sys
import tempfile
import time
import traceback

TESTS_DIR = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(TESTS_DIR))

import bpy  # noqa: E402
from mathutils import Matrix, Quaternion, Vector  # noqa: E402

import av_common as av  # noqa: E402
import batch_export_fbx as bx  # noqa: E402
import clean_animation as ca  # noqa: E402
import generate_procedural as gp  # noqa: E402
import generate_test_vehicle as gv  # noqa: E402
import retarget_to_base as rt  # noqa: E402

RESULTS = []
OUT_DIR = None


class TestFailure(Exception):
    pass


def check(cond, msg):
    if not cond:
        raise TestFailure(msg)


def quat_angle(a, b):
    """Angulo entre orientaciones (ignora el signo del cuaternion)."""
    d = min(1.0, abs(a.normalized().dot(b.normalized())))
    return 2.0 * math.acos(d)


def matrix_close(a, b, tol=1e-4):
    return all(abs(a[i][j] - b[i][j]) < tol for i in range(4) for j in range(4))


def fresh_procedural(only=None):
    av.reset_scene()
    cfg = av.load_config("procedural_anims.json")
    arm, generated = gp.generate(cfg, set(only) if only else None)
    return arm, {a.name: (a, d) for a, d in generated}


# --------------------------------------------------------------------------------------------

def test_skeleton():
    av.reset_scene()
    arm = av.build_base_armature()
    names = set(arm.data.bones.keys())
    expected = set(av.expected_base_bone_names())
    check(names == expected, "Huesos distintos al contrato: faltan %s, sobran %s" % (expected - names, names - expected))
    parents = {"pelvis": "root", "spine_01": "pelvis", "spine_05": "spine_04", "neck_01": "spine_05", "head": "neck_02",
               "clavicle_l": "spine_05", "upperarm_r": "clavicle_r", "hand_l": "lowerarm_l", "thigh_l": "pelvis",
               "calf_r": "thigh_r", "foot_l": "calf_l", "ball_r": "foot_r", "ik_foot_root": "root",
               "ik_foot_l": "ik_foot_root", "ik_hand_root": "root", "ik_hand_gun": "ik_hand_root",
               "ik_hand_l": "ik_hand_gun", "ik_hand_r": "ik_hand_gun", "index_01_l": "hand_l", "thumb_03_r": "thumb_02_r"}
    for b, p in parents.items():
        got = arm.data.bones[b].parent.name if arm.data.bones[b].parent else None
        check(got == p, "Padre de %s = %s (esperado %s)" % (b, got, p))
    check(arm.data.bones["root"].parent is None, "root debe ser raiz")
    # Lado izquierdo en +X, personaje mirando -Y, pies en el piso.
    check(arm.data.bones["hand_l"].head_local.x > 0.3, "hand_l debe estar en +X")
    check(arm.data.bones["ball_l"].head_local.y < arm.data.bones["foot_l"].head_local.y, "Los pies deben mirar a -Y")
    head_top = arm.data.bones["head"].tail_local.z
    check(1.6 < head_top < 1.95, "Altura fuera de rango: %.3f" % head_top)
    # FK propia == evaluacion de Blender.
    rig = av.Rig(arm)
    rnd = random.Random(7)
    basis = {}
    for pb in arm.pose.bones:
        pb.rotation_quaternion = Quaternion((1.0, rnd.uniform(-.3, .3), rnd.uniform(-.3, .3), rnd.uniform(-.3, .3))).normalized()
        if pb.name in ("root", "pelvis"):
            pb.location = Vector((rnd.uniform(-.1, .1), rnd.uniform(-.1, .1), rnd.uniform(-.1, .1)))
        basis[pb.name] = pb.matrix_basis.copy()
    bpy.context.view_layer.update()
    pose = rig.fk(basis)
    for pb in arm.pose.bones:
        check(matrix_close(pose[pb.name], pb.matrix, 1e-4), "FK distinta en %s" % pb.name)
    return "%d huesos, jerarquia y FK OK" % len(names)


def test_procedural():
    arm, gen = fresh_procedural()
    check(len(gen) >= 8, "Se esperaban >= 8 animaciones, hay %d" % len(gen))
    msgs = []
    rig = av.Rig(arm)
    for name, (action, d) in gen.items():
        meta = av.get_anim_metadata(action)
        check(meta["id"] == name and meta["category"] == d["category"], "Metadata incorrecta en %s" % name)
        s, e = av.action_frame_range(action)
        check(s == 0 and e > 5, "Rango invalido en %s: %d-%d" % (name, s, e))
        if d.get("loop"):
            av.assign_action(arm, action)
            poses, _w = av.sample_pose(arm, [s, e], visual=False)
            for bone in ("pelvis", "thigh_l", "upperarm_r", "head", "foot_r"):
                ang = quat_angle(poses[0][bone].to_quaternion(), poses[1][bone].to_quaternion())
                check(ang < 1e-3, "%s no cierra el loop en %s (%.5f rad)" % (name, bone, ang))
    for name in ("A_Loco_Idle", "A_Loco_Walk_Fwd", "A_Loco_Jog_Fwd", "A_Loco_Sprint_Fwd", "A_Social_Wave",
                 "A_Social_Point", "A_Social_Shrug", "A_Phone_Text_Idle", "A_Phone_Take_Out", "A_Phone_Put_Away"):
        check(name in gen, "Falta %s (nombre del catalogo de P15)" % name)
    check("A_Loco_Walk_Fwd_InPlace" not in gen, "Las variantes deshabilitadas no deben generarse por defecto")
    # Pies sin deslizar con root motion (pie apoyado quieto en el mundo).
    for name in ("A_Loco_Walk_Fwd", "A_Loco_Jog_Fwd", "A_Loco_Sprint_Fwd"):
        action, d = gen[name]
        slide = ca.foot_slide_metric(arm, action, ground_speed=0.0, height_thr=0.02, fps=d.get("fps", 30))
        msgs.append("%s slide=%.3f m/s" % (name, slide))
        check(slide < 0.12, "%s: pies deslizan %.3f m/s" % (name, slide))
    # Root motion: el root avanza velocidad*duracion hacia -Y.
    action, d = gen["A_Loco_Walk_Fwd"]
    s, e = av.action_frame_range(action)
    av.assign_action(arm, action)
    poses, _w = av.sample_pose(arm, [s, e])
    dist =(poses[1]["root"].translation - poses[0]["root"].translation)
    expected = d["speed"] * (e - s) / float(d.get("fps", 30))
    check(abs(-dist.y - expected) < 0.01 and abs(dist.x) < 1e-4, "Root motion: %.3f esperado %.3f" % (-dist.y, expected))
    # Huesos IK copian pies/manos.
    poses, _w = av.sample_pose(arm, [5], visual=True)
    for ik, src in av.IK_SYNC.items():
        check(matrix_close(poses[0][ik], poses[0][src], 1e-3), "%s no sigue a %s" % (ik, src))
    # Gestos: mano derecha arriba de la cabeza al saludar; mano adelante al senalar.
    av.assign_action(arm, gen["A_Social_Wave"][0])
    p, _w = av.sample_pose(arm, [34])
    check(p[0]["hand_r"].translation.z > p[0]["head"].translation.z, "A_Social_Wave: la mano no sube")
    av.assign_action(arm, gen["A_Social_Point"][0])
    p, _w = av.sample_pose(arm, [30])
    check(p[0]["index_03_r"].translation.y < -0.45, "A_Social_Point: el indice no apunta adelante")
    av.assign_action(arm, gen["A_Phone_Text_Idle"][0])
    p, _w = av.sample_pose(arm, [10])
    hand = p[0]["hand_r"].translation
    check(hand.y < -0.15 and hand.z > 1.0, "A_Phone_Text_Idle: el telefono no esta frente al pecho (%s)" % (hand,))
    # Pies en el piso durante gestos.
    check(abs(p[0]["foot_l"].translation.z - rig.rest["foot_l"].translation.z) < 0.01, "Pies no apoyados en gesto")
    return "; ".join(msgs)


def test_clean():
    arm, gen = fresh_procedural(["A_Loco_Walk_Fwd_InPlace"])
    action, d = gen["A_Loco_Walk_Fwd_InPlace"]
    fps = d.get("fps", 30)
    speed = d["speed"]
    rig = av.Rig(arm)
    # El ciclo in-place generado no desliza (compensando la velocidad del suelo).
    base_slide = ca.foot_slide_metric(arm, action, ground_speed=speed, height_thr=0.02, fps=fps)
    check(base_slide < 0.12, "Ciclo in-place desliza %.3f m/s" % base_slide)
    s, e = av.action_frame_range(action)
    poses, _w = av.sample_pose(arm, range(s, e + 1))
    basis = av.poses_to_basis(rig, poses)
    # Corromper: ruido en rotaciones, un pico y deriva lateral de la pelvis (pies deslizan).
    rnd = random.Random(3)
    n = len(basis)
    for i, b in enumerate(basis):
        for bone in ("spine_02", "spine_04", "upperarm_l", "lowerarm_r", "head"):
            noise = Quaternion((1.0, rnd.uniform(-.02, .02), rnd.uniform(-.02, .02), rnd.uniform(-.02, .02))).normalized()
            b[bone] = b[bone] @ noise.to_matrix().to_4x4()
        off = math.sin(2.0 * math.pi * i / (n - 1)) * 0.06
        b["pelvis"].translation.x += off
    basis[10]["head"] = basis[10]["head"] @ Quaternion((0, 0, 1), math.radians(45)).to_matrix().to_4x4()
    basis[-1] = {k: v.copy() for k, v in basis[0].items()}
    rec = av.ActionRecorder(arm, "Test_Dirty", 0)
    rec.add_all(basis)
    dirty = rec.write()
    av.set_anim_metadata(dirty, "Test_Dirty", "Locomotion", True, False, fps)
    before = ca.foot_slide_metric(arm, dirty, ground_speed=speed, height_thr=0.02, fps=fps)
    cfg = ca.load_preset("default", {"foot_lock": {"ground_speed": "auto"}})
    cleaned, stats = ca.clean_action(arm, dirty, cfg, fps=fps)
    after = ca.foot_slide_metric(arm, cleaned, ground_speed=speed, height_thr=0.02, fps=fps)
    check(stats.get("spikes_fixed", 0) >= 1, "No se detecto el pico")
    p, _w = av.sample_pose(arm, [9, 10, 11], visual=False)
    jump = quat_angle(p[0]["head"].to_quaternion(), p[1]["head"].to_quaternion())
    check(math.degrees(jump) < 10.0, "El pico sigue (%.1f grados)" % math.degrees(jump))
    gs = stats["foot_lock"]["ground_speed"]
    check(abs(gs - speed) < 0.35, "Velocidad de suelo estimada %.2f (real %.2f)" % (gs, speed))
    check(after < before * 0.6, "Deslizamiento no mejora: antes %.3f despues %.3f" % (before, after))
    check(av.get_anim_metadata(cleaned)["id"] == "Test_Dirty", "Se perdio la metadata")
    return "slide %.3f -> %.3f m/s, suelo estimado %.2f m/s, stats=%s" % (before, after, gs, stats["foot_lock"])


def build_mixamo_like_source():
    """Rig fuente sintetico: proporciones distintas, T-pose, nombres estilo Mixamo, objeto desplazado/escalado."""
    params = av.skeleton_params({"arm_down_angle_deg": 0.0, "thigh_length": 0.5, "calf_length": 0.47,
                                 "upperarm_length": 0.31, "spine_lengths": [0.08, 0.08, 0.09, 0.09, 0.1]})
    src = av.build_base_armature(params, name="Src")
    cfg = av.load_config("procedural_anims.json")
    defs = {d["id"]: d for d in gp.expand_definitions(cfg)}
    rig = av.Rig(src)
    frames = gp.gen_locomotion(rig, defs["A_Loco_Walk_Fwd_InPlace"], cfg["poses"], 30.0)
    rec = av.ActionRecorder(src, "SrcWalk", 1)
    rec.add_all(frames)
    act = rec.write()
    bm = rt.load_bone_map("mixamo_style")
    for tgt, srcname in bm["bones"].items():
        if tgt in src.data.bones:
            src.data.bones[tgt].name = "mixamorig:" + srcname
    src.location = (2.0, 0.5, 0.0)
    src.rotation_euler = (0.0, 0.0, math.radians(90.0))  # mira hacia +X: el retarget debe re-orientarlo
    src.scale = (1.05, 1.05, 1.05)
    bpy.context.view_layer.update()
    return src, act


def test_retarget():
    av.reset_scene()
    src, act = build_mixamo_like_source()
    bm = rt.auto_bone_map(src)
    check(bm["name"] == "mixamo_style", "Deteccion de mapa: %s" % bm["name"])
    mapping, root = rt.resolve_map(bm, src)
    check(len(mapping) >= 20, "Pocos huesos mapeados: %d" % len(mapping))
    tgt = av.build_base_armature()
    s, e = av.action_frame_range(act)
    frames = list(range(s, e + 1))
    basis_frames = rt.retarget_action(src, tgt, mapping, root, frames, {"align": "direction", "root_motion": "none"})
    rec = av.ActionRecorder(tgt, "Retargeted", 0)
    rec.add_all(basis_frames)
    out = rec.write()
    av.assign_action(src, act)
    worst = 0.0
    unrot = Matrix.Rotation(-src.rotation_euler.z, 3, 'Z')
    min_ankle = 10.0
    for i, f in enumerate(frames[::4]):
        bpy.context.scene.frame_set(f)
        sp = {b.name: src.matrix_world @ b.matrix for b in src.pose.bones}
        av.assign_action(tgt, out)
        bpy.context.scene.frame_set(f - s)
        tp = {b.name: tgt.matrix_world @ b.matrix for b in tgt.pose.bones}
        for t in ("thigh_l", "calf_r", "upperarm_l", "lowerarm_r", "spine_05", "head", "clavicle_l"):
            ds = unrot @ sp[mapping[t]].to_3x3().normalized().col[1]
            dt = tp[t].to_3x3().normalized().col[1]
            worst = max(worst, math.degrees(ds.angle(dt)))
        min_ankle = min(min_ankle, tp["foot_l"].translation.z, tp["foot_r"].translation.z)
        av.assign_action(src, act)
    rest_ankle = tgt.data.bones["foot_l"].head_local.z
    check(worst < 2.0, "Direccion de huesos difiere hasta %.2f grados" % worst)
    check(abs(min_ankle - rest_ankle) < 0.02, "Pies fuera del piso: tobillo min %.3f (reposo %.3f)" % (min_ankle, rest_ankle))
    return "%d huesos mapeados, error max de direccion %.3f grados, tobillo min %.3f m" % (len(mapping), worst, min_ankle)


def test_export_and_manifest():
    arm, gen = fresh_procedural(["A_Loco_Walk_Fwd", "A_Social_Shrug"])
    settings = bx.load_export_settings()
    export_root = os.path.join(OUT_DIR, "export")
    entries = []
    for name, (action, d) in gen.items():
        rel = av.anim_rel_path(d["category"], name)
        start, end = bx.export_action_fbx(arm, action, os.path.join(export_root, rel), settings, fps=d.get("fps", 30))
        entries.append(av.make_manifest_entry(name, d["category"], rel, end - start + 1, d.get("fps", 30),
                                              d.get("loop", False), d.get("root_motion", False), export_root, "test"))
    bx.ensure_base_skeleton_fbx(export_root, settings, force=True)
    mpath = av.manifest_path(export_root)
    av.update_manifest(entries, mpath, replace=True)
    data = json.load(open(mpath, encoding="utf-8"))
    check(isinstance(data, list) and len(data) == 2, "Manifest con %s entradas" % len(data))
    for e in data:
        for k, typ in (("id", str), ("category", str), ("file", str), ("frames", int), ("fps", (int, float)),
                       ("loop", bool), ("root_motion", bool)):
            check(isinstance(e.get(k), typ), "Manifest: campo %s invalido en %s" % (k, e))
        check(e["category"] in av.ANIM_CATEGORIES, "Categoria invalida %s" % e["category"])
        check(e["file"] == "Animations/%s/%s.fbx" % (e["category"], e["id"]), "Ruta de archivo: %s" % e["file"])
        check(os.path.exists(os.path.join(export_root, e["file"])), "No existe %s" % e["file"])
    # Reimportar y verificar huesos/frames.
    walk = next(e for e in data if e["id"] == "A_Loco_Walk_Fwd")
    av.reset_scene()
    arms = av.import_file(os.path.join(export_root, walk["file"]))
    check(len(arms) == 1, "El FBX debe tener 1 armature, tiene %d" % len(arms))
    names = set(arms[0].data.bones.keys())
    expected = set(av.expected_base_bone_names())
    check(names == expected, "Huesos del FBX: faltan %s, sobran %s" % (expected - names, names - expected))
    check(not any(n.endswith("_end") for n in names), "Hay leaf bones")
    act = arms[0].animation_data.action
    s, e = av.action_frame_range(act)
    check(e - s + 1 == walk["frames"], "Frames reimportados %d != %d" % (e - s + 1, walk["frames"]))
    # Esqueleto con malla.
    av.reset_scene()
    before = set(o.name for o in bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=os.path.join(export_root, av.SKELETON_FBX_REL))
    new = [o for o in bpy.data.objects if o.name not in before]
    check(any(o.type == 'MESH' for o in new) and any(o.type == 'ARMATURE' for o in new), "SK_AV_Base incompleto")
    return "manifest OK, FBX reimportado (%d huesos, %d frames)" % (len(names), walk["frames"])


def test_batch_cli_scene():
    """Exportacion por lote desde un .blend con Actions marcadas (camino de batch_export_fbx)."""
    arm, gen = fresh_procedural(["A_Social_Wave", "A_Phone_Take_Out"])
    blend = os.path.join(OUT_DIR, "batch_src.blend")
    bpy.ops.wm.save_as_mainfile(filepath=blend)
    bpy.ops.wm.open_mainfile(filepath=blend)
    export_root = os.path.join(OUT_DIR, "export_batch")
    entries = bx.export_scene_actions(export_root, bx.load_export_settings(), category="Phone")
    check(len(entries) == 1 and entries[0]["id"] == "A_Phone_Take_Out", "Filtro por categoria: %s" % [e["id"] for e in entries])
    check(os.path.exists(os.path.join(export_root, entries[0]["file"])), "No se exporto el FBX")
    return "lote desde .blend OK"


def test_vehicle():
    av.reset_scene()
    cfg = av.load_config("test_vehicle.json")
    arm, ob = gv.build_vehicle(cfg)
    check(set(arm.data.bones.keys()) == set(gv.VEHICLE_BONES), "Huesos del auto: %s" % sorted(arm.data.bones.keys()))
    keys = [k.name for k in ob.data.shape_keys.key_blocks[1:]]
    check(keys == list(gv.DAMAGE_KEYS), "Shape keys: %s" % keys)
    for k in ob.data.shape_keys.key_blocks[1:]:
        moved = sum(1 for a, b in zip(k.data, ob.data.shape_keys.key_blocks[0].data) if (a.co - b.co).length > 1e-4)
        check(moved > 10, "%s no deforma (%d vertices)" % (k.name, moved))
    for v in ob.data.vertices:
        check(len(v.groups) == 1 and abs(v.groups[0].weight - 1.0) < 1e-6, "Vertice %d con pesos invalidos" % v.index)
    vert_count = len(ob.data.vertices)
    path = os.path.join(OUT_DIR, "export", av.VEHICLE_FBX_REL)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    av.select_only([arm, ob], active=arm)
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True,
                             **bx.fbx_options(bx.load_export_settings(), "vehicle"))
    av.reset_scene()
    bpy.ops.import_scene.fbx(filepath=path)
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    check(meshes and meshes[0].data.shape_keys and len(meshes[0].data.shape_keys.key_blocks) == 6,
          "Shape keys no sobreviven al FBX")
    return "%d vertices, %d shape keys, FBX OK" % (vert_count, len(keys))


TESTS = [
    ("skeleton", test_skeleton),
    ("procedural", test_procedural),
    ("clean", test_clean),
    ("retarget", test_retarget),
    ("export", test_export_and_manifest),
    ("batch", test_batch_cli_scene),
    ("vehicle", test_vehicle),
]


def main():
    global OUT_DIR
    parser = av.new_arg_parser("Pruebas del pipeline de Blender de American Vice")
    parser.add_argument("--out", default=None)
    parser.add_argument("--only", default="")
    parser.add_argument("--report", default=None, help="JSON de resultados")
    args = av.parse_args(parser)
    OUT_DIR = av.resolve_path(args.out) if args.out else tempfile.mkdtemp(prefix="av_blender_tests_")
    os.makedirs(OUT_DIR, exist_ok=True)
    only = set(x.strip() for x in args.only.split(",") if x.strip())
    failed = 0
    for name, fn in TESTS:
        if only and name not in only:
            continue
        t0 = time.time()
        try:
            msg = fn()
            RESULTS.append({"test": name, "ok": True, "message": msg, "seconds": round(time.time() - t0, 2)})
            av.log("PASS %-11s %s (%.1fs)" % (name, msg, time.time() - t0))
        except Exception as exc:  # noqa
            failed += 1
            tb = traceback.format_exc()
            RESULTS.append({"test": name, "ok": False, "message": str(exc), "trace": tb,
                            "seconds": round(time.time() - t0, 2)})
            av.log("FAIL %-11s %s" % (name, exc))
            print(tb, flush=True)
    av.log("Resultado: %d/%d OK. Salida en %s" % (len(RESULTS) - failed, len(RESULTS), OUT_DIR))
    if args.report:
        av.save_json(av.resolve_path(args.report), RESULTS)
    if failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
