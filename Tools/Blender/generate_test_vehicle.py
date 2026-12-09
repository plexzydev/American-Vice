# American Vice - auto de prueba original (P14, opcional).
#
# Genera SK_AV_TestCar: malla simple por partes (carroceria, cabina, capot, baul, puertas, paragolpes,
# ruedas, volante, asientos) pesada 100% a huesos rigidos:
#   root, body, wheel_fl, wheel_fr, wheel_rl, wheel_rr, door_fl, door_fr, hood, trunk, bumper_front,
#   bumper_rear, steering_wheel, seat_fl, seat_fr
# + shape keys de dano dmg_front, dmg_rear, dmg_left, dmg_right, dmg_roof (morph targets en UE).
# Salida: Art/Export/Vehicles/SK_AV_TestCar.fbx
#
# Uso:
#   D:\Blender\blender.exe --background --python-exit-code 1 --python Tools/Blender/generate_test_vehicle.py -- \
#       [--config config/test_vehicle.json] [--out Art/Export] [--save-blend C:/tmp/testcar.blend] [--no-export]

import math
import os
import sys

sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

import av_common as av  # noqa: E402

VEHICLE_BONES = ("root", "body", "wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr", "door_fl", "door_fr", "hood",
                 "trunk", "bumper_front", "bumper_rear", "steering_wheel", "seat_fl", "seat_fr")
DAMAGE_KEYS = ("dmg_front", "dmg_rear", "dmg_left", "dmg_right", "dmg_roof")
# Partes que no se deforman con el dano.
NO_DAMAGE = {"wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr", "steering_wheel", "seat_fl", "seat_fr"}


class MeshBuilder:
    def __init__(self):
        self.verts = []
        self.faces = []
        self.face_mat = []
        self.vert_group = []
        self.materials = []

    def mat_index(self, name):
        if name not in self.materials:
            self.materials.append(name)
        return self.materials.index(name)

    def add_part(self, verts, faces, group, material, transform=None):
        """Agrega una parte deduplicando vertices coincidentes dentro de la parte."""
        lookup = {}
        remap = []
        for v in verts:
            co = Vector(v)
            if transform is not None:
                co = transform @ co
            key = (round(co.x, 5), round(co.y, 5), round(co.z, 5))
            idx = lookup.get(key)
            if idx is None:
                idx = len(self.verts)
                lookup[key] = idx
                self.verts.append(co)
                self.vert_group.append(group)
            remap.append(idx)
        mi = self.mat_index(material)
        for f in faces:
            nf = []
            for i in f:
                vi = remap[i]
                if not nf or nf[-1] != vi:
                    nf.append(vi)
            if len(nf) >= 3 and nf[0] != nf[-1] and len(set(nf)) == len(nf):
                self.faces.append(tuple(nf))
                self.face_mat.append(mi)


def grid_box(x0, x1, y0, y1, z0, z1, div=(1, 1, 1), top_scale_y=1.0, top_shift_x=(0.0, 0.0)):
    """Caja subdividida (6 grillas) con caras hacia afuera. top_scale_y/top_shift_x estrechan la tapa (cabina)."""
    nx, ny, nz = [max(1, int(d)) for d in div]
    verts, faces = [], []

    def point(u, v, w):
        x = x0 + (x1 - x0) * u
        y = y0 + (y1 - y0) * v
        z = z0 + (z1 - z0) * w
        cy = (y0 + y1) * 0.5
        y = cy + (y - cy) * (1.0 + (top_scale_y - 1.0) * w)
        x = x + (top_shift_x[0] * (1.0 - u) + top_shift_x[1] * u) * w
        return (x, y, z)

    def grid(fn, na, nb, flip):
        base = len(verts)
        for j in range(nb + 1):
            for i in range(na + 1):
                verts.append(fn(i / na, j / nb))
        for j in range(nb):
            for i in range(na):
                a = base + j * (na + 1) + i
                q = (a, a + 1, a + na + 2, a + na + 1)
                faces.append(tuple(reversed(q)) if flip else q)

    grid(lambda a, b: point(a, b, 0.0), nx, ny, True)    # abajo
    grid(lambda a, b: point(a, b, 1.0), nx, ny, False)   # arriba
    grid(lambda a, b: point(a, 0.0, b), nx, nz, False)   # -Y
    grid(lambda a, b: point(a, 1.0, b), nx, nz, True)    # +Y
    grid(lambda a, b: point(0.0, a, b), ny, nz, True)    # -X
    grid(lambda a, b: point(1.0, a, b), ny, nz, False)   # +X
    return verts, faces


