# American Vice - P15: retarget al Mannequin con IK Rig / IK Retargeter.
# Solo hace falta si las animaciones NO vienen ya en el esqueleto compatible con SK_Mannequin
# (P14 retargetea en Blender al esqueleto base; si los nombres/proporciones coinciden se importa directo y esto no se usa).
#
#   --setup                         crea/actualiza IK_AV_Base, IK_AV_Mannequin y RTG_AV_BaseToMannequin en /Game/AV/Animations/Retarget/
#   --source-folder /Game/... --target-folder /Game/...   retargetea todas las AnimSequence de una carpeta
#   (sin argumentos)                retargetea retarget.source_animations_root/<Category> -> animations_root/<Category>
#
# Uso: py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_retarget.py" --setup

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import av_ue_common as C  # noqa: E402


def _retarget_path(cfg, key):
    rcfg = cfg["retarget"]
    return "%s/%s" % (rcfg["retarget_folder"].rstrip("/"), rcfg[key])


# ---------------------------------------------------------------- malla/esqueleto fuente

def ensure_source_mesh(cfg):
    """Malla esqueletal del esqueleto base de P14 (la importa del FBX si falta)."""
    C.require_unreal()
    unreal = C.unreal
    rcfg = cfg["retarget"]
    mesh = C.load_asset(rcfg["source_mesh"])
    if mesh is not None:
        return mesh
    fbx = C.project_path(rcfg.get("source_mesh_fbx", ""))
    if not fbx or not os.path.isfile(fbx):
        C.error("Falta la malla fuente %s y su FBX %s (exportarla desde Blender con el esqueleto base)."
                % (rcfg["source_mesh"], rcfg.get("source_mesh_fbx")))
        return None
    folder, name = C.split_package_path(rcfg["source_mesh"])
    C.ensure_directory(folder)
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("create_physics_asset", False)
    ui.set_editor_property("automated_import_should_detect_type", False)
    mesh_type = C.enum_value("FBXImportType", "FBXIT_SKELETAL_MESH")
    if mesh_type is not None:
        ui.set_editor_property("mesh_type_to_import", mesh_type)
        ui.set_editor_property("original_import_type", mesh_type)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", fbx)
    task.set_editor_property("destination_path", folder)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", ui)
    if str(cfg.get("importer", "legacy")).lower() == "legacy" and hasattr(unreal, "FbxFactory"):
        task.set_editor_property("factory", unreal.FbxFactory())
    C.asset_tools().import_asset_tasks([task])
    mesh = None
    for obj in task.get_objects():
        if isinstance(obj, unreal.SkeletalMesh):
            mesh = obj
            break
    if mesh is None:
        C.error("No se pudo importar la malla fuente %s" % fbx)
    return mesh


def ensure_source_skeleton(cfg):
    """Esqueleto sobre el que se importan los FBX cuando el retarget esta habilitado."""
    C.require_unreal()
    skeleton = C.load_asset(cfg["retarget"].get("source_skeleton", ""))
    if skeleton is not None:
        return skeleton
    mesh = ensure_source_mesh(cfg)
    if mesh is None:
        return None
    return mesh.get_editor_property("skeleton")


# ---------------------------------------------------------------- IK Rigs y Retargeter

def ensure_ik_rig(package_path, mesh, force_setup=False):
    """IK Rig con cadenas de retarget y FBIK autogeneradas (plantilla de esqueleto conocida del motor)."""
    unreal = C.unreal
    rig = C.load_asset(package_path)
    created = False
    if rig is None:
        folder, name = C.split_package_path(package_path)
        C.ensure_directory(folder)
        rig = unreal.IKRigDefinitionFactory.create_new_ik_rig_asset(folder, name)
        created = True
        if rig is None:
            C.error("No se pudo crear el IK Rig %s" % package_path)
            return None
    if created or force_setup:
        ctrl = unreal.IKRigController.get_controller(rig)
        ctrl.set_skeletal_mesh(mesh)
        if not ctrl.apply_auto_generated_retarget_definition():
            C.warn("%s: el esqueleto no coincide con una plantilla conocida; definir cadenas a mano." % package_path)
        if not ctrl.apply_auto_fbik():
            C.warn("%s: no se pudo autogenerar FBIK (opcional)." % package_path)
        C.save_asset(rig)
        C.log("IK Rig listo: %s" % package_path)
    return rig


