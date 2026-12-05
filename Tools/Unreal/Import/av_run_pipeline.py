# American Vice - P15: pipeline completo en un paso (editor).
#   1) av_import_fbx   (FBX de P14 -> secuencias/montajes; retarget si esta habilitado)
#   2) av_pose_search  (schema + bases PSD_ segun el catalogo)
#   3) av_catalog      (CSV + DT_AnimCatalog)
#   [--test-car] importa tambien el auto de prueba. Acepta los filtros de av_import_fbx (--only, --category, --force).
#
# Uso: py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_run_pipeline.py" [--force] [--test-car]
# Linea de comandos:
#   UnrealEditor-Cmd.exe "D:/UnrealProjects/AmericanVice/AmericanVice.uproject" -run=pythonscript
#       -script="D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_run_pipeline.py --force"

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import av_ue_common as C  # noqa: E402
import av_import_fbx  # noqa: E402
import av_pose_search  # noqa: E402
import av_catalog  # noqa: E402


def run(argv=None):
    opts = C.parse_cli(argv)
    cfg = C.load_config(opts.get("config") if isinstance(opts.get("config"), str) else None)
    C.require_unreal()
    if opts.get("test_car"):
        av_import_fbx.import_test_car(cfg, force=bool(opts.get("force")))
    results = av_import_fbx.import_animations(
        cfg,
        only=set(C.csv_list(opts.get("only"))) or None,
        category=opts.get("category") if isinstance(opts.get("category"), str) else None,
        force=bool(opts.get("force")),
        create_montages=not opts.get("no_montage"),
        sync_catalog=False,
    )
    if not opts.get("no_pose_search"):
        av_pose_search.build_databases(cfg)
    rows = av_catalog.sync_catalog(cfg, import_results=results)
    av_catalog.report(rows)


if __name__ == "__main__":
    run()