def cylinder(radius, depth, segments, axis='Y'):
    """Cilindro centrado en el origen con eje Y (o Z)."""
    verts, faces = [], []
    for side in (-0.5, 0.5):
        for i in range(segments):
            a = 2.0 * math.pi * i / segments
            c, s = math.cos(a) * radius, math.sin(a) * radius
            verts.append((c, side * depth, s) if axis == 'Y' else (c, s, side * depth))
    for i in range(segments):
        j = (i + 1) % segments
        faces.append((i, j, segments + j, segments + i))
    faces.append(tuple(range(segments - 1, -1, -1)))
    faces.append(tuple(range(segments, 2 * segments)))
    if axis != 'Y':
        faces = [tuple(reversed(f)) for f in faces]
    return verts, faces


def build_vehicle(cfg):
    L, W = cfg["length"], cfg["width"]
    hx, hy = L * 0.5, W * 0.5
    zb, zt, zr = cfg["body_bottom"], cfg["body_top"], cfg["roof_height"]
    wb, tr, wr, ww = cfg["wheelbase"], cfg["track"], cfg["wheel_radius"], cfg["wheel_width"]
    sub = cfg["subdivisions"]
    pt = cfg["panel_thickness"]
    mb = MeshBuilder()

    # Carroceria y cabina.
    v, f = grid_box(-hx + 0.12, hx - 0.12, -hy, hy, zb, zt, sub["body"])
    mb.add_part(v, f, "body", "body")
    ins = cfg["cabin_inset"]
    v, f = grid_box(cfg["cabin_rear"], cfg["cabin_front"], -hy + ins, hy - ins, zt, zr, sub["cabin"],
                    top_scale_y=1.0 - cfg["roof_taper"], top_shift_x=(0.25, -0.35))
    mb.add_part(v, f, "body", "glass")
    # Capot y baul (paneles sobre la carroceria).
    hood_x0 = hx - 0.12 - cfg["hood_length"]
    v, f = grid_box(hood_x0, hx - 0.14, -hy + 0.06, hy - 0.06, zt, zt + pt, sub["panel"])
    mb.add_part(v, f, "hood", "body")
    trunk_x1 = -hx + 0.12 + cfg["trunk_length"]
    v, f = grid_box(-hx + 0.14, trunk_x1, -hy + 0.06, hy - 0.06, zt, zt + pt, sub["panel"])
    mb.add_part(v, f, "trunk", "body")
    # Puertas.
    dt = cfg["door_thickness"]
    for name, y0, y1 in (("door_fl", hy, hy + dt), ("door_fr", -hy - dt, -hy)):
        v, f = grid_box(cfg["door_rear"], cfg["door_front"], y0, y1, cfg["door_bottom"], cfg["door_top"], sub["door"])
        mb.add_part(v, f, name, "body")
    # Paragolpes.
    bd = cfg["bumper_depth"]
    bz0, bz1 = cfg["bumper_height"]
    v, f = grid_box(hx - 0.14, hx - 0.14 + bd + 0.1, -hy + 0.05, hy - 0.05, bz0, bz1, sub["bumper"])
    mb.add_part(v, f, "bumper_front", "trim")
    v, f = grid_box(-hx + 0.14 - bd - 0.1, -hx + 0.14, -hy + 0.05, hy - 0.05, bz0, bz1, sub["bumper"])
    mb.add_part(v, f, "bumper_rear", "trim")
    # Ruedas.
    wheels = {}
    for name, x, y in (("wheel_fl", wb * 0.5, tr * 0.5), ("wheel_fr", wb * 0.5, -tr * 0.5),
                       ("wheel_rl", -wb * 0.5, tr * 0.5), ("wheel_rr", -wb * 0.5, -tr * 0.5)):
        v, f = cylinder(wr, ww, int(cfg["wheel_segments"]))
        mb.add_part(v, f, name, "wheel", Matrix.Translation((x, y, wr)))
        wheels[name] = Vector((x, y, wr))
    # Asientos (base + respaldo).
    seats = {}
    for name, sy in (("seat_fl", cfg["seat_y"]), ("seat_fr", -cfg["seat_y"])):
        sx = cfg["seat_x"]
        v, f = grid_box(sx - 0.25, sx + 0.25, sy - 0.24, sy + 0.24, zb + 0.12, zb + 0.3)
        mb.add_part(v, f, name, "interior")
        v, f = grid_box(sx - 0.33, sx - 0.23, sy - 0.24, sy + 0.24, zb + 0.3, zb + 0.95)
        mb.add_part(v, f, name, "interior")
        seats[name] = Vector((sx, sy, zb + 0.3))
    # Volante (lado del conductor = +Y).
    sw = cfg["steering_wheel"]
    sw_pos = Vector((sw["x"], cfg["seat_y"], sw["z"]))
    tilt = Matrix.Rotation(math.radians(90.0 - sw["tilt_deg"]), 4, 'Y')
    v, f = cylinder(sw["radius"], 0.03, 16, axis='Z')
    mb.add_part(v, f, "steering_wheel", "trim", Matrix.Translation(sw_pos) @ tilt)

    me = bpy.data.meshes.new(cfg.get("name", "SK_AV_TestCar"))
    me.from_pydata([tuple(c) for c in mb.verts], [], mb.faces)
    me.update()
    for i, poly in enumerate(me.polygons):
        poly.material_index = mb.face_mat[i]
    for mname in mb.materials:
        mat = bpy.data.materials.get("M_AV_TestCar_" + mname) or bpy.data.materials.new("M_AV_TestCar_" + mname)
        mat.diffuse_color = cfg["materials"].get(mname, [0.5, 0.5, 0.5, 1.0])
        me.materials.append(mat)
    av.add_box_uvs(me, 0.5)
    ob = bpy.data.objects.new(cfg.get("name", "SK_AV_TestCar"), me)
    bpy.context.scene.collection.objects.link(ob)

    pivots = {
        # root, body y ruedas apuntan a +Y: con primary_bone_axis Y quedan sin rotacion en UE.
        # Chaos toma la orientacion de cada rueda de su hueso; girado 90 grados, el auto avanzaba de costado.
        "root": (Vector((0, 0, 0)), Vector((0, 0.5, 0))),
        "body": (Vector((0, 0, (zb + zt) * 0.5)), Vector((0, 0.5, (zb + zt) * 0.5))),
        "hood": (Vector((hood_x0, 0, zt + pt)), Vector((hood_x0 + 0.3, 0, zt + pt))),
        "trunk": (Vector((trunk_x1, 0, zt + pt)), Vector((trunk_x1 - 0.3, 0, zt + pt))),
        "door_fl": (Vector((cfg["door_front"], hy + dt * 0.5, (cfg["door_bottom"] + cfg["door_top"]) * 0.5)),
                    Vector((cfg["door_front"] - 0.3, hy + dt * 0.5, (cfg["door_bottom"] + cfg["door_top"]) * 0.5))),
        "door_fr": (Vector((cfg["door_front"], -hy - dt * 0.5, (cfg["door_bottom"] + cfg["door_top"]) * 0.5)),
                    Vector((cfg["door_front"] - 0.3, -hy - dt * 0.5, (cfg["door_bottom"] + cfg["door_top"]) * 0.5))),
        "bumper_front": (Vector((hx, 0, (bz0 + bz1) * 0.5)), Vector((hx + 0.2, 0, (bz0 + bz1) * 0.5))),
        "bumper_rear": (Vector((-hx, 0, (bz0 + bz1) * 0.5)), Vector((-hx - 0.2, 0, (bz0 + bz1) * 0.5))),
        "steering_wheel": (sw_pos, sw_pos + (tilt.to_3x3() @ Vector((0, 0, -0.15)))),
    }
    for name, c in wheels.items():
        pivots[name] = (c.copy(), c + Vector((0, 0.15, 0)))
    for name, c in seats.items():
        pivots[name] = (c.copy(), c + Vector((0, 0, 0.3)))
    parents = {"body": "root", "wheel_fl": "root", "wheel_fr": "root", "wheel_rl": "root", "wheel_rr": "root"}

    data = bpy.data.armatures.new("SK_AV_TestCar_Skeleton")
    arm = bpy.data.objects.new(av.ARMATURE_OBJECT_NAME, data)
    bpy.context.scene.collection.objects.link(arm)
    av.select_only([arm], active=arm)
    bpy.ops.object.mode_set(mode='EDIT')
    for name in VEHICLE_BONES:
        eb = data.edit_bones.new(name)
        eb.head, eb.tail = pivots[name]
        eb.align_roll(Vector((0, 0, 1)) if abs((eb.tail - eb.head).normalized().z) < 0.9 else Vector((1, 0, 0)))
    for name in VEHICLE_BONES:
        if name != "root":
            data.edit_bones[name].parent = data.edit_bones[parents.get(name, "body")]
    bpy.ops.object.mode_set(mode='OBJECT')

    groups = {}
    for i, g in enumerate(mb.vert_group):
        groups.setdefault(g, []).append(i)
    for name in VEHICLE_BONES:
        vg = ob.vertex_groups.new(name=name)
        if name in groups:
            vg.add(groups[name], 1.0, 'REPLACE')
    ob.parent = arm
    mod = ob.modifiers.new("Armature", 'ARMATURE')
    mod.object = arm

    add_damage_keys(ob, mb, cfg)
    return arm, ob


