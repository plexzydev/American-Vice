# American Vice - P15: crea/actualiza el schema y las bases de Pose Search (Motion Matching) desde el catalogo.
#   Schema: /Game/AV/Animations/PoseSearch/PSS_AV_Default (esqueleto del Mannequin, canales por defecto trayectoria + pose)
#   Bases:  /Game/AV/Animations/PoseSearch/PSD_<Nombre> por cada valor de la columna PoseSearchDatabase del CSV
#           (Standing, Crouching, Sprinting, Aiming, Wounded, InAir = claves de EAVLocomotionDatabaseKey de P10).
# Solo agrega animaciones ya importadas (secuencias A_ en /Game/AV/Animations/<Category>/). No borra entradas manuales;
# solo limpia entradas cuyo asset fue borrado.
#
# Uso: py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_pose_search.py" [--only Standing,Sprinting]
# Requiere el modulo AVAnimation compilado (UAVAnimCatalogLibrary: Pose Search no esta expuesto a Python).

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import av_ue_common as C  # noqa: E402


def _folder(cfg):
    return cfg["pose_search"]["folder"].rstrip("/")


def ensure_schema(cfg):
    C.require_unreal()
    unreal = C.unreal
    lib = C.av_library()
    if lib is None:
        return None
    pcfg = cfg["pose_search"]
    path = "%s/%s" % (_folder(cfg), pcfg["schema"])
    schema = C.load_asset(path)
    if schema is None:
        schema = C.create_data_asset(path, unreal.PoseSearchSchema)
        if schema is None:
            C.error("No se pudo crear el schema %s" % path)
            return None
        C.log("Schema creado: %s" % path)
    skeleton = C.load_asset(cfg["target_skeleton"])
    if skeleton is None:
        C.error("Esqueleto %s no encontrado." % cfg["target_skeleton"])
        return None
    mirror = C.load_asset(pcfg.get("mirror_data_table", "")) if pcfg.get("mirror_data_table") else None
    if not lib.initialize_pose_search_schema(schema, skeleton, mirror, int(pcfg.get("sample_rate", 30))):
        C.error("initialize_pose_search_schema fallo para %s" % path)
        return None
    C.save_asset(schema)
    return schema


def ensure_database(cfg, db_value, schema):
    unreal = C.unreal
    lib = C.av_library()
    path = "%s/%s" % (_folder(cfg), C.database_asset_name(cfg, db_value))
    db = C.load_asset(path)
    if db is None:
        db = C.create_data_asset(path, unreal.PoseSearchDatabase)
        if db is None:
            C.error("No se pudo crear %s" % path)
            return None, path
        C.log("Base creada: %s" % path)
    lib.set_pose_search_database_schema(db, schema)
    return db, path


def build_databases(cfg=None, only=None):
    """Devuelve {db_value: (path, agregadas, faltantes)}."""
    C.require_unreal()
    unreal = C.unreal
    cfg = cfg or C.load_config()
    lib = C.av_library()
    if lib is None:
        return {}
    schema = ensure_schema(cfg)
    if schema is None:
        return {}

    rows = C.read_catalog(C.project_path(cfg["catalog_csv"]))
    groups = {}
    for row in rows:
        db_value = row["PoseSearchDatabase"].strip()
        if db_value and (not only or db_value in only):
            groups.setdefault(db_value, []).append(row)

    disable_resel = bool(cfg["pose_search"].get("disable_reselection_for_non_looping"))
    summary = {}
    for db_value, db_rows in sorted(groups.items()):
        db, path = ensure_database(cfg, db_value, schema)
        if db is None:
            continue
        removed = lib.remove_invalid_pose_search_database_entries(db)
        if removed:
            C.log("%s: %d entradas invalidas quitadas." % (path, removed))
        added, missing = 0, []
        for row in db_rows:
            # Pose Search indexa secuencias: siempre la A_ aunque el catalogo apunte al montaje.
            seq = C.load_asset(C.anim_package_path(cfg, row["Category"], row["Name"]))
            if seq is None or not isinstance(seq, unreal.AnimSequenceBase):
                missing.append(row["Name"])
                continue
            looping = C.parse_bool(row["bLooping"])
            if lib.add_animation_to_pose_search_database(db, seq, C.parse_bool(row["bMirrorable"]),
                                                         disable_resel and not looping):
                added += 1
        C.save_asset(db)
        summary[db_value] = (path, added, missing)
        C.log("%s: %d animaciones en la base, %d pendientes de importar." % (path, added, len(missing)))

    C.log("Asignar en UAVLocomotionConfig::MotionMatchingDatabases (P10):")
    for db_value, (path, _a, _m) in sorted(summary.items()):
        C.log("  %s -> %s" % (db_value, path))
    return summary


def main(argv=None):
    opts = C.parse_cli(argv)
    cfg = C.load_config(opts.get("config") if isinstance(opts.get("config"), str) else None)
    build_databases(cfg, only=set(C.csv_list(opts.get("only"))) or None)


if __name__ == "__main__":
    main()
