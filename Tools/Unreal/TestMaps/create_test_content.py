# American Vice - contenido opcional para las pruebas (P19).
#
# Si existe /Game/AV/Vehicles/TestCar/SK_AV_TestCar (generado por Tools/Blender/generate_test_vehicle.py e importado
# con Tools/Unreal/Import), crea:
#   /Game/AV/Vehicles/TestCar/DA_AV_TestCar   UAVVehicleDefinition con ruedas, asientos y puertas del esqueleto de prueba
#   /Game/AV/Vehicles/TestCar/BP_AV_TestCar   Blueprint hijo de AAVVehicleBase con la malla y la definicion
#
# BP_AV_TestCar es la ruta por defecto de UAVDevToolsSettings::VehicleClasses["testcar"], asi que las pruebas
# (AAVFunctionalTestBase::SpawnTestVehicle) lo usan sin configurar nada. Si falta la malla, el script no hace nada
# y las pruebas de vehiculo se omiten con un aviso (no fallan).
#
# Uso (en el editor):
#   py "D:/UnrealProjects/AmericanVice/Tools/Unreal/TestMaps/create_test_content.py"
#   py ".../create_test_content.py" --reset     (reescribe los valores de DA_AV_TestCar aunque ya exista)

import argparse
import sys

import unreal

# ---------------------------------------------------------------------------------------------------------------------
# Configuracion
# ---------------------------------------------------------------------------------------------------------------------

TEST_CAR_DIR = "/Game/AV/Vehicles/TestCar"
SKELETAL_MESH = TEST_CAR_DIR + "/SK_AV_TestCar"
DEFINITION_NAME = "DA_AV_TestCar"
BLUEPRINT_NAME = "BP_AV_TestCar"

DEFINITION_CLASS = "/Script/AVVehicles.AVVehicleDefinition"
VEHICLE_BASE_CLASS = "/Script/AVVehicles.AVVehicleBase"

# Huesos del esqueleto de prueba (Tools/Blender/generate_test_vehicle.py: VEHICLE_BONES).
WHEELS = [
    # (hueso, delantera)
    ("wheel_fl", True),
    ("wheel_fr", True),
    ("wheel_rl", False),
    ("wheel_rr", False),
]
# Puertas: (nombre, lado, hueso, offset de entrada local (x, y, z) en cm). +Y es la derecha del vehiculo en UE;
# si la importacion espejo los lados, invertir el signo de Y aca.
DOORS = [
    ("FrontLeft", "LEFT", "door_fl", (20.0, -170.0, 0.0)),
    ("FrontRight", "RIGHT", "door_fr", (20.0, 170.0, 0.0)),
]
# Asientos: (nombre, rol, indice de puerta, socket/hueso).
SEATS = [
    ("Driver", "DRIVER", 0, "seat_fl"),
    ("Passenger", "PASSENGER", 1, "seat_fr"),
]
# Chasis fisico (UN cuerpo, caja) en el hueso raiz: cm, en espacio de la malla (X adelante, Z arriba, piso en Z=0);
# la funcion C++ lo pasa al espacio del hueso (la raiz viene rotada yaw 90 desde Blender).
# Cubre la carroceria desde body_bottom (0.30 m) hasta el techo (1.42 m) de Tools/Blender/config/test_vehicle.json;
# las ruedas quedan afuera (Chaos las resuelve con raycasts).
CHASSIS_BONE = "root"
CHASSIS_BOX_CENTER = (0.0, 0.0, 86.0)
CHASSIS_BOX_EXTENT = (215.0, 88.0, 56.0)
DEFINITION_VALUES = {
    "mass": 1300.0,
    "max_speed_kmh": 180.0,
}


def log(msg):
    unreal.log("[AVTestContent] " + msg)


def warn(msg):
    unreal.log_warning("[AVTestContent] " + msg)


def error(msg):
    unreal.log_error("[AVTestContent] " + msg)