def _noise(co, scale):
    return 1.0 + scale * math.sin(co.x * 12.9898 + co.y * 78.233 + co.z * 37.719) * math.cos(co.x * 4.1 - co.z * 9.7)


def add_damage_keys(ob, mb, cfg):
    dmg = cfg["damage"]
    hx, hy = cfg["length"] * 0.5, cfg["width"] * 0.5
    zr = cfg["roof_height"]
    nz = dmg.get("noise", 0.2)
    ob.shape_key_add(name="Basis", from_mix=False)
    deformable = [mb.vert_group[i] not in NO_DAMAGE for i in range(len(mb.verts))]

    def make(name, fn):
        key = ob.shape_key_add(name=name, from_mix=False)
        for i, base in enumerate(mb.verts):
            if not deformable[i]:
                continue
            d = fn(base)
            if d is not None:
                key.data[i].co = base + d * _noise(base, nz)
        key.value = 0.0

    x_front = hx - 1.2
    x_rear = -hx + 1.0

    def front(co):
        if co.x <= x_front:
            return None
        t = (co.x - x_front) / (hx + 0.3 - x_front)
        return Vector((-dmg["front_depth"] * t ** 1.5, -co.y * 0.08 * t, -0.06 * t))

    def rear(co):
        if co.x >= x_rear:
            return None
        t = (x_rear - co.x) / (x_rear + hx + 0.3)
        return Vector((dmg["rear_depth"] * t ** 1.5, -co.y * 0.06 * t, -0.04 * t))

    def side(sign):
        def fn(co):
            if co.y * sign <= hy * 0.45:
                return None
            t = (co.y * sign - hy * 0.45) / (hy * 0.6)
            fall = math.exp(-(co.x * co.x) / (2.0 * 0.9 * 0.9)) * math.exp(-((co.z - 0.75) ** 2) / (2.0 * 0.35 ** 2))
            return Vector((0.0, -sign * dmg["side_depth"] * min(1.0, t) * fall, 0.0))
        return fn

    def roof(co):
        z0 = cfg["body_top"] + 0.15
        if co.z <= z0:
            return None
        t = (co.z - z0) / (zr - z0)
        fall = math.exp(-((co.x + 0.1) ** 2) / (2.0 * 0.8 ** 2))
        return Vector((0.0, -co.y * 0.05 * t, -dmg["roof_depth"] * t * fall))

    make("dmg_front", front)
    make("dmg_rear", rear)
    make("dmg_left", side(1.0))
    make("dmg_right", side(-1.0))
    make("dmg_roof", roof)


