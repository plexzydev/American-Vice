# American Vice - generador de mapas de prueba (P19).
#
# Crea (o regenera) los mapas de prueba con geometria procedural basica (/Engine/BasicShapes/*):
#   /Game/AV/TestMaps/L_AV_DriveTrack       recta de 1 km para frenado (4 superficies), circulo de radio 40 m, rampas
#   /Game/AV/TestMaps/L_AV_FallField        plataformas de 2/5/10 m, escalera, rampa de atropello
#   /Game/AV/TestMaps/L_AV_DestructionZone  filas de postes/cajas rompibles (AAVBreakableSimpleActor) y muros
#   /Game/AV/TestMaps/L_AV_AnimRoom         obstaculos de traversal (alturas de P12), pendientes, escalones para IK
#
# Cada mapa usa AAVTestGameMode como GameMode override y trae los actores de functional test (AVFT_*) colocados.
# Tambien crea los PhysicalMaterials PM_AV_Asphalt/Dirt/Grass/Wet y materiales de color en /Game/AV/TestMaps/Materials.
#
# Uso (dentro del editor, Output Log en modo "Python" o via -ExecutePythonScript):
#   py "D:/UnrealProjects/AmericanVice/Tools/Unreal/TestMaps/create_test_maps.py"
#   py ".../create_test_maps.py" --maps DriveTrack AnimRoom
#   py ".../create_test_maps.py" --reset-materials      (vuelve a aplicar friccion/colores por defecto)
#
# Re-ejecutar es seguro: si el mapa existe se cargan y se borran solo los actores con tag "AVTestGenerated";
# lo que se haya agregado a mano se conserva.

import argparse
import math
import sys

import unreal

# ---------------------------------------------------------------------------------------------------------------------
# Configuracion (data-driven: tocar aca, no en las funciones)
# ---------------------------------------------------------------------------------------------------------------------

MAPS_ROOT = "/Game/AV/TestMaps"
MATERIALS_ROOT = MAPS_ROOT + "/Materials"
GENERATED_TAG = "AVTestGenerated"

GAME_MODE_CLASS = "/Script/AVTesting.AVTestGameMode"
FT_CLASS_ROOT = "/Script/AVTesting."
BREAKABLE_CLASS = "/Script/AVDamage.AVBreakableSimpleActor"

BASIC_SHAPES = {
    "Cube": "/Engine/BasicShapes/Cube.Cube",
    "Cylinder": "/Engine/BasicShapes/Cylinder.Cylinder",
    "Sphere": "/Engine/BasicShapes/Sphere.Sphere",
    "Plane": "/Engine/BasicShapes/Plane.Plane",
    "Cone": "/Engine/BasicShapes/Cone.Cone",
}
BASE_MATERIAL = "/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"
BASE_MATERIAL_COLOR_PARAM = "Color"

# Superficies de manejo. El nombre PM_AV_<Nombre> lo usa P01 (UAVTireSettings) para elegir el grip por superficie.
SURFACES = {
    "Asphalt": {"friction": 1.0, "static_friction": 1.0, "restitution": 0.05, "color": (0.06, 0.06, 0.07)},
    "Dirt": {"friction": 0.7, "static_friction": 0.75, "restitution": 0.05, "color": (0.33, 0.22, 0.12)},
    "Grass": {"friction": 0.55, "static_friction": 0.6, "restitution": 0.1, "color": (0.12, 0.35, 0.10)},
    "Wet": {"friction": 0.45, "static_friction": 0.5, "restitution": 0.05, "color": (0.08, 0.11, 0.20)},
}

# Colores utilitarios (MI_AV_Test_<Nombre>).
UTILITY_COLORS = {
    "Ground": (0.25, 0.25, 0.25),
    "Marker": (0.9, 0.75, 0.05),
    "Obstacle": (0.85, 0.35, 0.05),
    "Wall": (0.45, 0.45, 0.48),
    "Breakable": (0.75, 0.08, 0.08),
    "Platform": (0.15, 0.30, 0.65),
    "Ramp": (0.55, 0.45, 0.30),
}

# Limites de frenado por superficie (m desde StartSpeedKmh). Afinar con los reportes de Saved/AVTests/Perf.
BRAKING_TESTS = [
    # (superficie, distancia maxima en m)
    ("Asphalt", 45.0),
    ("Wet", 65.0),
    ("Dirt", 70.0),
    ("Grass", 85.0),
]
BRAKING_START_SPEED_KMH = 100.0

CORNERING_RADIUS_M = 40.0
CORNERING_SPEED_KMH = 60.0
CORNERING_MAX_ROLL_DEG = 35.0

# Plataformas de caida (alturas en cm).
FALL_PLATFORM_HEIGHTS_CM = [200.0, 500.0, 1000.0]

