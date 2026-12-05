# American Vice - exportacion FBX por lote (P14).
#
# Exporta cada Action marcada (propiedades av_id/av_category, ver av_common.set_anim_metadata) a
#   Art/Export/Animations/<Category>/<AnimId>.fbx
# y actualiza Art/Export/manifest.json (contrato con P15).
#
# Uso (background):
#   D:\Blender\blender.exe --background --python-exit-code 1 --python Tools/Blender/batch_export_fbx.py -- \
#       --input Art/Source/Anims            (carpeta con .blend/.fbx/.bvh, o un archivo; repetible)
#       [--recursive] [--only Id1,Id2] [--category Locomotion] [--all-actions --default-category Social]
#       [--out Art/Export] [--skeleton] [--replace-manifest] [--dry-run]
# Sin --input usa el .blend abierto: blender.exe archivo.blend --background --python ... -- [opciones]

import os
import sys

sys.dont_write_bytecode = True  # sin __pycache__ en el repo
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402

import av_common as av  # noqa: E402

SUPPORTED_INPUTS = (".blend", ".fbx", ".bvh", ".glb", ".gltf")


def load_export_settings(path=None):
    cfg = av.load_config(path or "export_settings.json")
    return cfg


def fbx_options(settings, kind):
    opts = dict(settings.get("common", {}))
    opts.update(settings.get(kind, {}))
    opts = {k: v for k, v in opts.items() if not k.startswith("_")}
    if "object_types" in opts:
        opts["object_types"] = set(opts["object_types"])
    return opts


def _set_scene_range(scene, start, end, fps=None):
    if fps:
        av.set_fps(scene, fps)
    # frame_end debe ser >= frame_start; se setea en orden seguro.
    if start > scene.frame_end:
        scene.frame_end = end
        scene.frame_start = start
    else:
        scene.frame_start = start
        scene.frame_end = end


def export_action_fbx(arm, action, filepath, settings, fps=None):
    """Exporta solo 'arm' con 'action' activa como animacion de escena (1 AnimStack)."""
    scene = bpy.context.scene
    av.ensure_object_mode()
    ad = arm.animation_data_create()
    prev = (ad.action, getattr(ad, "action_slot", None), ad.use_nla, scene.frame_start, scene.frame_end,
            scene.render.fps, scene.render.fps_base)
    try:
        av.assign_action(arm, action)
        ad.use_nla = False  # que las pistas NLA no mezclen con el Action exportado
        start, end = av.action_frame_range(action)
        _set_scene_range(scene, start, end, fps)
        av.select_only([arm], active=arm)
        os.makedirs(os.path.dirname(filepath), exist_ok=True)
        opts = fbx_options(settings, "animation")
        res = bpy.ops.export_scene.fbx(filepath=filepath, use_selection=True, **opts)
        if 'FINISHED' not in res:
            raise RuntimeError("Fallo la exportacion FBX: %s" % filepath)
        return start, end
    finally:
        ad.use_nla = prev[2]
        ad.action = prev[0]
        if prev[1] is not None and hasattr(ad, "action_slot"):
            try:
                ad.action_slot = prev[1]
            except Exception:  # noqa
                pass
        _set_scene_range(scene, prev[3], prev[4])
        scene.render.fps = prev[5]
        scene.render.fps_base = prev[6]


def export_skeleton_fbx(arm, filepath, settings, meshes=None):
    """Exporta el esqueleto en pose de reposo + malla (para crear el SkeletalMesh/Skeleton en UE)."""
    av.ensure_object_mode()
    ad = arm.animation_data
    prev_action = ad.action if ad else None
    prev_pose_position = arm.data.pose_position
    try:
        if ad:
            ad.action = None
        for pb in arm.pose.bones:
            pb.matrix_basis.identity()
        arm.data.pose_position = 'REST'
        meshes = meshes if meshes is not None else [c for c in arm.children if c.type == 'MESH']
        av.select_only([arm] + list(meshes), active=arm)
        os.makedirs(os.path.dirname(filepath), exist_ok=True)
        opts = fbx_options(settings, "skeletal_mesh")
        res = bpy.ops.export_scene.fbx(filepath=filepath, use_selection=True, **opts)
        if 'FINISHED' not in res:
            raise RuntimeError("Fallo la exportacion FBX: %s" % filepath)
    finally:
        arm.data.pose_position = prev_pose_position
        if ad:
            ad.action = prev_action