def convert_to_centimeters(arm, ob):
    """Pasa la escena a cm (unidad 0.01, objetos x100 con la escala aplicada) antes de exportar.

    Con la escena en metros, el FBX lleva la conversion m->cm como escala 100 en el hueso raiz y Unreal la conserva:
    Chaos Vehicles la arrastra a la suspension y el auto no anda. En cm el raiz llega a UE con escala 1.
    """
    scene = bpy.context.scene
    scene.unit_settings.scale_length = 0.01
    av.ensure_object_mode()
    av.select_only([arm, ob], active=arm)
    for obj in (arm, ob):
        if obj.parent is None:
            obj.scale = obj.scale * 100.0
            obj.location = obj.location * 100.0
    bpy.context.view_layer.update()
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)


def main():
    parser = av.new_arg_parser("Genera el auto de prueba SK_AV_TestCar y lo exporta a FBX.")
    parser.add_argument("--config", default="test_vehicle.json")
    parser.add_argument("--out", default=None)
    parser.add_argument("--settings", default=None)
    parser.add_argument("--save-blend", default=None)
    parser.add_argument("--no-export", action="store_true")
    args = av.parse_args(parser)

    cfg = av.load_config(args.config)
    av.reset_scene()
    arm, ob = build_vehicle(cfg)
    av.log("Auto generado: %d vertices, %d caras, %d huesos, shape keys: %s" % (
        len(ob.data.vertices), len(ob.data.polygons), len(arm.data.bones),
        ", ".join(k.name for k in ob.data.shape_keys.key_blocks[1:])))
    if args.save_blend:
        bpy.ops.wm.save_as_mainfile(filepath=av.resolve_path(args.save_blend))
    if args.no_export:
        return
    import batch_export_fbx as bx
    export_root = av.resolve_path(args.out) if args.out else av.EXPORT_ROOT
    settings = bx.load_export_settings(args.settings)
    path = os.path.join(export_root, av.VEHICLE_FBX_REL)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    convert_to_centimeters(arm, ob)
    av.select_only([arm, ob], active=arm)
    res = bpy.ops.export_scene.fbx(filepath=path, use_selection=True, **bx.fbx_options(settings, "vehicle"))
    if 'FINISHED' not in res:
        av.fail("Fallo la exportacion del auto")
    av.log("Exportado %s" % path)


if __name__ == "__main__":
    main()