# Alturas de traversal (P12, UAVTraversalDefinition por defecto): Vault/MantleLow 50-125, MantleHigh 125-230, Drop 90-350.
VAULT_HEIGHTS_CM = [60.0, 90.0, 120.0]
MANTLE_LOW_HEIGHTS_CM = [70.0, 110.0]
MANTLE_HIGH_HEIGHTS_CM = [150.0, 190.0, 225.0]
DROP_HEIGHTS_CM = [150.0, 300.0]
SLOPE_ANGLES_DEG = [10.0, 20.0, 30.0, 40.0]
IK_STEP_RISES_CM = [10.0, 20.0, 30.0]

ALL_MAPS = ["DriveTrack", "FallField", "DestructionZone", "AnimRoom"]


# ---------------------------------------------------------------------------------------------------------------------
# Utilidades
# ---------------------------------------------------------------------------------------------------------------------

def log(msg):
    unreal.log("[AVTestMaps] " + msg)


def warn(msg):
    unreal.log_warning("[AVTestMaps] " + msg)


def error(msg):
    unreal.log_error("[AVTestMaps] " + msg)


def vec(x, y, z):
    return unreal.Vector(float(x), float(y), float(z))


def rot(pitch=0.0, yaw=0.0, roll=0.0):
    return unreal.Rotator(roll=float(roll), pitch=float(pitch), yaw=float(yaw))


def rotate2d(x, y, yaw_deg):
    a = math.radians(yaw_deg)
    return x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)


class AssetCache(object):
    """Carga y crea los assets compartidos (mallas, physmats, materiales)."""

    def __init__(self, reset_materials):
        self.asset_subsystem = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
        self.asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        self.reset_materials = reset_materials
        self.meshes = {}
        self.physmats = {}
        self.materials = {}
        self.dirty_assets = []

    def mesh(self, name):
        if name not in self.meshes:
            m = unreal.load_object(None, BASIC_SHAPES[name])
            if not m:
                raise RuntimeError("No se encontro la malla basica " + BASIC_SHAPES[name])
            self.meshes[name] = m
        return self.meshes[name]

    def _load_or_create(self, asset_name, package_path, asset_class, factory):
        full = package_path + "/" + asset_name
        if self.asset_subsystem.does_asset_exist(full):
            return self.asset_subsystem.load_asset(full), False
        self.asset_subsystem.make_directory(package_path)
        asset = self.asset_tools.create_asset(asset_name, package_path, asset_class, factory)
        if not asset:
            raise RuntimeError("No se pudo crear " + full)
        log("Creado " + full)
        return asset, True

    def physmat(self, surface):
        if surface in self.physmats:
            return self.physmats[surface]
        factory = unreal.PhysicalMaterialFactoryNew()
        factory.set_editor_property("physical_material_class", unreal.PhysicalMaterial)
        pm, created = self._load_or_create("PM_AV_" + surface, MATERIALS_ROOT, unreal.PhysicalMaterial, factory)
        if created or self.reset_materials:
            cfg = SURFACES[surface]
            pm.set_editor_property("friction", float(cfg["friction"]))
            pm.set_editor_property("static_friction", float(cfg["static_friction"]))
            pm.set_editor_property("restitution", float(cfg["restitution"]))
            self.dirty_assets.append(pm)
        self.physmats[surface] = pm
        return pm

    def material(self, key, color):
        if key in self.materials:
            return self.materials[key]
        name = "MI_AV_Test_" + key
        base = unreal.load_object(None, BASE_MATERIAL)
        factory = unreal.MaterialInstanceConstantFactoryNew()
        if base:
            # UE 5.8 ya no expone initial_parent a Python; el padre se pone abajo con set_material_instance_parent
            try:
                factory.set_editor_property("initial_parent", base)
            except Exception:
                pass
        mi, created = self._load_or_create(name, MATERIALS_ROOT, unreal.MaterialInstanceConstant, factory)
        if (created or self.reset_materials) and base:
            unreal.MaterialEditingLibrary.set_material_instance_parent(mi, base)
            ok = unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(
                mi, BASE_MATERIAL_COLOR_PARAM, unreal.LinearColor(color[0], color[1], color[2], 1.0))
            if not ok:
                warn("El material base no tiene el parametro '%s'; %s queda sin color." % (BASE_MATERIAL_COLOR_PARAM, name))
            unreal.MaterialEditingLibrary.update_material_instance(mi)
            self.dirty_assets.append(mi)
        self.materials[key] = mi
        return mi

    def surface_material(self, surface):
        return self.material("Surface_" + surface, SURFACES[surface]["color"])

    def utility_material(self, key):
        return self.material(key, UTILITY_COLORS[key])

    def save_dirty(self):
        for asset in self.dirty_assets:
            self.asset_subsystem.save_loaded_asset(asset, False)
        self.dirty_assets = []


