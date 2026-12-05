# American Vice - P15: sincroniza el catalogo de animaciones.
#   1) Lee Content/Data/AnimCatalog.csv (fuente de verdad, versionada).
#   2) Actualiza Status/SourceFile/Asset segun lo que hay en disco (FBX de P14) y en el proyecto (assets importados).
#   3) Reescribe el CSV (solo si cambio) y crea/actualiza el DataTable /Game/Data/DT_AnimCatalog (FAVAnimCatalogRow).
#
# Editor:      py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_catalog.py" [--no-csv-write] [--no-datatable] [--report]
# Sin editor:  py -3 Tools/Unreal/Import/av_catalog.py --validate      (solo valida el CSV)

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import av_ue_common as C  # noqa: E402


def _resolve_asset_for_row(cfg, row):
    """Ruta de objeto del asset a referenciar: Asset actual si existe > montaje AM_ > secuencia A_."""
    current = C.package_from_object_path(row.get("Asset", ""))
    if current and C.asset_exists(current):
        return C.object_path(current)
    montage = C.montage_package_path(cfg, row["Category"], row["Name"])
    if C.asset_exists(montage):
        return C.object_path(montage)
    sequence = C.anim_package_path(cfg, row["Category"], row["Name"])
    if C.asset_exists(sequence):
        return C.object_path(sequence)
    return ""


def update_rows_from_disk(cfg, rows, check_assets=True):
    """Ajusta Status/SourceFile/Asset. Devuelve cantidad de filas modificadas."""
    changed = 0
    for row in rows:
        before = dict(row)

        # FBX exportado por P14 -> Created.
        source = row.get("SourceFile") or C.default_source_file(cfg, row["Category"], row["Name"])
        if os.path.isfile(C.project_path(source)):
            row["SourceFile"] = C.to_project_relative(C.project_path(source))
            C.promote_status(row, "Created")
        elif not row.get("SourceFile"):
            row["SourceFile"] = C.default_source_file(cfg, row["Category"], row["Name"])

        # Asset en el proyecto -> Imported (Integrated lo pone una persona a mano).
        if check_assets and C.unreal is not None:
            asset = _resolve_asset_for_row(cfg, row)
            if asset:
                row["Asset"] = asset
                C.promote_status(row, "Imported")
            elif row.get("Asset"):
                C.warn("%s: el asset %s ya no existe; se limpia." % (row["Name"], row["Asset"]))
                row["Asset"] = ""
                if C.status_rank(row["Status"]) >= C.status_rank("Imported"):
                    row["Status"] = "Created" if os.path.isfile(C.project_path(row["SourceFile"])) else "Pending"

        if row != before:
            changed += 1
    return changed


def apply_import_results(cfg, rows, results):
    """results: [{id, category, file, asset_path}] de av_import_fbx. Agrega filas nuevas si el id no esta en el CSV."""
    by_name = {r["Name"]: r for r in rows}
    for res in results:
        row = by_name.get(res["id"])
        if row is None:
            C.warn("%s no esta en el catalogo: se agrega una fila (completar Scene/Description)." % res["id"])
            row = {k: "" for k in C.CSV_HEADER}
            row.update({"Name": res["id"], "Category": res["category"], "Status": "Pending", "Priority": "2",
                        "bLooping": C.bool_str(bool(res.get("loop"))),
                        "bRootMotion": C.bool_str(bool(res.get("root_motion"))),
                        "bMirrorable": "False", "Notes": "Agregada automaticamente por av_import_fbx"})
            rows.append(row)
            by_name[row["Name"]] = row
        if res.get("file"):
            row["SourceFile"] = C.to_project_relative(res["file"])
        if res.get("asset_path"):
            row["Asset"] = C.object_path(res["asset_path"])
            C.promote_status(row, "Imported")
    return rows


