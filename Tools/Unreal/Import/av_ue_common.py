# American Vice - P15: utilidades compartidas de los scripts de importacion (Tools/Unreal/Import).
# Funciona dentro del editor de Unreal (modulo `unreal`) y tambien fuera (validacion del CSV con Python normal).

import csv
import io
import json
import os
import sys

try:
    import unreal  # noqa: F401  (solo existe dentro del editor)
except ImportError:  # fuera del editor: solo funciones de CSV/manifest
    unreal = None

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()

# Cabecera exacta del contrato (Docs/Architecture.md, P15).
CSV_HEADER = ["Name", "Category", "Scene", "Description", "Status", "SourceFile", "Asset",
              "PoseSearchDatabase", "bLooping", "bRootMotion", "bMirrorable", "Priority", "Notes"]

# Mismo orden que EAVAnimCategory / EAVAnimCatalogStatus (Source/AVAnimation/Public/Catalog/AVAnimCatalogRow.h).
CATEGORIES = ["Locomotion", "Parkour", "Vehicle", "Melee", "Weapons", "Reactions", "Police", "Robbery",
              "Pedestrian", "Social", "Phone", "Arrest", "Loot", "Hideout", "Gang"]
STATUSES = ["Pending", "InProgress", "Created", "Imported", "Integrated"]

DEFAULT_CONFIG_FILE = "av_import_config.json"


# ---------------------------------------------------------------- logging

def log(msg):
    if unreal:
        unreal.log("[AVImport] " + msg)
    else:
        print("[AVImport] " + msg)


def warn(msg):
    if unreal:
        unreal.log_warning("[AVImport] " + msg)
    else:
        print("[AVImport][WARN] " + msg)


def error(msg):
    if unreal:
        unreal.log_error("[AVImport] " + msg)
    else:
        print("[AVImport][ERROR] " + msg, file=sys.stderr)


# ---------------------------------------------------------------- rutas / config

def find_project_dir():
    """Raiz del proyecto (carpeta del .uproject)."""
    if unreal:
        try:
            # UKismetSystemLibrary::GetProjectDirectory (ruta absoluta con / final).
            path = unreal.SystemLibrary.get_project_directory()
            if path and os.path.isdir(path):
                return os.path.normpath(os.path.abspath(path))
        except Exception:  # noqa: BLE001 - fallback por disco
            pass
    cur = SCRIPT_DIR
    for _ in range(8):
        if any(f.endswith(".uproject") for f in os.listdir(cur)):
            return os.path.normpath(cur)
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    return os.path.normpath(os.path.join(SCRIPT_DIR, "..", "..", ".."))


def project_path(rel):
    """Convierte una ruta relativa al proyecto en absoluta (deja intactas las absolutas)."""
    if not rel:
        return ""
    if os.path.isabs(rel):
        return os.path.normpath(rel)
    return os.path.normpath(os.path.join(find_project_dir(), rel))


def to_project_relative(path):
    try:
        rel = os.path.relpath(os.path.abspath(path), find_project_dir())
    except ValueError:  # otra unidad
        return path.replace("\\", "/")
    return rel.replace("\\", "/")


def _deep_merge(base, override):
    for key, value in override.items():
        if isinstance(value, dict) and isinstance(base.get(key), dict):
            _deep_merge(base[key], value)
        else:
            base[key] = value
    return base


