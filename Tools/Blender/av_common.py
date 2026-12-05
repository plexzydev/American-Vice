# American Vice - utilidades comunes del pipeline de Blender (P14).
# Se importa desde los scripts de Tools/Blender. Probado con Blender 5.2 (Actions con slots/capas).
#
# Convenciones del esqueleto base (compatible en nombres y jerarquia con SK_Mannequin de UE5):
# - Unidades: metros. Z arriba. El personaje mira hacia -Y. Lado izquierdo (_l) = +X.
# - Ejes locales de hueso (Blender): Y a lo largo del hueso. Z = "frente" del hueso (adelante para casi todos,
#   arriba para pie/dedo del pie, palma para dedos de la mano). X = Y x Z.
#   Rotacion local +X: la punta del hueso va hacia su Z (flexion: columna hacia adelante, brazo hacia adelante,
#   rodilla hacia atras con signo negativo, dedos se cierran).
# - Espejo izquierda/derecha de rotaciones locales Euler XYZ: (x, -y, -z).

import argparse
import json
import math
import os
import sys
import time

import bpy
from mathutils import Euler, Matrix, Quaternion, Vector

# --------------------------------------------------------------------------------------------
# Rutas del proyecto

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
CONFIG_DIR = os.path.join(TOOLS_DIR, "config")
PROJECT_ROOT = os.path.abspath(os.path.join(TOOLS_DIR, "..", ".."))
EXPORT_ROOT = os.path.join(PROJECT_ROOT, "Art", "Export")
MANIFEST_NAME = "manifest.json"
SKELETON_FBX_REL = "Characters/SK_AV_Base.fbx"  # P15: retarget.source_mesh_fbx
VEHICLE_FBX_REL = "Vehicles/SK_AV_TestCar.fbx"

# Nombre del objeto armature: UE ignora un nodo raiz llamado "Armature" al importar FBX
# (asi el hueso raiz del esqueleto es "root" y no aparece un hueso extra).
ARMATURE_OBJECT_NAME = "Armature"

# Debe coincidir con EAVAnimCategory (P15, AVAnimCatalogRow.h).
ANIM_CATEGORIES = (
    "Locomotion", "Parkour", "Vehicle", "Melee", "Weapons", "Reactions", "Police", "Robbery",
    "Pedestrian", "Social", "Phone", "Arrest", "Loot", "Hideout", "Gang",
)

# --------------------------------------------------------------------------------------------
# Nombres de huesos del esqueleto base

ROOT = "root"
PELVIS = "pelvis"
SPINE = ("spine_01", "spine_02", "spine_03", "spine_04", "spine_05")
NECK = ("neck_01", "neck_02")
HEAD = "head"
SIDES = ("l", "r")
FINGERS = ("thumb", "index", "middle", "ring", "pinky")
FINGER_SEGMENTS = ("01", "02", "03")
IK_BONES = ("ik_foot_root", "ik_foot_l", "ik_foot_r", "ik_hand_root", "ik_hand_gun", "ik_hand_l", "ik_hand_r")
# Hueso IK -> hueso cuya transformacion copia (como el Mannequin).
IK_SYNC = {
    "ik_foot_l": "foot_l",
    "ik_foot_r": "foot_r",
    "ik_hand_gun": "hand_r",
    "ik_hand_l": "hand_l",
    "ik_hand_r": "hand_r",
}


def sided(base, side):
    return "%s_%s" % (base, side)


def finger_bone(finger, segment, side):
    return "%s_%s_%s" % (finger, segment, side)


def side_of(bone_name):
    if bone_name.endswith("_l"):
        return "l"
    if bone_name.endswith("_r"):
        return "r"
    return None


def mirror_name(bone_name):
    s = side_of(bone_name)
    if s == "l":
        return bone_name[:-2] + "_r"
    if s == "r":
        return bone_name[:-2] + "_l"
    return bone_name


def expected_base_bone_names(include_fingers=True):
    """Lista de huesos que debe tener el esqueleto base (contrato P14)."""
    names = [ROOT, PELVIS]
    names += list(SPINE) + list(NECK) + [HEAD]
    for s in SIDES:
        names += [sided("clavicle", s), sided("upperarm", s), sided("lowerarm", s), sided("hand", s)]
        if include_fingers:
            for f in FINGERS:
                for seg in FINGER_SEGMENTS:
                    names.append(finger_bone(f, seg, s))
        names += [sided("thigh", s), sided("calf", s), sided("foot", s), sided("ball", s)]
    names += list(IK_BONES)
    return names


# --------------------------------------------------------------------------------------------
# Log, argumentos y configuracion

