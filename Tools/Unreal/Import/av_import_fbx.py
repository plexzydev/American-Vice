# American Vice - P15: importacion por lote de FBX de animacion (salida de P14) al proyecto.
#   Art/Export/manifest.json -> /Game/AV/Animations/<Category>/<AnimId>  (+ montaje AM_<...> para acciones)
#   Con retarget habilitado en la config: importa al esqueleto fuente en _Source/ y retargetea al Mannequin (av_retarget).
#   Al final sincroniza el catalogo (CSV + DT_AnimCatalog).
#
# Uso en el editor (Output Log, modo Cmd):
#   py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_import_fbx.py" [--only A_Loco_Idle,A_Loco_Walk_Fwd]
#      [--category Locomotion] [--force] [--dry-run] [--no-montage] [--no-catalog] [--test-car] [--manifest ruta]
# Por linea de comandos (sin abrir el editor):
#   UnrealEditor-Cmd.exe AmericanVice.uproject -run=pythonscript -script="Tools/Unreal/Import/av_import_fbx.py --force"

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import av_ue_common as C  # noqa: E402

MTIME_TAG = "AV_SourceMTime"


# ---------------------------------------------------------------- opciones de importacion

def _build_anim_import_ui(cfg, skeleton, fps):
    """UFbxImportUI para importar SOLO animacion sobre un esqueleto existente (legacy o convertido por Interchange)."""
    unreal = C.unreal
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", False)
    ui.set_editor_property("import_animations", True)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("automated_import_should_detect_type", False)
    ui.set_editor_property("skeleton", skeleton)
    anim_type = C.enum_value("FBXImportType", "FBXIT_ANIMATION")
    if anim_type is not None:
        ui.set_editor_property("mesh_type_to_import", anim_type)
        ui.set_editor_property("original_import_type", anim_type)

    data = ui.get_editor_property("anim_sequence_import_data")
    length = C.enum_value("FBXAnimationLengthImportType", "FBXALIT_EXPORTED_TIME")
    if length is not None:
        data.set_editor_property("animation_length", length)
    data.set_editor_property("import_bone_tracks", True)
    data.set_editor_property("import_custom_attribute", True)
    data.set_editor_property("remove_redundant_keys", False)
    data.set_editor_property("snap_to_closest_frame_boundary", True)
    data.set_editor_property("import_uniform_scale", float(cfg.get("import_uniform_scale", 1.0)))
    if fps:
        data.set_editor_property("use_default_sample_rate", False)
        data.set_editor_property("custom_sample_rate", int(fps))
    return ui


def _build_task(cfg, fbx_file, destination_folder, asset_name, options):
    unreal = C.unreal
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", fbx_file)
    task.set_editor_property("destination_path", destination_folder)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    task.set_editor_property("options", options)
    # "legacy": FbxFactory explicito -> AssetTools no usa Interchange y respeta destination_name y la reimportacion en sitio.
    if str(cfg.get("importer", "legacy")).lower() == "legacy" and hasattr(unreal, "FbxFactory"):
        task.set_editor_property("factory", unreal.FbxFactory())
    return task


def _find_imported(task, wanted_class_name):
    """Primer objeto importado de la clase pedida (Interchange puede ponerle otro nombre)."""
    unreal = C.unreal
    wanted = getattr(unreal, wanted_class_name)
    try:
        for obj in task.get_objects():
            if isinstance(obj, wanted):
                return obj
    except Exception:  # noqa: BLE001
        pass
    for path in task.get_editor_property("imported_object_paths") or []:
        obj = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(obj, wanted):
            return obj
    return None


def _ensure_at_path(asset, package_path):
    """Si el importador uso otro nombre (Interchange), mueve el asset al path esperado."""
    unreal = C.unreal
    if asset is None:
        return None
    current = unreal.EditorAssetLibrary.get_path_name_for_loaded_asset(asset)
    if C.package_from_object_path(current) == package_path:
        return asset
    if C.asset_exists(package_path):
        C.warn("El importador creo %s pero %s ya existe; se conserva el existente (usa importer=legacy para reimportar en sitio)."
               % (current, package_path))
        return C.load_asset(package_path)
    if unreal.EditorAssetLibrary.rename_loaded_asset(asset, package_path):
        return C.load_asset(package_path)
    C.error("No se pudo mover %s a %s" % (current, package_path))
    return asset


# ---------------------------------------------------------------- post-proceso

def _apply_sequence_settings(sequence, row, entry):
    loop = C.parse_bool(row["bLooping"]) if row else bool(entry.get("loop"))
    root_motion = C.parse_bool(row["bRootMotion"]) if row else bool(entry.get("root_motion"))
    sequence.set_editor_property("enable_root_motion", root_motion)
    try:
        sequence.set_editor_property("loop", loop)
    except Exception:  # noqa: BLE001 - bLoop puede no existir en otra version
        pass