def ensure_datatable(cfg):
    """Crea /Game/Data/DT_AnimCatalog con RowStruct FAVAnimCatalogRow si no existe."""
    C.require_unreal()
    row_struct_cls = getattr(C.unreal, "AVAnimCatalogRow", None)
    if row_struct_cls is None:
        C.error("unreal.AVAnimCatalogRow no existe: compila AVAnimation antes de crear el DataTable.")
        return None, None
    row_struct = row_struct_cls.static_struct()
    path = cfg["catalog_datatable"]
    table = C.load_asset(path)
    if table is None:
        folder, name = C.split_package_path(path)
        C.ensure_directory(folder)
        factory = C.unreal.DataTableFactory()
        factory.set_editor_property("struct", row_struct)
        table = C.asset_tools().create_asset(name, folder, C.unreal.DataTable, factory)
        if table is None:
            C.error("No se pudo crear %s" % path)
            return None, None
        C.log("DataTable creado: %s" % path)
    return table, row_struct


def fill_datatable(cfg, rows):
    """Reemplaza el contenido del DataTable con el CSV (mismo formato que importar el CSV a mano)."""
    table, row_struct = ensure_datatable(cfg)
    if table is None:
        return False
    csv_text = C.catalog_to_csv_string(rows)
    ok = C.unreal.DataTableFunctionLibrary.fill_data_table_from_csv_string(table, csv_text, row_struct)
    if not ok:
        C.error("fill_data_table_from_csv_string fallo (ver Output Log: columnas/enums invalidos).")
        return False
    C.save_asset(table)
    C.log("DataTable %s actualizado con %d filas." % (cfg["catalog_datatable"], len(rows)))
    return True


def report(rows):
    by_status = {}
    by_cat = {}
    for row in rows:
        by_status[row["Status"]] = by_status.get(row["Status"], 0) + 1
        cat = by_cat.setdefault(row["Category"], {})
        cat[row["Status"]] = cat.get(row["Status"], 0) + 1
    C.log("Catalogo: %d animaciones | %s" % (len(rows), ", ".join("%s=%d" % (s, by_status.get(s, 0)) for s in C.STATUSES)))
    for cat in C.CATEGORIES:
        if cat in by_cat:
            C.log("  %-11s %s" % (cat, ", ".join("%s=%d" % (s, n) for s, n in sorted(by_cat[cat].items(), key=lambda kv: C.status_rank(kv[0])))))


def sync_catalog(cfg=None, import_results=None, write_csv=True, update_datatable=True, check_assets=True):
    cfg = cfg or C.load_config()
    csv_path = C.project_path(cfg["catalog_csv"])
    rows = C.read_catalog(csv_path)
    problems = C.validate_catalog(rows)
    for p in problems:
        C.warn(p)
    if import_results:
        apply_import_results(cfg, rows, import_results)
    changed = update_rows_from_disk(cfg, rows, check_assets=check_assets)
    if write_csv and C.write_catalog(csv_path, rows):
        C.log("CSV actualizado (%d filas modificadas): %s" % (changed, csv_path))
    if update_datatable and C.unreal is not None:
        fill_datatable(cfg, rows)
    return rows


def main(argv=None):
    opts = C.parse_cli(argv)
    cfg = C.load_config(opts.get("config") if isinstance(opts.get("config"), str) else None)
    if opts.get("validate") or C.unreal is None:
        rows = C.read_catalog(C.project_path(cfg["catalog_csv"]))
        problems = C.validate_catalog(rows)
        for p in problems:
            C.error(p)
        report(rows)
        C.log("Validacion: %s" % ("OK" if not problems else "%d problemas" % len(problems)))
        return 0 if not problems else 1
    rows = sync_catalog(cfg, write_csv=not opts.get("no_csv_write"), update_datatable=not opts.get("no_datatable"))
    if opts.get("report", True):
        report(rows)
    return 0


if __name__ == "__main__":
    _code = main()
    if C.unreal is None:
        sys.exit(_code)