def log(msg):
    print("[AV] " + str(msg), flush=True)


def warn(msg):
    print("[AV][WARN] " + str(msg), flush=True)


def fail(msg, code=1):
    print("[AV][ERROR] " + str(msg), flush=True)
    sys.exit(code)


def script_argv():
    """Argumentos despues de '--' (Blender ignora los que siguen)."""
    if "--" in sys.argv:
        return sys.argv[sys.argv.index("--") + 1:]
    return []


def parse_args(parser):
    return parser.parse_args(script_argv())


def resolve_path(path, base=None):
    """Rutas relativas se resuelven contra la raiz del proyecto (o 'base')."""
    if path is None:
        return None
    path = os.path.expandvars(os.path.expanduser(path))
    if os.path.isabs(path):
        return os.path.normpath(path)
    return os.path.normpath(os.path.join(base or PROJECT_ROOT, path))


def load_json(path):
    with open(path, "r", encoding="utf-8") as fh:
        return json.load(fh)


def save_json(path, data):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(data, fh, indent=2, ensure_ascii=False)
        fh.write("\n")
    os.replace(tmp, path)


def load_config(name_or_path):
    """Carga un JSON de Tools/Blender/config (por nombre) o una ruta explicita."""
    path = name_or_path
    if not os.path.isabs(path) and not os.path.exists(path):
        candidate = os.path.join(CONFIG_DIR, name_or_path)
        if os.path.exists(candidate):
            path = candidate
        else:
            path = resolve_path(name_or_path)
    if not os.path.exists(path):
        raise FileNotFoundError("Config no encontrada: %s" % name_or_path)
    return load_json(path)


def deep_merge(base, override):
    """Mezcla recursiva de dicts (override gana). No modifica las entradas."""
    out = dict(base)
    for k, v in (override or {}).items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = deep_merge(out[k], v)
        else:
            out[k] = v
    return out


def validate_category(category):
    if category not in ANIM_CATEGORIES:
        raise ValueError("Categoria '%s' invalida. Validas (EAVAnimCategory): %s"
                         % (category, ", ".join(ANIM_CATEGORIES)))
    return category


def str2bool(v):
    if isinstance(v, bool):
        return v
    return str(v).strip().lower() in ("1", "true", "yes", "y", "si", "on")


# --------------------------------------------------------------------------------------------
# Escena

def ensure_fbx_addon():
    if hasattr(bpy.ops.export_scene, "fbx") and hasattr(bpy.ops.import_scene, "fbx"):
        try:
            bpy.ops.export_scene.fbx.get_rna_type()
            return
        except Exception:
            pass
    import addon_utils
    addon_utils.enable("io_scene_fbx", default_set=True, persistent=False)