def try_set(obj, prop, value, label):
    try:
        obj.set_editor_property(prop, value)
        return True
    except Exception as ex:
        warn("%s: no se pudo asignar %s (%s)" % (label, prop, ex))
        return False


def enum_value(enum_type, name):
    return getattr(enum_type, name)


# ---------------------------------------------------------------------------------------------------------------------
# Definicion (DataAsset)
# ---------------------------------------------------------------------------------------------------------------------

def fill_definition(definition):
    for key, value in DEFINITION_VALUES.items():
        try_set(definition, key, value, DEFINITION_NAME)
    try_set(definition, "display_name", unreal.Text("Test Car"), DEFINITION_NAME)

    wheels = []
    for bone, front in WHEELS:
        wheel = unreal.AVWheelDefinition()
        wheel.set_editor_property("bone_name", bone)
        wheel.set_editor_property("front", front)
        wheels.append(wheel)
    try_set(definition, "wheels", wheels, DEFINITION_NAME)

    doors = []
    for name, side, bone, offset in DOORS:
        door = unreal.AVDoorDefinition()
        door.set_editor_property("door_name", name)
        door.set_editor_property("side", enum_value(unreal.AVVehicleSide, side))
        door.set_editor_property("door_bone", bone)
        door.set_editor_property("entry_local_transform",
                                 unreal.Transform(location=unreal.Vector(*offset), rotation=unreal.Rotator(),
                                                  scale=unreal.Vector(1.0, 1.0, 1.0)))
        doors.append(door)
    try_set(definition, "doors", doors, DEFINITION_NAME)

    seats = []
    for name, role, door_index, socket in SEATS:
        seat = unreal.AVSeatDefinition()
        seat.set_editor_property("seat_name", name)
        seat.set_editor_property("role", enum_value(unreal.AVSeatRole, role))
        seat.set_editor_property("door_index", door_index)
        seat.set_editor_property("seat_socket", socket)
        seats.append(seat)
    try_set(definition, "seats", seats, DEFINITION_NAME)


def get_or_create_definition(asset_subsystem, asset_tools, reset):
    path = TEST_CAR_DIR + "/" + DEFINITION_NAME
    if asset_subsystem.does_asset_exist(path):
        definition = asset_subsystem.load_asset(path)
        if reset:
            fill_definition(definition)
            asset_subsystem.save_loaded_asset(definition, False)
            log("Actualizado " + path)
        else:
            log("Ya existe %s (usar --reset para reescribirlo)." % path)
        return definition

    definition_class = unreal.load_class(None, DEFINITION_CLASS)
    if not definition_class:
        raise RuntimeError("Clase %s no encontrada (AVVehicles compilado?)." % DEFINITION_CLASS)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", definition_class)
    definition = asset_tools.create_asset(DEFINITION_NAME, TEST_CAR_DIR, definition_class, factory)
    if not definition:
        raise RuntimeError("No se pudo crear " + path)
    fill_definition(definition)
    asset_subsystem.save_loaded_asset(definition, False)
    log("Creado " + path)
    return definition


# ---------------------------------------------------------------------------------------------------------------------
# Blueprint del vehiculo
# ---------------------------------------------------------------------------------------------------------------------

def get_or_create_blueprint(asset_subsystem, asset_tools):
    path = TEST_CAR_DIR + "/" + BLUEPRINT_NAME
    if asset_subsystem.does_asset_exist(path):
        return asset_subsystem.load_asset(path), False
    parent = unreal.load_class(None, VEHICLE_BASE_CLASS)
    if not parent:
        raise RuntimeError("Clase %s no encontrada (AVVehicles compilado?)." % VEHICLE_BASE_CLASS)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent)
    blueprint = asset_tools.create_asset(BLUEPRINT_NAME, TEST_CAR_DIR, unreal.Blueprint, factory)
    if not blueprint:
        raise RuntimeError("No se pudo crear " + path)
    log("Creado " + path)
    return blueprint, True