_DEFAULTS = {
    "export_root": "Art/Export",
    "animations_export_root": "Art/Export/Animations",
    "manifest": "Art/Export/manifest.json",
    "catalog_csv": "Content/Data/AnimCatalog.csv",
    "catalog_datatable": "/Game/Data/DT_AnimCatalog",
    "animations_root": "/Game/AV/Animations",
    "importer": "legacy",
    "default_fps": 30,
    "import_uniform_scale": 1.0,
    "save_after_import": True,
    "target_skeleton": "/Game/Characters/Mannequins/Meshes/SK_Mannequin",
    "target_mesh": "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple",
    "montages": {"enabled": True, "prefix": "AM_", "strip_prefix": "A_", "default_slot": "FullBody",
                 "skip_categories": [], "skip_looping": True, "skip_additive": True, "category_slots": {}},
    "retarget": {"enabled": False, "source_animations_root": "/Game/AV/Animations/_Source",
                 "source_mesh_fbx": "", "source_mesh": "", "source_skeleton": "",
                 "retarget_folder": "/Game/AV/Animations/Retarget",
                 "ik_rig_source": "IK_AV_Base", "ik_rig_target": "IK_AV_Mannequin",
                 "retargeter": "RTG_AV_BaseToMannequin"},
    "pose_search": {"folder": "/Game/AV/Animations/PoseSearch", "schema": "PSS_AV_Default",
                    "database_prefix": "PSD_", "sample_rate": 30, "mirror_data_table": "",
                    "disable_reselection_for_non_looping": False},
    "test_car": {"fbx": "Art/Export/Vehicles/SK_AV_TestCar.fbx", "destination": "/Game/AV/Vehicles/TestCar",
                 "name": "SK_AV_TestCar", "create_physics_asset": True, "import_morph_targets": True},
}


def load_config(path=None):
    """Defaults de codigo + av_import_config.json (si existe). Nunca falla por config ausente."""
    cfg = json.loads(json.dumps(_DEFAULTS))
    path = path or os.path.join(SCRIPT_DIR, DEFAULT_CONFIG_FILE)
    if os.path.isfile(path):
        with open(path, "r", encoding="utf-8") as f:
            _deep_merge(cfg, json.load(f))
    else:
        warn("No se encontro %s; uso defaults de codigo." % path)
    return cfg


# ---------------------------------------------------------------- catalogo CSV

def parse_bool(value):
    return str(value).strip().lower() in ("true", "1", "yes", "y")


def bool_str(value):
    return "True" if value else "False"


def status_rank(status):
    return STATUSES.index(status) if status in STATUSES else 0


def promote_status(row, new_status):
    """Solo avanza el estado (nunca pisa Integrated con Imported, etc.). Devuelve True si cambio."""
    if status_rank(new_status) > status_rank(row.get("Status", "Pending")):
        row["Status"] = new_status
        return True
    return False


def read_catalog(csv_path):
    """Devuelve lista de dicts (orden del archivo). Lanza ValueError si la cabecera no es la del contrato."""
    with open(csv_path, "r", encoding="utf-8-sig", newline="") as f:
        reader = csv.reader(f)
        header = next(reader, None)
        if header != CSV_HEADER:
            raise ValueError("Cabecera de %s invalida: %s" % (csv_path, header))
        rows = []
        for values in reader:
            if not values or not any(v.strip() for v in values):
                continue
            values = (values + [""] * len(CSV_HEADER))[:len(CSV_HEADER)]
            rows.append(dict(zip(CSV_HEADER, values)))
    return rows


def catalog_to_csv_string(rows):
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\r\n")
    writer.writerow(CSV_HEADER)
    for row in rows:
        writer.writerow([row.get(k, "") for k in CSV_HEADER])
    return buf.getvalue()


def write_catalog(csv_path, rows):
    """Escribe solo si cambio el contenido (evita tocar el archivo en el control de versiones)."""
    text = catalog_to_csv_string(rows)
    old = None
    if os.path.isfile(csv_path):
        with open(csv_path, "r", encoding="utf-8-sig", newline="") as f:
            old = f.read()
    if old == text:
        return False
    os.makedirs(os.path.dirname(csv_path), exist_ok=True)
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    return True