def ensure_base_skeleton_fbx(export_root, settings, force=False):
    """Genera Art/Export/Characters/SK_AV_Base.fbx (esqueleto base + malla proxy) si no existe."""
    path = os.path.join(export_root, av.SKELETON_FBX_REL)
    if os.path.exists(path) and not force:
        return path
    # El objeto exportado debe llamarse "Armature": se renombra temporalmente el existente.
    existing = bpy.data.objects.get(av.ARMATURE_OBJECT_NAME)
    if existing is not None:
        existing.name = "AV_TmpRenamedArmature"
    av.ensure_object_mode()
    arm = mesh = None
    try:
        arm = av.build_base_armature(name=av.ARMATURE_OBJECT_NAME)
        mesh = av.build_proxy_mesh(arm)
        export_skeleton_fbx(arm, path, settings, meshes=[mesh])
        av.log("Esqueleto base exportado: %s" % path)
    finally:
        for o in (mesh, arm):
            if o is None:
                continue
            data = o.data
            bpy.data.objects.remove(o, do_unlink=True)
            if data is not None and data.users == 0:
                if isinstance(data, bpy.types.Mesh):
                    bpy.data.meshes.remove(data)
                elif isinstance(data, bpy.types.Armature):
                    bpy.data.armatures.remove(data)
        if existing is not None:
            existing.name = av.ARMATURE_OBJECT_NAME
    return path


def collect_actions(arm, only=None, category=None, all_actions=False, default_category=None):
    """Actions compatibles con 'arm' a exportar, con su metadata resuelta."""
    bone_names = set(b.name for b in arm.data.bones)
    result = []
    for action in bpy.data.actions:
        has_meta = "av_id" in action.keys()
        if not has_meta and not all_actions:
            continue
        meta = av.get_anim_metadata(action, {"id": action.name, "category": default_category})
        if only and meta["id"] not in only:
            continue
        if category and meta["category"] != category:
            continue
        if not meta["category"]:
            av.warn("Action '%s' sin categoria (usar --default-category); se omite" % action.name)
            continue
        try:
            av.validate_category(meta["category"])
        except ValueError as exc:
            av.warn(str(exc))
            continue
        # Compatibilidad: al menos una curva apunta a huesos de esta armature.
        av.assign_action(arm, action)
        paths = [fc.data_path for fc in av.action_fcurves(arm, action)]
        bones_used = set()
        for p in paths:
            if p.startswith('pose.bones["'):
                bones_used.add(p[len('pose.bones["'):].split('"]', 1)[0])
        if paths and not (bones_used & bone_names):
            continue
        result.append((action, meta))
    return result


def export_scene_actions(export_root, settings, only=None, category=None, all_actions=False,
                         default_category=None, armature_name=None, dry_run=False, source_label=""):
    entries = []
    arm = av.find_armature(armature_name)
    for action, meta in collect_actions(arm, only, category, all_actions, default_category):
        fps = meta["fps"] or av.scene_fps()
        rel = av.anim_rel_path(meta["category"], meta["id"])
        path = os.path.join(export_root, rel)
        start, end = av.action_frame_range(action)
        if dry_run:
            av.log("[dry-run] %s -> %s (%d-%d @ %s fps)" % (action.name, rel, start, end, fps))
            continue
        start, end = export_action_fbx(arm, action, path, settings, fps=fps)
        av.log("Exportado %s -> %s" % (meta["id"], path))
        entries.append(av.make_manifest_entry(meta["id"], meta["category"], rel, end - start + 1, fps,
                                              meta["loop"], meta["root_motion"], export_root,
                                              meta["source"] or source_label))
    return entries