def _ensure_montage(cfg, sequence, row, category, anim_id):
    """Crea AM_<...> desde la secuencia (una sola vez) y fija el slot (FullBody/UpperBody/Additive)."""
    unreal = C.unreal
    mcfg = cfg["montages"]
    if not mcfg.get("enabled", True) or row is None:
        return None
    if category in mcfg.get("skip_categories", []):
        return None
    if mcfg.get("skip_looping", True) and C.parse_bool(row["bLooping"]):
        return None
    if mcfg.get("skip_additive", True) and C.is_additive_row(row):
        return None

    package_path = C.montage_package_path(cfg, category, anim_id)
    montage = C.load_asset(package_path)
    if montage is None:
        folder, name = C.split_package_path(package_path)
        factory = unreal.AnimMontageFactory()
        # Solo SourceAnimation: la fabrica toma el esqueleto de la secuencia (TargetSkeleton distinto haria check()).
        factory.set_editor_property("source_animation", sequence)
        montage = C.asset_tools().create_asset(name, folder, unreal.AnimMontage, factory)
        if montage is None:
            C.error("No se pudo crear el montaje %s" % package_path)
            return None
        C.log("Montaje creado: %s" % package_path)
    lib = C.av_library()
    if lib is not None:
        lib.set_montage_slot_name(montage, C.montage_slot_for_row(cfg, row))
    C.save_asset(montage)
    return montage


def _is_up_to_date(package_path, fbx_file):
    asset = C.load_asset(package_path)
    if asset is None:
        return False
    tag = C.unreal.EditorAssetLibrary.get_metadata_tag(asset, MTIME_TAG)
    return tag == str(int(os.path.getmtime(fbx_file)))


# ---------------------------------------------------------------- importacion

def import_animations(cfg=None, only=None, category=None, force=False, dry_run=False,
                      create_montages=True, manifest=None, sync_catalog=True):
    """Importa el lote. Devuelve lista de resultados [{id, category, file, asset_path, loop, root_motion}]."""
    C.require_unreal()
    unreal = C.unreal
    cfg = cfg or C.load_config()
    if not create_montages:
        cfg["montages"]["enabled"] = False

    rows = C.read_catalog(C.project_path(cfg["catalog_csv"]))
    by_name = {r["Name"]: r for r in rows}
    entries = C.read_manifest(cfg, manifest)
    if only:
        entries = [e for e in entries if e["id"] in only]
    if category:
        entries = [e for e in entries if (by_name.get(e["id"], {}).get("Category") or e["category"]) == category]
    if not entries:
        C.warn("No hay FBX para importar (manifest vacio o filtros sin coincidencias).")
        return []

    retarget_cfg = cfg["retarget"]
    use_retarget = bool(retarget_cfg.get("enabled"))
    if use_retarget:
        import av_retarget  # noqa: WPS433 - solo si hace falta
        skeleton = av_retarget.ensure_source_skeleton(cfg)
    else:
        skeleton = C.load_asset(cfg["target_skeleton"])
    if skeleton is None:
        C.error("Esqueleto de importacion no encontrado (target_skeleton / retarget.source_skeleton).")
        return []

    # Tareas: una por FBX (import_asset_tasks procesa en lote con una sola barra de progreso).
    plan = []
    for entry in entries:
        row = by_name.get(entry["id"])
        cat = (row["Category"] if row else entry["category"]) or "Locomotion"
        if cat not in C.CATEGORIES:
            C.warn("%s: categoria '%s' invalida, se omite." % (entry["id"], cat))
            continue
        final_path = C.anim_package_path(cfg, cat, entry["id"])
        if use_retarget:
            import_folder = "%s/%s" % (retarget_cfg["source_animations_root"].rstrip("/"), cat)
        else:
            import_folder = "%s/%s" % (cfg["animations_root"].rstrip("/"), cat)
        import_path = "%s/%s" % (import_folder, entry["id"])
        if not force and _is_up_to_date(final_path, entry["file"]):
            C.log("%s sin cambios (usa --force para reimportar)." % entry["id"])
            continue
        plan.append((entry, row, cat, import_folder, import_path, final_path))

    if dry_run:
        for entry, _row, cat, _f, import_path, final_path in plan:
            C.log("[dry-run] %s -> %s%s" % (entry["file"], import_path, "" if import_path == final_path else " -> " + final_path))
        return []
    if not plan:
        return []

    tasks = []
    for entry, _row, _cat, import_folder, _ip, _fp in plan:
        C.ensure_directory(import_folder)
        fps = entry.get("fps") or cfg.get("default_fps")
        options = _build_anim_import_ui(cfg, skeleton, fps)
        tasks.append(_build_task(cfg, entry["file"], import_folder, entry["id"], options))
    C.log("Importando %d FBX..." % len(tasks))
    C.asset_tools().import_asset_tasks(tasks)

    imported = []  # (entry, row, cat, sequence en import_path, final_path)
    for task, (entry, row, cat, _folder, import_path, final_path) in zip(tasks, plan):
        sequence = _find_imported(task, "AnimSequence")
        sequence = _ensure_at_path(sequence, import_path)
        if sequence is None:
            C.error("%s: la importacion no produjo un AnimSequence (revisar esqueleto/FBX)." % entry["id"])
            continue
        imported.append((entry, row, cat, sequence, final_path))

    if use_retarget and imported:
        import av_retarget  # noqa: WPS433
        retargeted = av_retarget.retarget_sequences(cfg, [(seq, cat) for _e, _r, cat, seq, _fp in imported])
        fixed = []
        for (entry, row, cat, _src, final_path) in imported:
            seq = retargeted.get(final_path)
            if seq is None:
                C.error("%s: el retarget no genero %s" % (entry["id"], final_path))
                continue
            fixed.append((entry, row, cat, seq, final_path))
        imported = fixed

    results = []
    with unreal.ScopedSlowTask(len(imported), "AV: post-proceso de animaciones") as slow:
        slow.make_dialog(False)
        for entry, row, cat, sequence, final_path in imported:
            slow.enter_progress_frame(1, entry["id"])
            _apply_sequence_settings(sequence, row, entry)
            unreal.EditorAssetLibrary.set_metadata_tag(sequence, MTIME_TAG, str(int(os.path.getmtime(entry["file"]))))
            C.save_asset(sequence)
            asset_path = final_path
            montage = _ensure_montage(cfg, sequence, row, cat, entry["id"])
            if montage is not None:
                asset_path = C.montage_package_path(cfg, cat, entry["id"])
            results.append({"id": entry["id"], "category": cat, "file": entry["file"], "asset_path": asset_path,
                            "loop": entry.get("loop"), "root_motion": entry.get("root_motion")})
            C.log("OK %s -> %s" % (entry["id"], asset_path))

    if sync_catalog:
        import av_catalog  # noqa: WPS433
        av_catalog.sync_catalog(cfg, import_results=results)
    C.log("Importacion terminada: %d/%d animaciones." % (len(results), len(plan)))
    return results