def validate_catalog(rows):
    """Lista de problemas (vacia = OK). No depende de Unreal."""
    problems = []
    seen = set()
    for i, row in enumerate(rows, start=2):
        name = row["Name"].strip()
        where = "linea %d (%s)" % (i, name or "?")
        if not name:
            problems.append("%s: Name vacio" % where)
        elif not all(c.isalnum() or c == "_" for c in name):
            problems.append("%s: Name con caracteres invalidos (solo A-Z, 0-9, _)" % where)
        if name in seen:
            problems.append("%s: Name duplicado" % where)
        seen.add(name)
        if row["Category"] not in CATEGORIES:
            problems.append("%s: Category '%s' no existe en EAVAnimCategory" % (where, row["Category"]))
        if row["Status"] not in STATUSES:
            problems.append("%s: Status '%s' no existe en EAVAnimCatalogStatus" % (where, row["Status"]))
        for key in ("bLooping", "bRootMotion", "bMirrorable"):
            if row[key] not in ("True", "False"):
                problems.append("%s: %s debe ser True/False" % (where, key))
        try:
            if not 1 <= int(row["Priority"]) <= 3:
                problems.append("%s: Priority fuera de [1,3]" % where)
        except ValueError:
            problems.append("%s: Priority no es entero" % where)
        if row["Asset"] and not row["Asset"].startswith("/"):
            problems.append("%s: Asset debe ser ruta de objeto /Game/..." % where)
        for key, value in row.items():
            if any(ord(c) > 127 for c in value):
                problems.append("%s: %s tiene caracteres no ASCII" % (where, key))
    return problems


def default_source_file(cfg, category, anim_id):
    return "%s/%s/%s.fbx" % (cfg["animations_export_root"].rstrip("/"), category, anim_id)


# ---------------------------------------------------------------- rutas de contenido

def anim_package_path(cfg, category, anim_id):
    return "%s/%s/%s" % (cfg["animations_root"].rstrip("/"), category, anim_id)


def montage_name(cfg, anim_id):
    m = cfg["montages"]
    base = anim_id[len(m["strip_prefix"]):] if m["strip_prefix"] and anim_id.startswith(m["strip_prefix"]) else anim_id
    return m["prefix"] + base


def montage_package_path(cfg, category, anim_id):
    return "%s/%s/%s" % (cfg["animations_root"].rstrip("/"), category, montage_name(cfg, anim_id))


def object_path(package_path):
    """/Game/A/B -> /Game/A/B.B (formato de TSoftObjectPtr en el CSV)."""
    if not package_path:
        return ""
    if "." in package_path.rsplit("/", 1)[-1]:
        return package_path
    return "%s.%s" % (package_path, package_path.rsplit("/", 1)[-1])


def package_from_object_path(path):
    return path.split(".", 1)[0] if path else ""


def split_package_path(package_path):
    folder, name = package_path.rsplit("/", 1)
    return folder, name


def database_asset_name(cfg, db_value):
    prefix = cfg["pose_search"]["database_prefix"]
    db_value = db_value.strip()
    return db_value if db_value.startswith(prefix) else prefix + db_value


def montage_slot_for_row(cfg, row):
    """Slot del montaje: 'Slot X' en Notes > category_slots > default_slot."""
    notes = row.get("Notes", "")
    for token in notes.replace(",", ";").split(";"):
        token = token.strip()
        if token.lower().startswith("slot "):
            return token.split()[1]
    return cfg["montages"]["category_slots"].get(row.get("Category", ""), cfg["montages"]["default_slot"])


def is_additive_row(row):
    text = (row.get("Name", "") + " " + row.get("Description", "") + " " + row.get("Notes", "")).lower()
    return "additive" in text or "aditiva" in text or "slot additive" in text


# ---------------------------------------------------------------- manifest de P14