def configure_blueprint(asset_subsystem, blueprint, mesh, definition):
    path = TEST_CAR_DIR + "/" + BLUEPRINT_NAME
    generated = asset_subsystem.load_blueprint_class(path)
    if not generated:
        raise RuntimeError("No se pudo obtener la clase generada de " + path)
    cdo = unreal.get_default_object(generated)

    try_set(cdo, "vehicle_definition", definition, BLUEPRINT_NAME)

    # Malla heredada de AWheeledVehiclePawn (el AnimInstance nativo UAVVehicleAnimInstance lo pone AAVVehicleBase).
    mesh_component = None
    try:
        mesh_component = cdo.get_editor_property("mesh")
    except Exception:
        mesh_component = cdo.get_component_by_class(unreal.SkeletalMeshComponent)
    if mesh_component:
        mesh_component.set_skeletal_mesh_asset(mesh)
        try:
            has_physics = bool(mesh.get_editor_property("physics_asset"))
        except Exception:
            has_physics = True  # no se pudo consultar; las pruebas lo verifican igual
        if not has_physics:
            warn("SK_AV_TestCar no tiene PhysicsAsset: las pruebas de vehiculo se van a omitir hasta crearlo.")
    else:
        error("No se encontro el componente de malla en el CDO de " + BLUEPRINT_NAME)

    if hasattr(unreal, "BlueprintEditorLibrary"):
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    asset_subsystem.save_loaded_asset(blueprint, False)
    log("Configurado " + path)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Crea BP_AV_TestCar y DA_AV_TestCar si existe SK_AV_TestCar.")
    parser.add_argument("--reset", action="store_true", help="Reescribe los valores de DA_AV_TestCar.")
    args, _unknown = parser.parse_known_args(sys.argv[1:] if argv is None else argv)

    asset_subsystem = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    if not asset_subsystem.does_asset_exist(SKELETAL_MESH):
        warn("No existe %s: no se crea contenido. Las pruebas de vehiculo se omitiran (no fallan). "
             "Generarlo con Tools/Blender/generate_test_vehicle.py e importarlo con Tools/Unreal/Import." % SKELETAL_MESH)
        return 0
    mesh = asset_subsystem.load_asset(SKELETAL_MESH)

    # El PhysicsAsset que crea el importador es un ragdoll de varios cuerpos unidos por constraints (puertas, capot,
    # ruedas...): Chaos Vehicles necesita un solo cuerpo rigido. Se rehace como un solo chasis.
    if hasattr(unreal, "AVTestContentLibrary"):
        if unreal.AVTestContentLibrary.build_vehicle_chassis_physics(
                mesh, CHASSIS_BONE, unreal.Vector(*CHASSIS_BOX_CENTER), unreal.Vector(*CHASSIS_BOX_EXTENT)):
            physics_asset = mesh.get_editor_property("physics_asset")
            asset_subsystem.save_loaded_asset(physics_asset, False)
            asset_subsystem.save_loaded_asset(mesh, False)
            log("Chasis fisico rehecho en %s" % physics_asset.get_path_name())
        else:
            warn("No se pudo rehacer el chasis fisico (ver LogAVTests).")
    else:
        warn("unreal.AVTestContentLibrary no existe (AVTesting compilado?): el chasis fisico queda como lo importo el FBX.")

    try:
        definition = get_or_create_definition(asset_subsystem, asset_tools, args.reset)
        blueprint, _created = get_or_create_blueprint(asset_subsystem, asset_tools)
        configure_blueprint(asset_subsystem, blueprint, mesh, definition)
    except Exception as ex:
        error(str(ex))
        return 1

    log("Listo. BP_AV_TestCar coincide con UAVDevToolsSettings::VehicleClasses['testcar']; "
        "para otro auto configurar 'American Vice Tests > Test Vehicle Class'.")
    return 0


if __name__ == "__main__":
    main()