class MapBuilder(object):
    """Spawnea actores en el nivel abierto y los marca con GENERATED_TAG."""

    def __init__(self, assets):
        self.assets = assets
        self.actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        self.level_editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        self.editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
        self.count = 0
        self.test_count = 0

    # ---- Nivel ----

    def open_map(self, map_name):
        path = MAPS_ROOT + "/" + map_name
        if self.assets.asset_subsystem.does_asset_exist(path):
            if not self.level_editor.load_level(path):
                raise RuntimeError("No se pudo cargar " + path)
            self.clear_generated()
            log("Regenerando " + path)
        else:
            self.assets.asset_subsystem.make_directory(MAPS_ROOT)
            if not self.level_editor.new_level(path, False):
                raise RuntimeError("No se pudo crear " + path)
            log("Creado " + path)
        self.count = 0
        self.test_count = 0
        return path

    def clear_generated(self):
        to_destroy = [a for a in self.actors.get_all_level_actors() if a and a.actor_has_tag(GENERATED_TAG)]
        if to_destroy:
            self.actors.destroy_actors(to_destroy)
            log("Borrados %d actores generados previamente." % len(to_destroy))

    def set_game_mode(self):
        world = self.editor.get_editor_world()
        settings = world.get_world_settings() if world else None
        gm_class = unreal.load_class(None, GAME_MODE_CLASS)
        if not settings or not gm_class:
            warn("No se pudo asignar el GameMode override (%s). Revisar que AVTesting este compilado." % GAME_MODE_CLASS)
            return
        settings.set_editor_property("default_game_mode", gm_class)

    def save(self):
        if not self.level_editor.save_current_level():
            error("No se pudo guardar el nivel actual.")
        else:
            log("Guardado: %d actores, %d functional tests." % (self.count, self.test_count))

    # ---- Actores ----

    def _finish(self, actor, label, folder):
        actor.set_actor_label(label)
        actor.set_folder_path(folder)
        tags = list(actor.get_editor_property("tags"))
        tags.append(unreal.Name(GENERATED_TAG))
        actor.set_editor_property("tags", tags)
        self.count += 1
        return actor

    def add_mesh(self, label, center, size, mesh="Cube", rotation=None, material=None, physmat=None,
                 folder="Geometry", collision=True):
        """Malla basica con centro y tamano en cm (las BasicShapes miden 100 y tienen pivote al centro)."""
        actor = self.actors.spawn_actor_from_object(self.assets.mesh(mesh), vec(*center), rotation or rot())
        if not actor:
            raise RuntimeError("No se pudo spawnear " + label)
        actor.set_actor_scale3d(vec(size[0] / 100.0, size[1] / 100.0, size[2] / 100.0))
        comp = actor.get_component_by_class(unreal.StaticMeshComponent)
        if comp:
            comp.set_mobility(unreal.ComponentMobility.STATIC)
            if material:
                comp.set_material(0, material)
            if physmat:
                comp.set_phys_material_override(physmat)
            if not collision:
                comp.set_collision_profile_name("NoCollision")
        return self._finish(actor, label, folder)

    def add_floor(self, label, x0, x1, y0, y1, top_z=0.0, thickness=100.0, surface=None, utility="Ground",
                  folder="Geometry/Floors"):
        material = self.assets.surface_material(surface) if surface else self.assets.utility_material(utility)
        physmat = self.assets.physmat(surface) if surface else None
        center = ((x0 + x1) * 0.5, (y0 + y1) * 0.5, top_z - thickness * 0.5)
        size = (abs(x1 - x0), abs(y1 - y0), thickness)
        return self.add_mesh(label, center, size, material=material, physmat=physmat, folder=folder)

    def add_block(self, label, x, y, size, base_z=0.0, yaw=0.0, utility="Obstacle", folder="Geometry/Obstacles",
                  surface=None):
        """Caja apoyada en base_z (size = x, y, alto en cm)."""
        material = self.assets.surface_material(surface) if surface else self.assets.utility_material(utility)
        physmat = self.assets.physmat(surface) if surface else None
        return self.add_mesh(label, (x, y, base_z + size[2] * 0.5), size, rotation=rot(yaw=yaw), material=material,
                             physmat=physmat, folder=folder)

    def add_ramp(self, label, start_x, start_y, length, height, width, yaw=0.0, base_z=0.0, thickness=30.0,
                 utility="Ramp", surface=None, folder="Geometry/Ramps"):
        """Losa inclinada que sube 'height' en 'length' (cm) en la direccion yaw, empezando en (start_x, start_y)."""
        pitch = math.degrees(math.atan2(height, length))
        slab_len = math.hypot(length, height)
        p = math.radians(pitch)
        # Centro de la losa: punto medio de la superficie desplazado medio espesor por la normal.
        local_x = length * 0.5 + math.sin(p) * thickness * 0.5
        local_z = height * 0.5 - math.cos(p) * thickness * 0.5
        dx, dy = rotate2d(local_x, 0.0, yaw)
        material = self.assets.surface_material(surface) if surface else self.assets.utility_material(utility)
        physmat = self.assets.physmat(surface) if surface else None
        return self.add_mesh(label, (start_x + dx, start_y + dy, base_z + local_z), (slab_len, width, thickness),
                             rotation=rot(pitch=pitch, yaw=yaw), material=material, physmat=physmat, folder=folder)

    def add_stairs(self, label, start_x, start_y, steps, rise, run, width, yaw=0.0, base_z=0.0, utility="Platform",
                   folder="Geometry/Stairs"):
        """Escalera solida que sube en la direccion yaw. Devuelve (x, y, z) del borde superior."""
        for i in range(steps):
            h = rise * (i + 1)
            dx, dy = rotate2d(run * i + run * 0.5, 0.0, yaw)
            self.add_block("%s_Step%02d" % (label, i + 1), start_x + dx, start_y + dy, (run, width, h),
                           base_z=base_z, yaw=yaw, utility=utility, folder=folder)
        ex, ey = rotate2d(run * steps, 0.0, yaw)
        return start_x + ex, start_y + ey, base_z + rise * steps

    def add_marker_ring(self, label, cx, cy, radius, count=32, z=1.0):
        mat = self.assets.utility_material("Marker")
        for i in range(count):
            a = 2.0 * math.pi * i / count
            self.add_mesh("%s_%02d" % (label, i), (cx + radius * math.cos(a), cy + radius * math.sin(a), z),
                          (60.0, 60.0, 2.0), mesh="Cylinder", material=mat, folder="Geometry/Markers",
                          collision=False)

    def add_marker_line(self, label, x0, x1, y, every=1000.0, z=1.0, width=40.0):
        mat = self.assets.utility_material("Marker")
        x = x0
        i = 0
        while x <= x1 + 0.1:
            self.add_mesh("%s_%03d" % (label, i), (x, y, z), (width, 300.0, 2.0), material=mat,
                          folder="Geometry/Markers", collision=False)
            x += every
            i += 1

    def add_text(self, label, text, location, yaw=180.0, size=120.0, folder="Labels"):
        actor = self.actors.spawn_actor_from_class(unreal.TextRenderActor, vec(*location), rot(yaw=yaw))
        if not actor:
            warn("No se pudo crear la etiqueta " + label)
            return None
        # Se marca primero para que una regeneracion la borre aunque falle la configuracion.
        self._finish(actor, label, folder)
        try:
            comp = actor.get_component_by_class(unreal.TextRenderComponent)
            comp.set_text(text)
            comp.set_world_size(size)
            comp.set_editor_property("text_render_color", unreal.Color(r=255, g=230, b=40, a=255))
        except Exception as ex:  # etiquetas opcionales
            warn("No se pudo configurar la etiqueta %s: %s" % (label, ex))
        return actor

    def add_player_start(self, location, yaw=0.0):
        actor = self.actors.spawn_actor_from_class(unreal.PlayerStart, vec(*location), rot(yaw=yaw))
        return self._finish(actor, "PlayerStart_AV", "Gameplay")

    def add_lighting(self):
        sun = self.actors.spawn_actor_from_class(unreal.DirectionalLight, vec(0, 0, 1000), rot(pitch=-50.0, yaw=35.0))
        comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
        if comp:
            comp.set_mobility(unreal.ComponentMobility.MOVABLE)
            try:
                comp.set_editor_property("atmosphere_sun_light", True)
            except Exception:
                pass
        self._finish(sun, "Sun", "Lighting")

        sky = self.actors.spawn_actor_from_class(unreal.SkyLight, vec(0, 0, 1200), rot())
        comp = sky.get_component_by_class(unreal.SkyLightComponent)
        if comp:
            comp.set_mobility(unreal.ComponentMobility.MOVABLE)
            try:
                comp.set_editor_property("real_time_capture", True)
            except Exception:
                pass
        self._finish(sky, "SkyLight", "Lighting")

        try:
            atmosphere = self.actors.spawn_actor_from_class(unreal.SkyAtmosphere, vec(0, 0, 0), rot())
            self._finish(atmosphere, "SkyAtmosphere", "Lighting")
        except Exception as ex:
            warn("Sin SkyAtmosphere: %s" % ex)

    def add_functional_test(self, class_name, label, location, yaw=0.0, props=None, description=None):
        cls = unreal.load_class(None, FT_CLASS_ROOT + class_name)
        if not cls:
            error("Clase %s no encontrada (AVTesting compilado?). Se omite %s." % (class_name, label))
            return None
        actor = self.actors.spawn_actor_from_class(cls, vec(*location), rot(yaw=yaw))
        if not actor:
            error("No se pudo spawnear " + label)
            return None
        for key, value in (props or {}).items():
            try:
                actor.set_editor_property(key, value)
            except Exception as ex:
                warn("%s: no se pudo asignar %s (%s)" % (label, key, ex))
        if description:
            try:
                actor.set_editor_property("description", description)
            except Exception:
                pass
        self.test_count += 1
        return self._finish(actor, label, "FunctionalTests")

    def add_breakable(self, label, center, size, mesh="Cube", yaw=0.0, folder="Breakables"):
        cls = unreal.load_class(None, BREAKABLE_CLASS)
        if not cls:
            warn("Clase %s no encontrada; se usa malla estatica para %s." % (BREAKABLE_CLASS, label))
            return self.add_mesh(label, center, size, mesh=mesh, rotation=rot(yaw=yaw),
                                 material=self.assets.utility_material("Breakable"), folder=folder)
        actor = self.actors.spawn_actor_from_class(cls, vec(*center), rot(yaw=yaw))
        if not actor:
            error("No se pudo spawnear " + label)
            return None
        actor.set_actor_scale3d(vec(size[0] / 100.0, size[1] / 100.0, size[2] / 100.0))
        comp = actor.get_component_by_class(unreal.StaticMeshComponent)
        if comp:
            comp.set_static_mesh(self.assets.mesh(mesh))
            comp.set_material(0, self.assets.utility_material("Breakable"))
        return self._finish(actor, label, folder)