def gather_inputs(inputs, recursive):
    files = []
    for item in inputs:
        path = av.resolve_path(item)
        if os.path.isdir(path):
            if recursive:
                for root, _dirs, names in os.walk(path):
                    files += [os.path.join(root, n) for n in sorted(names) if n.lower().endswith(SUPPORTED_INPUTS)]
            else:
                files += [os.path.join(path, n) for n in sorted(os.listdir(path)) if n.lower().endswith(SUPPORTED_INPUTS)]
        elif os.path.isfile(path):
            files.append(path)
        else:
            av.warn("Entrada no encontrada: %s" % path)
    return files


def main():
    parser = av.new_arg_parser("Exporta Actions marcadas a FBX y actualiza el manifest de P15.")
    parser.add_argument("--input", action="append", default=[], help="Archivo o carpeta (.blend/.fbx/.bvh/.glb). Repetible.")
    parser.add_argument("--recursive", action="store_true")
    parser.add_argument("--fps", type=float, default=None, help="fps al importar .fbx/.bvh (default: el del archivo)")
    parser.add_argument("--only", default="", help="Ids separados por coma")
    parser.add_argument("--category", default=None, help="Filtrar por categoria")
    parser.add_argument("--all-actions", action="store_true", help="Exportar tambien Actions sin metadata (id = nombre)")
    parser.add_argument("--default-category", default=None, help="Categoria para Actions sin metadata")
    parser.add_argument("--default-loop", default="false")
    parser.add_argument("--default-root-motion", default="false")
    parser.add_argument("--armature", default=None, help="Nombre del objeto armature (por defecto el de mas huesos)")
    parser.add_argument("--out", default=None, help="Raiz de exportacion (default Art/Export)")
    parser.add_argument("--settings", default=None, help="JSON de opciones FBX (default config/export_settings.json)")
    parser.add_argument("--skeleton", action="store_true", help="Regenerar tambien Characters/SK_AV_Base.fbx")
    parser.add_argument("--replace-manifest", action="store_true", help="Reescribir el manifest solo con este lote")
    parser.add_argument("--dry-run", action="store_true")
    args = av.parse_args(parser)

    export_root = av.resolve_path(args.out) if args.out else av.EXPORT_ROOT
    settings = load_export_settings(args.settings)
    only = set(x.strip() for x in args.only.split(",") if x.strip()) or None
    if args.default_category:
        av.validate_category(args.default_category)
    av.ensure_fbx_addon()

    entries = []
    files = gather_inputs(args.input, args.recursive)
    if args.input and not files:
        av.fail("No se encontraron entradas validas")
    if not files:
        # Archivo .blend ya abierto.
        entries += export_scene_actions(export_root, settings, only, args.category, args.all_actions,
                                        args.default_category, args.armature, args.dry_run,
                                        os.path.basename(bpy.data.filepath))
    for f in files:
        av.log("Procesando %s" % f)
        if not f.lower().endswith(".blend"):
            av.reset_scene()
        arms = av.import_file(f, fps=args.fps)
        if not arms:
            av.warn("Sin armature en %s" % f)
            continue
        if not f.lower().endswith(".blend"):
            # Archivos importados no traen metadata: se marca la action con el nombre del archivo.
            arm = max(arms, key=lambda o: len(o.data.bones))
            ad = arm.animation_data
            if ad and ad.action and "av_id" not in ad.action.keys() and args.default_category:
                anim_id = os.path.splitext(os.path.basename(f))[0]
                av.set_anim_metadata(ad.action, anim_id, args.default_category, av.str2bool(args.default_loop),
                                     av.str2bool(args.default_root_motion), av.scene_fps(), os.path.basename(f))
        entries += export_scene_actions(export_root, settings, only, args.category, args.all_actions,
                                        args.default_category, args.armature, args.dry_run, os.path.basename(f))

    if args.dry_run:
        return
    if args.skeleton:
        ensure_base_skeleton_fbx(export_root, settings, force=True)
    if entries or args.replace_manifest:
        av.update_manifest(entries, av.manifest_path(export_root), replace=args.replace_manifest)
    av.log("Listo: %d animaciones exportadas" % len(entries))


if __name__ == "__main__":
    main()