def ensure_retargeter(cfg, force_setup=False):
    C.require_unreal()
    unreal = C.unreal
    source_mesh = ensure_source_mesh(cfg)
    target_mesh = C.load_asset(cfg["target_mesh"])
    if source_mesh is None or target_mesh is None:
        C.error("Faltan mallas para el retarget (fuente %s / destino %s)." % (cfg["retarget"]["source_mesh"], cfg["target_mesh"]))
        return None, None, None
    source_rig = ensure_ik_rig(_retarget_path(cfg, "ik_rig_source"), source_mesh, force_setup)
    target_rig = ensure_ik_rig(_retarget_path(cfg, "ik_rig_target"), target_mesh, force_setup)
    if source_rig is None or target_rig is None:
        return None, None, None

    rtg_path = _retarget_path(cfg, "retargeter")
    rtg = C.load_asset(rtg_path)
    created = False
    if rtg is None:
        folder, name = C.split_package_path(rtg_path)
        C.ensure_directory(folder)
        rtg = C.asset_tools().create_asset(name, folder, unreal.IKRetargeter, unreal.IKRetargetFactory())
        created = True
        if rtg is None:
            C.error("No se pudo crear %s" % rtg_path)
            return None, None, None
    if created or force_setup:
        side = unreal.RetargetSourceOrTarget
        ctrl = unreal.IKRetargeterController.get_controller(rtg)
        ctrl.set_ik_rig(side.SOURCE, source_rig)
        ctrl.set_ik_rig(side.TARGET, target_rig)
        ctrl.set_preview_mesh(side.SOURCE, source_mesh)
        ctrl.set_preview_mesh(side.TARGET, target_mesh)
        ctrl.add_default_ops()
        for i in range(ctrl.get_num_retarget_ops()):
            try:
                ctrl.run_op_initial_setup(i)
            except Exception as exc:  # noqa: BLE001 - un op sin setup no invalida el resto
                C.warn("run_op_initial_setup(%d): %s" % (i, exc))
        fuzzy = C.enum_value("AutoMapChainType", "FUZZY")
        if fuzzy is not None:
            ctrl.auto_map_chains(fuzzy, True)
        else:
            C.warn("AutoMapChainType no expuesto a Python: revisar el mapeo de cadenas en el editor del retargeter.")
        C.save_asset(rtg)
        C.log("Retargeter listo: %s" % rtg_path)
    return rtg, source_mesh, target_mesh


# ---------------------------------------------------------------- batch retarget

def _run_batch(rtg, source_mesh, target_mesh, sequences, target_folder):
    unreal = C.unreal
    inputs = unreal.IKRetargetBatchOperationInputs()
    asset_datas = [unreal.EditorAssetLibrary.find_asset_data(unreal.EditorAssetLibrary.get_path_name_for_loaded_asset(s))
                   for s in sequences]
    inputs.set_editor_property("assets_to_retarget", asset_datas)
    inputs.set_editor_property("source_mesh", source_mesh)
    inputs.set_editor_property("target_mesh", target_mesh)
    inputs.set_editor_property("ik_retarget_asset", rtg)
    inputs.set_editor_property("target_path", target_folder)
    inputs.set_editor_property("use_source_path", False)
    inputs.set_editor_property("include_referenced_assets", False)
    inputs.set_editor_property("overwrite_existing_files", True)
    inputs.set_editor_property("retain_additive_flags", True)
    return unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)


def retarget_sequences(cfg, items):
    """items: [(AnimSequence fuente, Category)]. Devuelve {package_path_final: AnimSequence retargeteada}."""
    C.require_unreal()
    rtg, source_mesh, target_mesh = ensure_retargeter(cfg)
    out = {}
    if rtg is None:
        return out
    by_cat = {}
    for seq, cat in items:
        by_cat.setdefault(cat, []).append(seq)
    for cat, seqs in by_cat.items():
        target_folder = "%s/%s" % (cfg["animations_root"].rstrip("/"), cat)
        C.ensure_directory(target_folder)
        _run_batch(rtg, source_mesh, target_mesh, seqs, target_folder)
        for seq in seqs:
            name = C.package_from_object_path(C.unreal.EditorAssetLibrary.get_path_name_for_loaded_asset(seq)).rsplit("/", 1)[-1]
            final = "%s/%s" % (target_folder, name)
            asset = C.load_asset(final)
            if asset is not None:
                out[final] = asset
    C.log("Retarget: %d/%d animaciones." % (len(out), len(items)))
    return out


def retarget_folder(cfg, source_folder, target_folder):
    C.require_unreal()
    unreal = C.unreal
    seqs = []
    for path in unreal.EditorAssetLibrary.list_assets(source_folder, True, False):
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(asset, unreal.AnimSequence):
            seqs.append(asset)
    if not seqs:
        C.warn("No hay AnimSequence en %s" % source_folder)
        return []
    rtg, source_mesh, target_mesh = ensure_retargeter(cfg)
    if rtg is None:
        return []
    C.ensure_directory(target_folder)
    return _run_batch(rtg, source_mesh, target_mesh, seqs, target_folder)


def main(argv=None):
    opts = C.parse_cli(argv)
    cfg = C.load_config(opts.get("config") if isinstance(opts.get("config"), str) else None)
    if opts.get("setup"):
        ensure_retargeter(cfg, force_setup=True)
        return
    src = opts.get("source_folder")
    dst = opts.get("target_folder")
    if isinstance(src, str) and isinstance(dst, str):
        retarget_folder(cfg, src, dst)
        return
    root = cfg["retarget"]["source_animations_root"].rstrip("/")
    for cat in C.CATEGORIES:
        folder = "%s/%s" % (root, cat)
        if C.unreal.EditorAssetLibrary.does_directory_exist(folder):
            retarget_folder(cfg, folder, "%s/%s" % (cfg["animations_root"].rstrip("/"), cat))


if __name__ == "__main__":
    main()