# ---------------------------------------------------------------------------------------------------------------------
# Mapas
# ---------------------------------------------------------------------------------------------------------------------

def build_drive_track(b):
    """Recta de 1 km por superficie (frenado), pad circular de radio 40 m (curva), rampas y zona de subir/bajar."""
    b.open_map("L_AV_DriveTrack")
    b.set_game_mode()
    b.add_lighting()

    # Piso base debajo de todo (sin physmat) para que nada caiga al vacio entre pistas.
    b.add_floor("Ground", -10000, 125000, -26000, 22000, top_z=-2.0, utility="Ground")
    b.add_player_start((-1500, 0, 100), yaw=0.0)

    # Rectas de frenado: 1.22 km x 24 m, una por superficie, separadas 40 m en Y.
    lane_x0, lane_x1, lane_half_width = -2000.0, 120000.0, 1200.0
    for index, (surface, max_distance) in enumerate(BRAKING_TESTS):
        y = index * 4000.0
        b.add_floor("Straight_" + surface, lane_x0, lane_x1, y - lane_half_width, y + lane_half_width,
                    surface=surface, folder="Geometry/Straights")
        b.add_marker_line("Meters_" + surface, 0.0, 100000.0, y - lane_half_width + 200.0, every=2500.0)
        b.add_text("Label_" + surface, "Frenado %s (max %.0f m)" % (surface, max_distance),
                   (-300.0, y, 300.0), yaw=180.0)
        b.add_functional_test(
            "AVFT_VehicleBraking", "FT_Braking_" + surface, (0.0, y, 0.0), yaw=0.0,
            props={
                "start_speed_kmh": BRAKING_START_SPEED_KMH,
                "max_braking_distance_meters": float(max_distance),
            },
            description="Acelera a %.0f km/h sobre %s y frena: distancia <= %.0f m." % (
                BRAKING_START_SPEED_KMH, surface, max_distance))

    # Pad de curva: asfalto 130 x 130 m, circulo de radio 40 m centrado en (20000, -15000).
    cx, cy = 20000.0, -15000.0
    radius_cm = CORNERING_RADIUS_M * 100.0
    b.add_floor("CorneringPad", cx - 6500, cx + 6500, cy - 6500, cy + 6500, surface="Asphalt",
                folder="Geometry/Cornering")
    b.add_marker_ring("CorneringRing", cx, cy, radius_cm, count=40)
    b.add_text("Label_Cornering", "Curva R=%.0f m a %.0f km/h" % (CORNERING_RADIUS_M, CORNERING_SPEED_KMH),
               (cx - 6000.0, cy, 300.0), yaw=180.0)
    # Derecha: mirando +X, la derecha es +Y -> el centro queda en actor + (0, R).
    b.add_functional_test(
        "AVFT_VehicleCornering", "FT_Cornering_Right", (cx, cy - radius_cm, 0.0), yaw=0.0,
        props={"radius_meters": CORNERING_RADIUS_M, "speed_kmh": CORNERING_SPEED_KMH,
               "max_roll_deg": CORNERING_MAX_ROLL_DEG, "turn_right": True},
        description="Curva cerrada a la derecha sin volcar ni levantar ruedas.")
    b.add_functional_test(
        "AVFT_VehicleCornering", "FT_Cornering_Left", (cx, cy + radius_cm, 0.0), yaw=0.0,
        props={"radius_meters": CORNERING_RADIUS_M, "speed_kmh": CORNERING_SPEED_KMH,
               "max_roll_deg": CORNERING_MAX_ROLL_DEG, "turn_right": False},
        description="Curva cerrada a la izquierda sin volcar ni levantar ruedas.")

    # Subir/bajar del auto: pad de asfalto con espacio a ambos lados.
    ex, ey = -1000.0, -7000.0
    b.add_floor("EnterExitPad", ex - 2000, ex + 2000, ey - 2000, ey + 2000, surface="Asphalt",
                folder="Geometry/EnterExit")
    b.add_functional_test(
        "AVFT_VehicleEnterExit", "FT_EnterExit_Driver", (ex, ey, 0.0), yaw=0.0,
        props={"timeout": 15.0},
        description="El personaje sube al asiento del conductor, el auto queda poseido y al bajar vuelve a pie.")

    # Rampas (salto y pendientes) sobre tierra, en Y positivo.
    ry = 17000.0
    b.add_floor("RampArea", -2000, 40000, ry - 3000, ry + 3000, surface="Dirt", folder="Geometry/Ramps")
    for i, (length, height) in enumerate([(1500.0, 130.0), (1200.0, 210.0), (900.0, 240.0)]):
        x = 2000.0 + i * 12000.0
        b.add_ramp("Ramp_%02d" % (i + 1), x, ry, length, height, 800.0)
        b.add_text("Label_Ramp_%02d" % (i + 1), "Rampa %.0f deg" % math.degrees(math.atan2(height, length)),
                   (x - 300.0, ry, 350.0), yaw=180.0)
    # Lomas de burro y bache.
    for i in range(4):
        b.add_mesh("SpeedBump_%02d" % (i + 1), (5000.0 + i * 1500.0, ry + 2200.0, 0.0), (60.0, 48.0, 800.0),
                   mesh="Cylinder", rotation=rot(roll=90.0), material=b.assets.utility_material("Obstacle"),
                   folder="Geometry/Bumps")
    b.save()