def import_test_car(cfg=None, force=False):
    """Opcional: Art/Export/Vehicles/SK_AV_TestCar.fbx -> /Game/AV/Vehicles/TestCar/ (malla esqueletal + morphs + fisica)."""
    C.require_unreal()
    unreal = C.unreal
    cfg = cfg or C.load_config()
    tcfg = cfg["test_car"]
    fbx = C.project_path(tcfg["fbx"])
    if not os.path.isfile(fbx):
        C.warn("No existe %s (lo genera P14 generate_test_vehicle.py)." % fbx)
        return None
    package_path = "%s/%s" % (tcfg["destination"].rstrip("/"), tcfg["name"])
    if not force and _is_up_to_date(package_path, fbx):
        C.log("Auto de prueba sin cambios.")
        return C.load_asset(package_path)

    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("import_materials", True)
    ui.set_editor_property("import_textures", True)
    ui.set_editor_property("create_physics_asset", bool(tcfg.get("create_physics_asset", True)))
    ui.set_editor_property("automated_import_should_detect_type", False)
    mesh_type = C.enum_value("FBXImportType", "FBXIT_SKELETAL_MESH")
    if mesh_type is not None:
        ui.set_editor_property("mesh_type_to_import", mesh_type)
        ui.set_editor_property("original_import_type", mesh_type)
    sk_data = ui.get_editor_property("skeletal_mesh_import_data")
    sk_data.set_editor_property("import_morph_targets", bool(tcfg.get("import_morph_targets", True)))
    sk_data.set_editor_property("import_uniform_scale", float(cfg.get("import_uniform_scale", 1.0)))

    C.ensure_directory(tcfg["destination"])
    task = _build_task(cfg, fbx, tcfg["destination"], tcfg["name"], ui)
    C.asset_tools().import_asset_tasks([task])
    mesh = _ensure_at_path(_find_imported(task, "SkeletalMesh"), package_path)
    if mesh is None:
        C.error("La importacion del auto de prueba no produjo un SkeletalMesh.")
        return None
    unreal.EditorAssetLibrary.set_metadata_tag(mesh, MTIME_TAG, str(int(os.path.getmtime(fbx))))
    C.save_asset(mesh)
    unreal.EditorAssetLibrary.save_directory(tcfg["destination"], True, True)
    C.log("Auto de prueba importado: %s" % package_path)
    return mesh


def main(argv=None):
    opts = C.parse_cli(argv)
    cfg = C.load_config(opts.get("config") if isinstance(opts.get("config"), str) else None)
    if opts.get("test_car") or opts.get("test_car_only"):
        import_test_car(cfg, force=bool(opts.get("force")))
        if opts.get("test_car_only"):
            return
    import_animations(
        cfg,
        only=set(C.csv_list(opts.get("only"))) or None,
        category=opts.get("category") if isinstance(opts.get("category"), str) else None,
        force=bool(opts.get("force")),
        dry_run=bool(opts.get("dry_run")),
        create_montages=not opts.get("no_montage"),
        manifest=opts.get("manifest") if isinstance(opts.get("manifest"), str) else None,
        sync_catalog=not opts.get("no_catalog"),
    )


if __name__ == "__main__":
    main()