def read_manifest(cfg, manifest_path=None):
    """[{id, category, file(abs), frames, fps, loop, root_motion}] desde Art/Export/manifest.json.
    Si no hay manifest, escanea Art/Export/Animations/<Category>/*.fbx."""
    manifest_path = project_path(manifest_path or cfg["manifest"])
    entries = []
    if os.path.isfile(manifest_path):
        with open(manifest_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        if isinstance(data, dict):  # tolera {"animations": [...]}
            data = data.get("animations", data.get("entries", []))
        base_dirs = [find_project_dir(), project_path(cfg["export_root"]), os.path.dirname(manifest_path)]
        for item in data:
            anim_id = str(item.get("id", "")).strip()
            rel = str(item.get("file", "")).strip()
            if not anim_id or not rel:
                warn("Entrada de manifest sin id/file: %s" % item)
                continue
            abs_file = rel if os.path.isabs(rel) else None
            if not abs_file:
                for base in base_dirs:
                    candidate = os.path.normpath(os.path.join(base, rel))
                    if os.path.isfile(candidate):
                        abs_file = candidate
                        break
            if not abs_file:
                warn("FBX del manifest no encontrado: %s (%s)" % (rel, anim_id))
                continue
            entries.append({
                "id": anim_id,
                "category": str(item.get("category", "")).strip(),
                "file": abs_file,
                "frames": item.get("frames"),
                "fps": item.get("fps"),
                "loop": item.get("loop"),
                "root_motion": item.get("root_motion"),
            })
        return entries

    warn("Sin manifest (%s): escaneo %s" % (manifest_path, cfg["animations_export_root"]))
    root = project_path(cfg["animations_export_root"])
    if not os.path.isdir(root):
        return entries
    for category in sorted(os.listdir(root)):
        cat_dir = os.path.join(root, category)
        if not os.path.isdir(cat_dir):
            continue
        for fname in sorted(os.listdir(cat_dir)):
            if fname.lower().endswith(".fbx"):
                entries.append({"id": os.path.splitext(fname)[0], "category": category,
                                "file": os.path.join(cat_dir, fname), "frames": None, "fps": None,
                                "loop": None, "root_motion": None})
    return entries


# ---------------------------------------------------------------- helpers de editor

def require_unreal():
    if unreal is None:
        raise RuntimeError("Este script debe ejecutarse dentro del editor de Unreal (py ... o -run=pythonscript).")


def enum_value(enum_name, value_name):
    """unreal.<enum_name>.<value_name> sin romper si el nombre cambio entre versiones."""
    enum_cls = getattr(unreal, enum_name, None)
    if enum_cls is None:
        return None
    return getattr(enum_cls, value_name, None)


def asset_tools():
    return unreal.AssetToolsHelpers.get_asset_tools()


def asset_exists(package_path):
    return bool(package_path) and unreal.EditorAssetLibrary.does_asset_exist(package_path)


def load_asset(package_path):
    if not asset_exists(package_path):
        return None
    return unreal.EditorAssetLibrary.load_asset(package_path)


def ensure_directory(content_dir):
    if not unreal.EditorAssetLibrary.does_directory_exist(content_dir):
        unreal.EditorAssetLibrary.make_directory(content_dir)


def save_asset(asset):
    if asset is not None:
        unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def create_data_asset(package_path, asset_class):
    """Crea un UDataAsset (ej. PoseSearchSchema/Database) con UDataAssetFactory (sin dialogos)."""
    folder, name = split_package_path(package_path)
    ensure_directory(folder)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", asset_class)
    return asset_tools().create_asset(name, folder, asset_class, factory)


def av_library():
    """UAVAnimCatalogLibrary (C++ del modulo AVAnimation). None si el modulo no esta compilado."""
    lib = getattr(unreal, "AVAnimCatalogLibrary", None)
    if lib is None:
        error("unreal.AVAnimCatalogLibrary no existe: compila el modulo AVAnimation y reinicia el editor.")
    return lib


def parse_cli(argv=None):
    """Parser minimo: --flag y --key value. argv por defecto = sys.argv[1:]."""
    argv = list(sys.argv[1:] if argv is None else argv)
    opts = {}
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("--"):
            key = arg[2:].replace("-", "_")
            if "=" in key:
                key, value = key.split("=", 1)
                opts[key] = value
            elif i + 1 < len(argv) and not argv[i + 1].startswith("--"):
                opts[key] = argv[i + 1]
                i += 1
            else:
                opts[key] = True
        i += 1
    return opts


def csv_list(value):
    if not value or value is True:
        return []
    return [v.strip() for v in str(value).split(",") if v.strip()]