def build_fall_field(b):
    """Plataformas de 2/5/10 m con pruebas de ragdoll, escalera y rampa de atropello."""
    b.open_map("L_AV_FallField")
    b.set_game_mode()
    b.add_lighting()
    b.add_floor("Ground", -10000, 15000, -10000, 10000, surface="Grass")
    b.add_player_start((-8000, 0, 100), yaw=0.0)

    # Ragdoll en el piso (sin caida).
    b.add_functional_test(
        "AVFT_RagdollRecovery", "FT_Ragdoll_Ground", (-5000.0, 0.0, 0.0), yaw=0.0,
        props={"recovery_timeout": 10.0},
        description="Ragdoll completo en el piso y recuperacion (levantarse) en tiempo.")

    # Plataformas: 10 x 10 m, el actor de prueba a 1 m del borde +X empuja al personaje hacia afuera.
    for i, height in enumerate(FALL_PLATFORM_HEIGHTS_CM):
        px, py = -1000.0 + i * 5000.0, -3000.0
        b.add_block("Platform_%dcm" % int(height), px, py, (1000.0, 1000.0, height), utility="Platform",
                    folder="Geometry/Platforms")
        b.add_stairs("PlatformStairs_%dcm" % int(height), px - 500.0 - int(math.ceil(height / 25.0)) * 35.0,
                     py - 350.0, int(math.ceil(height / 25.0)), height / math.ceil(height / 25.0), 35.0, 250.0,
                     yaw=0.0)
        b.add_text("Label_Platform_%dcm" % int(height), "Caida %.0f m" % (height / 100.0),
                   (px, py - 600.0, height + 200.0), yaw=90.0)
        b.add_functional_test(
            "AVFT_RagdollRecovery", "FT_Ragdoll_Fall_%dm" % int(round(height / 100.0)),
            (px + 400.0, py, height), yaw=0.0,
            props={
                "recovery_timeout": 10.0 + height / 250.0,
                "initial_velocity": vec(600.0, 0.0, 200.0),
                "max_drop_below_spawn": height + 250.0,
            },
            description="Cae desde %.0f m, activa ragdoll al impactar y se levanta." % (height / 100.0))

    # Escalera larga: ragdoll empujado escaleras abajo.
    sx, sy = -1000.0, 3500.0
    top_x, top_y, top_z = b.add_stairs("Stairs", sx, sy, 12, 20.0, 35.0, 300.0, yaw=0.0)
    b.add_block("StairsLanding", top_x + 150.0, top_y, (300.0, 300.0, top_z), utility="Platform",
                folder="Geometry/Stairs")
    b.add_functional_test(
        "AVFT_RagdollRecovery", "FT_Ragdoll_Stairs", (top_x + 100.0, top_y, top_z), yaw=180.0,
        props={"recovery_timeout": 12.0, "initial_velocity": vec(450.0, 0.0, 100.0),
               "max_drop_below_spawn": top_z + 200.0},
        description="Ragdoll rodando por una escalera y recuperacion sobre superficie irregular.")

    # Rampa de atropello: carril de asfalto con loma suave y zona de peatones marcada.
    ly = 7500.0
    b.add_floor("RunOverLane", -9000, 12000, ly - 600, ly + 600, surface="Asphalt", folder="Geometry/RunOver")
    b.add_ramp("RunOverRamp_Up", 0.0, ly, 600.0, 50.0, 800.0, base_z=0.0)
    b.add_block("RunOverRamp_Top", 900.0, ly, (600.0, 800.0, 50.0), utility="Ramp", folder="Geometry/RunOver")
    b.add_ramp("RunOverRamp_Down", 1800.0, ly, 600.0, 50.0, 800.0, yaw=180.0)
    b.add_marker_line("PedZone", 4000.0, 6000.0, ly, every=250.0, width=30.0)
    b.add_text("Label_RunOver", "Zona de atropello", (3500.0, ly, 300.0), yaw=180.0)
    b.save()