def reset_scene():
    """Escena vacia de fabrica (sin cubo/camara/luz)."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    ensure_fbx_addon()
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1.0
    return scene


def set_fps(scene, fps):
    scene.render.fps = int(round(fps))
    scene.render.fps_base = 1.0


def scene_fps(scene=None):
    scene = scene or bpy.context.scene
    return scene.render.fps / (scene.render.fps_base or 1.0)


def ensure_object_mode():
    obj = bpy.context.view_layer.objects.active
    if obj is not None and obj.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')


def select_only(objs, active=None):
    ensure_object_mode()
    for o in bpy.context.view_layer.objects:
        o.select_set(False)
    for o in objs:
        o.select_set(True)
    if active is not None:
        bpy.context.view_layer.objects.active = active
    elif objs:
        bpy.context.view_layer.objects.active = objs[0]


def armatures_in_scene():
    return [o for o in bpy.context.scene.objects if o.type == 'ARMATURE']


def find_armature(name=None):
    arms = armatures_in_scene()
    if name:
        for o in arms:
            if o.name == name:
                return o
        raise ValueError("No hay armature '%s' en la escena" % name)
    if not arms:
        raise ValueError("No hay armatures en la escena")
    # La de mas huesos suele ser el personaje.
    return max(arms, key=lambda o: len(o.data.bones))


def import_file(path, fbx_options=None, bvh_options=None, fps=None):
    """Importa .fbx/.bvh/.glb/.gltf (agrega a la escena) o abre .blend. Devuelve armatures nuevas.
    fps: fps de la escena antes de importar (FBX/glTF convierten el tiempo a ese fps; BVH se re-escala)."""
    ext = os.path.splitext(path)[1].lower()
    if ext == ".blend":
        bpy.ops.wm.open_mainfile(filepath=path)
        ensure_fbx_addon()
        if fps:
            set_fps(bpy.context.scene, fps)
        return armatures_in_scene()
    if fps:
        set_fps(bpy.context.scene, fps)
    before = set(o.name for o in bpy.data.objects)
    if ext == ".fbx":
        ensure_fbx_addon()
        opts = {"ignore_leaf_bones": False, "use_anim": True, "automatic_bone_orientation": False}
        opts.update(fbx_options or {})
        bpy.ops.import_scene.fbx(filepath=path, **opts)
    elif ext == ".bvh":
        opts = {"rotate_mode": 'NATIVE', "update_scene_fps": not fps, "use_fps_scale": bool(fps),
                "update_scene_duration": True, "global_scale": 1.0, "axis_forward": '-Z', "axis_up": 'Y'}
        opts.update(bvh_options or {})
        bpy.ops.import_anim.bvh(filepath=path, **opts)
    elif ext in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=path)
    else:
        raise ValueError("Formato no soportado: %s" % ext)
    new_objs = [o for o in bpy.data.objects if o.name not in before]
    return [o for o in new_objs if o.type == 'ARMATURE']


# --------------------------------------------------------------------------------------------
# Matematica

def smoothstep(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3.0 - 2.0 * x)


def lerp(a, b, t):
    return a + (b - a) * t


def rot_axis(axis, angle_rad):
    """Matriz 4x4 de rotacion alrededor de un eje (Vector)."""
    return Matrix.Rotation(angle_rad, 4, Vector(axis).normalized())


def euler_deg_to_quat(xyz_deg):
    return Euler([math.radians(a) for a in xyz_deg], 'XYZ').to_quaternion()


def euler_to_matrix_xyz(xyz_rad):
    """Euler XYZ (radianes) -> Matrix 4x4."""
    return Euler(xyz_rad, 'XYZ').to_matrix().to_4x4()


def mirror_euler(xyz):
    return [xyz[0], -xyz[1], -xyz[2]]


def frame_from_y_z(y_axis, z_hint, fallback_hint=Vector((0.0, 0.0, 1.0))):
    """Matriz de rotacion 3x3 con eje Y = y_axis y Z lo mas cercano posible a z_hint."""
    y = Vector(y_axis).normalized()
    z = Vector(z_hint)
    z = z - y * z.dot(y)
    if z.length < 1e-5:
        z = Vector(fallback_hint) - y * Vector(fallback_hint).dot(y)
        if z.length < 1e-5:
            z = Vector((1.0, 0.0, 0.0)) - y * y.x
    z.normalize()
    x = y.cross(z).normalized()
    m = Matrix((x, y, z)).transposed()  # columnas = ejes
    return m


def compose(translation, rot3):
    m = rot3.to_4x4()
    m.translation = translation
    return m


def solve_two_bone(root_pos, mid_pos, end_target, len_a=None, len_b=None, pole=None):
    """IK analitico de 2 huesos. Devuelve (mid_nuevo, end_nuevo) en el mismo espacio.
    El plano de flexion se toma de 'pole' (punto) o de la posicion original de mid."""
    if len_a is None:
        len_a = (mid_pos - root_pos).length
    if len_b is None:
        len_b = (end_target - mid_pos).length if pole is None else len_b
    d = end_target - root_pos
    dist = d.length
    eps = 1e-4
    min_d = abs(len_a - len_b) + eps
    max_d = len_a + len_b - eps
    dist_c = min(max(dist, min_d), max_d)
    direction = d.normalized() if dist > 1e-8 else Vector((0.0, 0.0, -1.0))
    pole_pt = pole if pole is not None else mid_pos
    bend = pole_pt - root_pos
    bend = bend - direction * bend.dot(direction)
    if bend.length < 1e-6:
        bend = Vector((0.0, -1.0, 0.0)) - direction * direction.y * -1.0
        if bend.length < 1e-6:
            bend = Vector((1.0, 0.0, 0.0))
    bend.normalize()
    cos_a = (len_a * len_a + dist_c * dist_c - len_b * len_b) / (2.0 * len_a * dist_c)
    cos_a = min(1.0, max(-1.0, cos_a))
    sin_a = math.sqrt(max(0.0, 1.0 - cos_a * cos_a))
    mid_new = root_pos + direction * (len_a * cos_a) + bend * (len_a * sin_a)
    end_new = root_pos + direction * dist_c
    return mid_new, end_new


def realign_rotation(orig_rot3, orig_dir, new_dir):
    """Rota una orientacion con la rotacion minima que lleva orig_dir a new_dir (conserva el giro)."""
    q = Vector(orig_dir).normalized().rotation_difference(Vector(new_dir).normalized())
    return q.to_matrix() @ orig_rot3


# --------------------------------------------------------------------------------------------
# Esqueleto base

DEFAULT_SKELETON = {
    "ankle_height": 0.085,
    "foot_length": 0.135,
    "ball_height": 0.025,
    "ball_length": 0.065,
    "calf_length": 0.43,
    "thigh_length": 0.445,
    "hip_half_width": 0.095,
    "knee_forward": 0.012,
    "pelvis_length": 0.065,
    "spine_lengths": [0.07, 0.07, 0.08, 0.085, 0.095],
    "neck_lengths": [0.05, 0.05],
    "head_length": 0.21,
    "clavicle_start": [0.025, -0.015, -0.04],
    "shoulder_half_width": 0.175,
    "shoulder_drop": -0.02,
    "upperarm_length": 0.29,
    "lowerarm_length": 0.26,
    "hand_length": 0.085,
    "arm_down_angle_deg": 45.0,
    "finger_spread": [-0.032, -0.012, 0.008, 0.026],
    "finger_lengths": {
        "index": [0.045, 0.028, 0.022],
        "middle": [0.048, 0.031, 0.024],
        "ring": [0.045, 0.029, 0.022],
        "pinky": [0.036, 0.022, 0.019],
        "thumb": [0.04, 0.032, 0.027]
    },
    "proxy_mesh_radius_scale": 0.22
}


def skeleton_params(overrides=None):
    params = dict(DEFAULT_SKELETON)
    cfg_path = os.path.join(CONFIG_DIR, "base_skeleton.json")
    if os.path.exists(cfg_path):
        params = deep_merge(params, load_json(cfg_path))
    if overrides:
        params = deep_merge(params, overrides)
    return params


def base_skeleton_layout(params=None):
    """Devuelve lista ordenada de dicts {name, parent, head, tail, z, deform} (espacio de armature)."""
    p = params or skeleton_params()
    V = Vector
    fwd = V((0.0, -1.0, 0.0))
    up = V((0.0, 0.0, 1.0))
    bones = []

    def add(name, parent, head, tail, z, deform=True, connect=False):
        bones.append({"name": name, "parent": parent, "head": V(head), "tail": V(tail), "z": V(z),
                      "deform": deform, "connect": connect})

    ankle_z = p["ankle_height"]
    knee_z = ankle_z + p["calf_length"]
    hip_z = knee_z + p["thigh_length"]

    add(ROOT, None, (0, 0, 0), (0, -0.25, 0), up, deform=False)
    pelvis_head = V((0, 0, hip_z))
    pelvis_tail = pelvis_head + up * p["pelvis_length"]
    add(PELVIS, ROOT, pelvis_head, pelvis_tail, fwd)

    prev = PELVIS
    cur = pelvis_tail.copy()
    for name, length in zip(SPINE, p["spine_lengths"]):
        add(name, prev, cur, cur + up * length, fwd, connect=(prev != PELVIS))
        prev = name
        cur = cur + up * length
    chest_top = cur.copy()
    for name, length in zip(NECK, p["neck_lengths"]):
        add(name, prev, cur, cur + up * length, fwd, connect=True)
        prev = name
        cur = cur + up * length
    add(HEAD, prev, cur, cur + up * p["head_length"], fwd, connect=True)

    a = math.radians(p["arm_down_angle_deg"])
    for s in SIDES:
        sx = 1.0 if s == "l" else -1.0
        cs = p["clavicle_start"]
        clav_head = chest_top + V((cs[0] * sx, cs[1], cs[2]))
        shoulder = V((p["shoulder_half_width"] * sx, 0.0, chest_top.z + p["shoulder_drop"]))
        add(sided("clavicle", s), SPINE[-1], clav_head, shoulder, fwd)
        arm_dir = V((math.cos(a) * sx, 0.0, -math.sin(a)))
        elbow = shoulder + arm_dir * p["upperarm_length"]
        wrist = elbow + arm_dir * p["lowerarm_length"]
        hand_tip = wrist + arm_dir * p["hand_length"]
        add(sided("upperarm", s), sided("clavicle", s), shoulder, elbow, fwd, connect=True)
        add(sided("lowerarm", s), sided("upperarm", s), elbow, wrist, fwd, connect=True)
        add(sided("hand", s), sided("lowerarm", s), wrist, hand_tip, fwd, connect=True)
        # Normal de la palma (abajo y hacia el cuerpo en pose A).
        palm = V((-math.sin(a) * sx, 0.0, -math.cos(a)))
        spread = p["finger_spread"]
        for fi, finger in enumerate(("index", "middle", "ring", "pinky")):
            lens = p["finger_lengths"][finger]
            base = wrist + arm_dir * (p["hand_length"] + 0.005) + V((0.0, spread[fi], 0.0))
            prev_f = sided("hand", s)
            for si, seg in enumerate(FINGER_SEGMENTS):
                tip = base + arm_dir * lens[si]
                add(finger_bone(finger, seg, s), prev_f, base, tip, palm, connect=(si > 0))
                prev_f = finger_bone(finger, seg, s)
                base = tip
        # Pulgar: sale de la base de la mano hacia adelante y hacia la palma.
        lens = p["finger_lengths"]["thumb"]
        tdir = (arm_dir * 0.55 + fwd * 0.75 + palm * 0.35).normalized()
        base = wrist + arm_dir * 0.025 + fwd * 0.022 + palm * 0.012
        prev_f = sided("hand", s)
        thumb_z = (palm - tdir * palm.dot(tdir)).normalized()
        for si, seg in enumerate(FINGER_SEGMENTS):
            tip = base + tdir * lens[si]
            add(finger_bone("thumb", seg, s), prev_f, base, tip, thumb_z, connect=(si > 0))
            prev_f = finger_bone("thumb", seg, s)
            base = tip

        hip = V((p["hip_half_width"] * sx, 0.0, hip_z))
        knee = V((p["hip_half_width"] * sx, -p["knee_forward"], knee_z))
        ankle = V((p["hip_half_width"] * sx, 0.0, ankle_z))
        ball = V((p["hip_half_width"] * sx, -p["foot_length"], p["ball_height"]))
        toe = ball + V((0.0, -p["ball_length"], 0.0))
        add(sided("thigh", s), PELVIS, hip, knee, fwd)
        add(sided("calf", s), sided("thigh", s), knee, ankle, fwd, connect=True)
        add(sided("foot", s), sided("calf", s), ankle, ball, up, connect=True)
        add(sided("ball", s), sided("foot", s), ball, toe, up, connect=True)

    # Huesos IK estilo Mannequin (no deforman; copian pies/manos).
    add("ik_foot_root", ROOT, (0, 0, 0), (0, 0, 0.1), fwd, deform=False)
    add("ik_hand_root", ROOT, (0, 0, 0), (0, 0, 0.1), fwd, deform=False)
    by_name = {b["name"]: b for b in bones}
    for ik_name, src, parent in (("ik_foot_l", "foot_l", "ik_foot_root"), ("ik_foot_r", "foot_r", "ik_foot_root"),
                                 ("ik_hand_gun", "hand_r", "ik_hand_root"), ("ik_hand_l", "hand_l", "ik_hand_gun"),
                                 ("ik_hand_r", "hand_r", "ik_hand_gun")):
        sb = by_name[src]
        add(ik_name, parent, sb["head"], sb["tail"], sb["z"], deform=False)
    return bones


def build_base_armature(params=None, name=ARMATURE_OBJECT_NAME, with_proxy_mesh=False):
    """Crea el esqueleto base en la escena actual y devuelve el objeto armature."""
    layout = base_skeleton_layout(params)
    data = bpy.data.armatures.new(name + "_Data")
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    select_only([obj], active=obj)
    bpy.ops.object.mode_set(mode='EDIT')
    ebs = data.edit_bones
    for b in layout:
        eb = ebs.new(b["name"])
        eb.head = b["head"]
        eb.tail = b["tail"]
        eb.align_roll(b["z"])
        eb.use_deform = b["deform"]
    for b in layout:
        if b["parent"]:
            eb = ebs[b["name"]]
            eb.parent = ebs[b["parent"]]
            eb.use_connect = b["connect"]
    bpy.ops.object.mode_set(mode='OBJECT')
    for pb in obj.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    obj["av_base_skeleton"] = True
    if with_proxy_mesh:
        build_proxy_mesh(obj, params)
    return obj


def build_proxy_mesh(arm, params=None, name="SK_AV_Base"):
    """Malla simple (una caja por hueso que deforma, pesada 100% a ese hueso) para que UE cree el Skeleton."""
    p = params or skeleton_params()
    scale = p.get("proxy_mesh_radius_scale", 0.22)
    verts, faces, groups = [], [], {}
    for bone in arm.data.bones:
        if not bone.use_deform:
            continue
        m = bone.matrix_local
        length = bone.length
        r = max(0.006, min(0.09, length * scale))
        if bone.name.startswith(PELVIS) or bone.name.startswith("spine"):
            r = 0.11
        elif bone.name == HEAD:
            r = 0.09
        start = len(verts)
        corners = []
        for yy in (0.0, length):
            for xx, zz in ((-r, -r), (r, -r), (r, r), (-r, r)):
                corners.append((m @ Vector((xx, yy, zz))).to_tuple())
        verts.extend(corners)
        q = [(0, 1, 2, 3), (7, 6, 5, 4), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
        for f in q:
            faces.append(tuple(start + i for i in f))
        groups[bone.name] = list(range(start, start + 8))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.update()
    add_box_uvs(me)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    for gname, idx in groups.items():
        vg = ob.vertex_groups.new(name=gname)
        vg.add(idx, 1.0, 'REPLACE')
    ob.parent = arm
    mod = ob.modifiers.new("Armature", 'ARMATURE')
    mod.object = arm
    mat = bpy.data.materials.new("M_AV_BaseProxy")
    mat.diffuse_color = (0.6, 0.6, 0.62, 1.0)
    me.materials.append(mat)
    return ob


def add_box_uvs(mesh, scale=1.0):
    """UV por proyeccion simple segun la normal de cada cara (suficiente para pruebas/lightmap)."""
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        n = poly.normal
        ax = max(range(3), key=lambda i: abs(n[i]))
        for li in poly.loop_indices:
            co = mesh.vertices[mesh.loops[li].vertex_index].co
            if ax == 0:
                uv = (co.y, co.z)
            elif ax == 1:
                uv = (co.x, co.z)
            else:
                uv = (co.x, co.y)
            uv_layer.data[li].uv = (uv[0] * scale, uv[1] * scale)


# --------------------------------------------------------------------------------------------
# Cinematica directa propia (espacio de armature). Coincide con Blender para huesos con
# herencia por defecto (rotacion y escala heredadas, ubicacion local).

class Rig:
    def __init__(self, arm):
        self.arm = arm
        bones = arm.data.bones
        self.order = []

        def visit(b):
            self.order.append(b.name)
            for c in b.children:
                visit(c)

        for b in bones:
            if b.parent is None:
                visit(b)
        self.rest = {b.name: b.matrix_local.copy() for b in bones}
        self.parent = {b.name: (b.parent.name if b.parent else None) for b in bones}
        self.rel = {}
        for b in bones:
            if b.parent:
                self.rel[b.name] = b.parent.matrix_local.inverted_safe() @ b.matrix_local
            else:
                self.rel[b.name] = b.matrix_local.copy()
        self.length = {b.name: b.length for b in bones}

    def has(self, name):
        return name in self.rest

    def parent_frame(self, name, pose):
        p = self.parent[name]
        return self.rel[name] if p is None else pose[p] @ self.rel[name]

    def fk(self, basis):
        pose = {}
        for n in self.order:
            b = basis.get(n)
            pf = self.parent_frame(n, pose)
            pose[n] = pf if b is None else pf @ b
        return pose

    def basis_for(self, name, desired_pose, pose):
        return self.parent_frame(name, pose).inverted_safe() @ desired_pose

    def solve(self, basis=None, overrides=None):
        """basis: dict nombre->Matrix local. overrides: dict nombre->callable(rig, pose, parent_frame)->
        Matrix pose deseada. Devuelve (basis_final, pose)."""
        basis = dict(basis or {})
        overrides = overrides or {}
        pose = {}
        for n in self.order:
            pf = self.parent_frame(n, pose)
            fn = overrides.get(n)
            if fn is not None:
                desired = fn(self, pose, pf)
                if desired is not None:
                    b = pf.inverted_safe() @ desired
                    extra = basis.get(n)
                    # Basis extra en override = rotacion local adicional (post-multiplicada).
                    if extra is not None:
                        b = b @ extra
                    basis[n] = b
            b = basis.get(n)
            pose[n] = pf if b is None else pf @ b
        return basis, pose

    def sync_ik_bones(self, basis, pose):
        """Pone los huesos ik_* en la misma transformacion (espacio de armature) que su hueso fuente."""
        for n in self.order:
            src = IK_SYNC.get(n)
            if src is None or src not in pose:
                pf = self.parent_frame(n, pose)
                b = basis.get(n)
                pose[n] = pf if b is None else pf @ b
                continue
            pf = self.parent_frame(n, pose)
            b = pf.inverted_safe() @ pose[src]
            basis[n] = b
            pose[n] = pf @ b
        return basis, pose


def sample_pose(arm, frames, visual=True):
    """Lee la pose por frame evaluando la escena. Devuelve lista de dicts {hueso: Matrix pose-space}
    (visual=True incluye restricciones) y lista de matrices world del objeto."""
    scene = bpy.context.scene
    poses, worlds = [], []
    back = scene.frame_current
    for f in frames:
        scene.frame_set(int(f))
        bpy.context.view_layer.update()
        if visual:
            poses.append({pb.name: pb.matrix.copy() for pb in arm.pose.bones})
        else:
            poses.append({pb.name: pb.matrix_basis.copy() for pb in arm.pose.bones})
        worlds.append(arm.matrix_world.copy())
    scene.frame_set(back)
    return poses, worlds


def poses_to_basis(rig, poses):
    """Convierte poses (espacio de armature) a matrices locales (basis) por frame."""
    out = []
    for pose in poses:
        basis = {}
        for n in rig.order:
            if n in pose:
                basis[n] = rig.parent_frame(n, pose).inverted_safe() @ pose[n]
        out.append(basis)
    return out


# --------------------------------------------------------------------------------------------
# Actions (API de Blender 4.4+/5.x con slots; fallback a la API vieja)

def channelbag_for(obj, action):
    from bpy_extras import anim_utils
    ad = obj.animation_data_create()
    if ad.action != action:
        ad.action = action
    if hasattr(ad, "action_slot"):
        if ad.action_slot is None:
            slot = None
            if len(action.slots):
                slot = anim_utils.action_get_first_suitable_slot(action, 'OBJECT') if hasattr(
                    anim_utils, "action_get_first_suitable_slot") else action.slots[0]
            if slot is None:
                slot = action.slots.new('OBJECT', obj.name)
            ad.action_slot = slot
        return anim_utils.action_ensure_channelbag_for_slot(action, ad.action_slot)
    return action  # API vieja: action.fcurves


def assign_action(obj, action):
    """Asigna action y un slot compatible. Devuelve el slot (o None en API vieja)."""
    ad = obj.animation_data_create()
    if ad.use_tweak_mode:
        ad.use_tweak_mode = False
    ad.action = action
    if hasattr(ad, "action_slot"):
        if ad.action_slot is None and len(action.slots):
            for slot in action.slots:
                if slot.target_id_type == 'OBJECT':
                    ad.action_slot = slot
                    break
        return ad.action_slot
    return None


def action_fcurves(obj, action):
    from bpy_extras import anim_utils
    if hasattr(action, "layers"):
        ad = obj.animation_data
        slot = ad.action_slot if (ad and ad.action == action) else None
        if slot is None and len(action.slots):
            slot = action.slots[0]
        cb = anim_utils.action_get_channelbag_for_slot(action, slot)
        return list(cb.fcurves) if cb else []
    return list(action.fcurves)


def action_frame_range(action):
    if getattr(action, "use_frame_range", False):
        return int(round(action.frame_start)), int(round(action.frame_end))
    r = action.frame_range
    return int(math.floor(r[0] + 1e-4)), int(math.ceil(r[1] - 1e-4))


def remove_action(name):
    act = bpy.data.actions.get(name)
    if act is not None:
        for o in bpy.data.objects:
            ad = o.animation_data
            if ad and ad.action == act:
                ad.action = None
        bpy.data.actions.remove(act)


def set_anim_metadata(action, anim_id, category, loop, root_motion, fps, source=""):
    action["av_id"] = anim_id
    action["av_category"] = category
    action["av_loop"] = bool(loop)
    action["av_root_motion"] = bool(root_motion)
    action["av_fps"] = float(fps)
    if source:
        action["av_source"] = source
    if hasattr(action, "use_cyclic"):
        action.use_cyclic = bool(loop)


def get_anim_metadata(action, defaults=None):
    d = dict(defaults or {})
    return {
        "id": action.get("av_id", d.get("id", action.name)),
        "category": action.get("av_category", d.get("category")),
        "loop": bool(action.get("av_loop", d.get("loop", False))),
        "root_motion": bool(action.get("av_root_motion", d.get("root_motion", False))),
        "fps": float(action.get("av_fps", d.get("fps", 0.0)) or 0.0),
        "source": action.get("av_source", d.get("source", "")),
    }


class ActionRecorder:
    """Acumula matrices locales (basis) por frame y escribe un Action horneado (1 clave por frame,
    interpolacion lineal) muy rapido via foreach_set."""

    ALWAYS_LOCATION = {ROOT, PELVIS} | set(IK_BONES)

    def __init__(self, arm, action_name, start_frame=0):
        self.arm = arm
        self.name = action_name
        self.start = start_frame
        self.frames = []
        self.data = {}  # hueso -> {"loc": [Vector], "rot": [Quaternion]}

    def add(self, basis):
        idx = len(self.frames)
        self.frames.append(self.start + idx)
        for pb in self.arm.pose.bones:
            n = pb.name
            m = basis.get(n)
            if m is None:
                loc, rot = Vector((0, 0, 0)), Quaternion()
            else:
                loc, rot, _scale = m.decompose()
            entry = self.data.setdefault(n, {"loc": [], "rot": []})
            if entry["rot"]:
                rot.make_compatible(entry["rot"][-1])
            entry["loc"].append(loc)
            entry["rot"].append(rot)

    def add_all(self, basis_list):
        for b in basis_list:
            self.add(b)

    def write(self, replace=True, loc_epsilon=1e-5):
        if not self.frames:
            raise ValueError("ActionRecorder sin frames")
        if replace:
            remove_action(self.name)
        action = bpy.data.actions.new(self.name)
        if self.name != action.name:
            warn("Nombre de action ajustado por Blender: %s" % action.name)
        target = channelbag_for(self.arm, action)
        fcurves = target.fcurves
        frames = self.frames
        n = len(frames)
        for pb in self.arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
        for bone_name, entry in self.data.items():
            base = 'pose.bones["%s"].' % bpy.utils.escape_identifier(bone_name)
            channels = [("rotation_quaternion", 4, entry["rot"])]
            need_loc = bone_name in self.ALWAYS_LOCATION or any(v.length > loc_epsilon for v in entry["loc"])
            if need_loc:
                channels.append(("location", 3, entry["loc"]))
            for prop, size, values in channels:
                for i in range(size):
                    try:
                        fc = fcurves.new(base + prop, index=i, group_name=bone_name)
                    except TypeError:  # API vieja (action.fcurves)
                        fc = fcurves.new(base + prop, index=i, action_group=bone_name)
                    fc.keyframe_points.add(n)
                    co = []
                    for fi in range(n):
                        co.append(float(frames[fi]))
                        co.append(float(values[fi][i]))
                    fc.keyframe_points.foreach_set("co", co)
                    for kp in fc.keyframe_points:
                        kp.interpolation = 'LINEAR'
                    fc.update()
        if hasattr(action, "use_frame_range"):
            action.use_frame_range = True
            action.frame_start = frames[0]
            action.frame_end = frames[-1]
        assign_action(self.arm, action)
        return action


# --------------------------------------------------------------------------------------------
# Manifest (contrato con P15)

def manifest_path(export_root=None):
    return os.path.join(export_root or EXPORT_ROOT, MANIFEST_NAME)


def load_manifest(path):
    if not os.path.exists(path):
        return []
    try:
        data = load_json(path)
    except Exception as exc:  # noqa
        warn("Manifest ilegible (%s), se regenera: %s" % (exc, path))
        return []
    return data if isinstance(data, list) else []


def update_manifest(entries, path, replace=False, prune_missing=True):
    """Mezcla entradas por 'id' (o reemplaza todo) y escribe ordenado por categoria/id."""
    current = [] if replace else load_manifest(path)
    by_id = {e.get("id"): e for e in current if isinstance(e, dict) and e.get("id")}
    for e in entries:
        by_id[e["id"]] = e
    base = os.path.dirname(os.path.abspath(path))
    result = []
    for e in by_id.values():
        if prune_missing and not os.path.exists(os.path.join(base, e.get("file", ""))):
            warn("Manifest: se quita '%s' (no existe %s)" % (e.get("id"), e.get("file")))
            continue
        result.append(e)
    result.sort(key=lambda e: (str(e.get("category")), str(e.get("id"))))
    save_json(path, result)
    log("Manifest actualizado: %s (%d entradas)" % (path, len(result)))
    return result


def make_manifest_entry(anim_id, category, rel_file, frames, fps, loop, root_motion, export_root=None, source=""):
    rel_file = rel_file.replace("\\", "/")
    root = export_root or EXPORT_ROOT
    try:
        project_rel = os.path.relpath(os.path.join(root, rel_file), PROJECT_ROOT).replace("\\", "/")
    except ValueError:
        project_rel = os.path.join(root, rel_file).replace("\\", "/")
    fps_out = int(round(fps)) if abs(fps - round(fps)) < 1e-3 else float(fps)
    return {
        "id": anim_id,
        "category": category,
        "file": rel_file,
        "frames": int(frames),
        "fps": fps_out,
        "loop": bool(loop),
        "root_motion": bool(root_motion),
        # Campos extra (P15 puede ignorarlos):
        "project_path": project_rel,
        "duration": round((frames - 1) / float(fps), 4) if fps else 0.0,
        "skeleton": SKELETON_FBX_REL,
        "source": source,
        "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
    }


def anim_rel_path(category, anim_id):
    return "Animations/%s/%s.fbx" % (category, anim_id)


def new_arg_parser(description):
    return argparse.ArgumentParser(prog="blender --background --python <script> --", description=description)