def build_destruction_zone(b):
    """Carril de aproximacion, filas de rompibles (postes, cajas, vallas) y muros estaticos en angulos."""
    b.open_map("L_AV_DestructionZone")
    b.set_game_mode()
    b.add_lighting()
    b.add_floor("Ground", -32000, 14000, -9000, 9000, utility="Ground", top_z=-2.0)
    b.add_floor("ApproachLane", -30000, 12000, -1600, 1600, surface="Asphalt", folder="Geometry/Lanes")
    b.add_player_start((-29000, 0, 100), yaw=0.0)

    rows = [
        # (nombre, x, malla, tamano cm, separacion en Y)
        ("Post", 2000.0, "Cylinder", (20.0, 20.0, 120.0), 300.0),
        ("Box", 4000.0, "Cube", (80.0, 80.0, 80.0), 300.0),
        ("LampPost", 6000.0, "Cylinder", (25.0, 25.0, 350.0), 500.0),
        ("Fence", 8000.0, "Cube", (10.0, 200.0, 100.0), 210.0),
    ]
    for name, x, mesh, size, spacing in rows:
        count = int(2700.0 // spacing) + 1
        y0 = -spacing * (count - 1) * 0.5
        for i in range(count):
            b.add_breakable("%s_%02d" % (name, i + 1), (x, y0 + i * spacing, size[2] * 0.5), size, mesh=mesh)
        b.add_text("Label_" + name, "Fila %s" % name, (x - 400.0, -1500.0, 250.0), yaw=180.0)

    # Muro de fin de carril y muros de choque en angulo (0/30/60 grados) en un carril paralelo.
    b.add_block("EndWall", 11000.0, 0.0, (100.0, 3200.0, 300.0), utility="Wall", folder="Geometry/Walls")
    b.add_floor("CrashLane", -30000, 12000, 3400, 6600, surface="Asphalt", folder="Geometry/Lanes")
    for i, angle in enumerate([0.0, 30.0, 60.0]):
        b.add_block("CrashWall_%02ddeg" % int(angle), 2000.0 + i * 4000.0, 5000.0, (100.0, 1200.0, 250.0),
                    yaw=angle, utility="Wall", folder="Geometry/Walls")
        b.add_text("Label_CrashWall_%02d" % int(angle), "Muro %.0f deg" % angle,
                   (1200.0 + i * 4000.0, 5000.0, 350.0), yaw=180.0)
    b.save()


def build_anim_room(b):
    """Sala de animacion: carril de locomocion, obstaculos de traversal, pendientes y escalones para IK."""
    b.open_map("L_AV_AnimRoom")
    b.set_game_mode()
    b.add_lighting()
    half = 4000.0
    b.add_floor("Floor", -half, half, -half, half, utility="Ground")
    for name, center, size in [
        ("Wall_N", (half + 50.0, 0.0, 200.0), (100.0, 2 * half + 200.0, 400.0)),
        ("Wall_S", (-half - 50.0, 0.0, 200.0), (100.0, 2 * half + 200.0, 400.0)),
        ("Wall_E", (0.0, half + 50.0, 200.0), (2 * half, 100.0, 400.0)),
        ("Wall_W", (0.0, -half - 50.0, 200.0), (2 * half, 100.0, 400.0)),
    ]:
        b.add_mesh(name, center, size, material=b.assets.utility_material("Wall"), folder="Geometry/Walls")
    b.add_player_start((-3600.0, 0.0, 100.0), yaw=0.0)

    # Carril de locomocion (y = -3000), despejado: idle/caminar/trotar/correr/parar recorren ~35 m.
    lane_y = -3000.0
    b.add_marker_line("LocomotionLane", -3500.0, 3500.0, lane_y - 500.0, every=500.0, width=20.0)
    b.add_marker_line("LocomotionLane_B", -3500.0, 3500.0, lane_y + 500.0, every=500.0, width=20.0)
    b.add_functional_test(
        "AVFT_LocomotionSpeed", "FT_Locomotion_Gaits", (-3500.0, lane_y, 0.0), yaw=0.0,
        props={"use_player_pawn": False},
        description="Quieto/caminar/trotar/correr/parar: el paso y los datos del AnimInstance siguen a la velocidad.")

    # Pendientes (y = -1500): rampas de 6 m de largo.
    for i, angle in enumerate(SLOPE_ANGLES_DEG):
        length = 600.0
        height = length * math.tan(math.radians(angle))
        x = -3200.0 + i * 1700.0
        b.add_ramp("Slope_%02ddeg" % int(angle), x, -1500.0, length, height, 300.0)
        b.add_text("Label_Slope_%02d" % int(angle), "%.0f deg" % angle, (x - 100.0, -1500.0, 250.0), yaw=180.0)

    # Escalones para IK de pies (y = 0) y bloques irregulares.
    for i, rise in enumerate(IK_STEP_RISES_CM):
        x = -3200.0 + i * 1500.0
        top_x, top_y, top_z = b.add_stairs("IKSteps_%dcm" % int(rise), x, 0.0, 5, rise, 45.0, 200.0, yaw=0.0)
        b.add_block("IKSteps_%dcm_Top" % int(rise), top_x + 100.0, top_y, (200.0, 200.0, top_z), utility="Platform",
                    folder="Geometry/Stairs")
        b.add_text("Label_IK_%d" % int(rise), "Escalon %.0f cm" % rise, (x - 100.0, 0.0, 250.0), yaw=180.0)
    for i in range(8):
        h = 5.0 + (i % 4) * 7.5
        b.add_block("Uneven_%02d" % (i + 1), 1500.0 + (i % 4) * 80.0, -200.0 + (i // 4) * 120.0, (80.0, 120.0, h),
                    utility="Platform", folder="Geometry/Uneven")

    # Vault (obstaculo fino, 30 cm de profundidad) y Mantle bajo (bloque profundo) en y = 1300.
    for i, height in enumerate(VAULT_HEIGHTS_CM):
        x = -3000.0 + i * 1000.0
        b.add_block("Vault_%dcm" % int(height), x, 1300.0, (30.0, 300.0, height), folder="Geometry/Traversal")
        b.add_text("Label_Vault_%d" % int(height), "Vault %.0f" % height, (x - 150.0, 1300.0, height + 120.0))
    for i, height in enumerate(MANTLE_LOW_HEIGHTS_CM):
        x = 500.0 + i * 1500.0
        b.add_block("MantleLow_%dcm" % int(height), x, 1300.0, (250.0, 300.0, height), folder="Geometry/Traversal")
        b.add_text("Label_MantleLow_%d" % int(height), "Mantle %.0f" % height, (x - 250.0, 1300.0, height + 120.0))

    # Mantle alto y caidas (DropDown) en y = 2800.
    for i, height in enumerate(MANTLE_HIGH_HEIGHTS_CM):
        x = -3000.0 + i * 1000.0
        b.add_block("MantleHigh_%dcm" % int(height), x, 2800.0, (300.0, 300.0, height), folder="Geometry/Traversal")
        b.add_text("Label_MantleHigh_%d" % int(height), "Mantle %.0f" % height, (x - 250.0, 2800.0, height + 120.0))
    for i, height in enumerate(DROP_HEIGHTS_CM):
        x = 800.0 + i * 1800.0
        b.add_block("Drop_%dcm" % int(height), x, 2800.0, (400.0, 400.0, height), utility="Platform",
                    folder="Geometry/Traversal")
        steps = int(math.ceil(height / 20.0))
        b.add_stairs("DropStairs_%dcm" % int(height), x - 200.0 - steps * 30.0, 2700.0, steps, height / steps, 30.0,
                     200.0, yaw=0.0)
        b.add_text("Label_Drop_%d" % int(height), "Caida %.0f" % height, (x, 2500.0, height + 150.0), yaw=90.0)
    b.save()


BUILDERS = {
    "DriveTrack": build_drive_track,
    "FallField": build_fall_field,
    "DestructionZone": build_destruction_zone,
    "AnimRoom": build_anim_room,
}


def parse_args(argv):
    parser = argparse.ArgumentParser(description="Genera los mapas de prueba de American Vice.")
    parser.add_argument("--maps", nargs="*", default=ALL_MAPS, choices=ALL_MAPS,
                        help="Mapas a generar (por defecto todos).")
    parser.add_argument("--reset-materials", action="store_true",
                        help="Reaplica friccion/colores por defecto a PhysicalMaterials y materiales existentes.")
    args, _unknown = parser.parse_known_args(argv)
    return args


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    assets = AssetCache(args.reset_materials)
    builder = MapBuilder(assets)

    # Crear los physmats aunque ningun mapa los use en esta corrida (P01 los busca por nombre).
    for surface in SURFACES:
        assets.physmat(surface)
        assets.surface_material(surface)

    failures = []
    for map_name in args.maps:
        try:
            BUILDERS[map_name](builder)
        except Exception as ex:
            error("Fallo %s: %s" % (map_name, ex))
            failures.append(map_name)
    assets.save_dirty()

    if failures:
        error("Mapas con error: " + ", ".join(failures))
    else:
        log("Listo: " + ", ".join(args.maps) + ". Correr las pruebas desde Session Frontend > Automation > "
            "Project.Functional Tests.")
    return 0 if not failures else 1


if __name__ == "__main__":
    main()
