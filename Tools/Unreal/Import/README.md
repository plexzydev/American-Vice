# American Vice - Importacion de animaciones y catalogo (P15)

Scripts de Python para el editor de Unreal 5.8 que llevan la salida del pipeline de Blender (P14) al proyecto:
importan FBX por lote, retargetean al Mannequin si hace falta, arman las bases de Pose Search (Motion Matching)
y mantienen el catalogo `Content/Data/AnimCatalog.csv` y el DataTable `/Game/Data/DT_AnimCatalog`.

## Archivos

| Archivo | Que hace |
|---|---|
| `av_import_config.json` | Toda la configuracion (rutas, esqueleto destino, montajes, retarget, Pose Search, auto de prueba). |
| `av_ue_common.py` | Utilidades compartidas (CSV, manifest, rutas, helpers de editor). Funciona tambien fuera de Unreal. |
| `av_import_fbx.py` | Importa `Art/Export/manifest.json` a `/Game/AV/Animations/<Category>/<AnimId>` y crea montajes `AM_*`. Opcional: auto de prueba. |
| `av_retarget.py` | IK Rigs + IK Retargeter (`/Game/AV/Animations/Retarget/`) y retarget por lote al Mannequin. |
| `av_pose_search.py` | Schema `PSS_AV_Default` y bases `PSD_<Nombre>` en `/Game/AV/Animations/PoseSearch/` segun la columna `PoseSearchDatabase`. |
| `av_catalog.py` | Sincroniza Status/SourceFile/Asset del CSV con disco y proyecto, y regenera `DT_AnimCatalog`. |
| `av_run_pipeline.py` | Todo en orden: importar -> Pose Search -> catalogo. |
| `tests/test_catalog_csv.py` | Valida el CSV sin abrir Unreal (formato + cobertura que piden P06/P07/P10/P11/P12/P13 y el sandbox). |

C++ asociado (modulo `AVAnimation`, carpeta `Catalog/`):
- `FAVAnimCatalogRow` (fila del DataTable), `EAVAnimCategory`, `EAVAnimCatalogStatus` en `AVAnimCatalogRow.h`.
- `UAVAnimCatalogLibrary`: consultas de runtime (`GetCatalogRow`, `GetCatalogRowsByCategory`, ...) y ayudas de editor
  que Python no puede hacer solo (Pose Search no esta expuesto a Python; slot de montajes):
  `InitializePoseSearchSchema`, `SetPoseSearchDatabaseSchema`, `AddAnimationToPoseSearchDatabase`,
  `RemoveInvalidPoseSearchDatabaseEntries`, `SetMontageSlotName`.

## Requisitos

- Plugins habilitados: PythonScriptPlugin, EditorScriptingUtilities, IKRig, PoseSearch (ya estan en el `.uproject`).
- Modulo `AVAnimation` compilado (si no, `unreal.AVAnimCatalogRow` / `unreal.AVAnimCatalogLibrary` no existen y los scripts lo avisan).
- Salida de P14 en `Art/Export/`: `Animations/<Category>/<AnimId>.fbx` + `manifest.json`
  (`[{ "id", "category", "file", "frames", "fps", "loop", "root_motion" }]`). Sin manifest se escanea la carpeta.

## Convenciones

- **AnimId** = columna `Name` del CSV = nombre del FBX = nombre del asset. Prefijo `A_` (secuencia).
  Ejemplo: `A_Loco_Walk_Fwd` -> `Art/Export/Animations/Locomotion/A_Loco_Walk_Fwd.fbx` -> `/Game/AV/Animations/Locomotion/A_Loco_Walk_Fwd`.
- **Montajes**: para acciones no ciclicas ni aditivas se crea `AM_<AnimId sin A_>` en la misma carpeta (ej. `AM_React_GetUp_FaceUp`).
  Slot: si `Notes` contiene `Slot UpperBody` / `Slot Additive` se usa ese; si no, `montages.category_slots`; si no, `FullBody`
  (nombres de `FAVAnimNames`). La columna `Asset` apunta al montaje si existe; si no, a la secuencia.
  Estos montajes son los que se asignan en los DataAssets de P06 (Stumble*), P07 (GetUp*), P12 (traversal) y P13 (vehiculos).
- **Pose Search**: la columna `PoseSearchDatabase` lleva el nombre sin prefijo (`Standing`, `Crouching`, `Sprinting`, `Aiming`,
  `Wounded`, `InAir` = `EAVLocomotionDatabaseKey` de P10). La base es `PSD_<Nombre>`. Asignar a mano en
  `UAVLocomotionConfig::MotionMatchingDatabases` (el script imprime el mapa).
- **Estados**: `Pending` -> `InProgress` (a mano) -> `Created` (existe el FBX) -> `Imported` (existe el asset) -> `Integrated` (a mano,
  cuando ya lo usa un sistema). Los scripts solo avanzan estados; si un asset se borra, se limpia `Asset` y el estado vuelve a `Created`/`Pending`.
- Enums por nombre (`Locomotion`), bools `True/False`, `Priority` 1 (imprescindible) a 3 (deseable). Solo ASCII.
- Filas pareadas (esposar, saludos, escolta) se marcan en `Notes` con `Par con <AnimId>`.

## Uso en el editor

Output Log, modo `Cmd`:

```
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_run_pipeline.py"
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_import_fbx.py" --only A_Loco_Idle,A_Loco_Walk_Fwd --force
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_import_fbx.py" --category Arrest --dry-run
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_import_fbx.py" --test-car-only
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_retarget.py" --setup
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_pose_search.py" --only Standing,Sprinting
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_catalog.py"
```

Opciones de `av_import_fbx.py`: `--only a,b`, `--category X`, `--force` (reimporta aunque el FBX no cambio; se compara la fecha
guardada en el metadato `AV_SourceMTime`), `--dry-run`, `--no-montage`, `--no-catalog`, `--manifest ruta`, `--config ruta`, `--test-car` (tambien importa el auto), `--test-car-only`.

Sin abrir el editor (commandlet):

```
"D:\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\UnrealProjects\AmericanVice\AmericanVice.uproject" -run=pythonscript -script="D:/UnrealProjects/AmericanVice/Tools/Unreal/Import/av_run_pipeline.py --force" -unattended -nosplash
```

Validar el CSV con Python normal (antes de commitear cambios al catalogo):

```
py -3 Tools/Unreal/Import/av_catalog.py --validate
py -3 Tools/Unreal/Import/tests/test_catalog_csv.py
```

## Importador FBX

`importer: "legacy"` (default) pasa `FbxFactory` explicito a la tarea: AssetTools no usa Interchange, respeta `destination_name`
y reimporta en sitio (conserva referencias de montajes y bases). Con `"interchange"` el motor elige el nombre
(`<archivo><pista>`) y el script mueve el asset al path esperado; si el destino ya existe se conserva el existente (avisa).
En ambos casos las opciones salen de `UFbxImportUI` (Interchange las convierte).

## Retarget

Por defecto `retarget.enabled = false`: P14 ya exporta en un esqueleto con los nombres de huesos de `SK_Mannequin`, asi que
los FBX se importan directo sobre `/Game/Characters/Mannequins/Meshes/SK_Mannequin`.
Si las animaciones vienen de otro esqueleto/proporciones:
1. Exportar la malla base a `Art/Export/Characters/SK_AV_Base.fbx` (o ajustar `retarget.source_mesh_fbx`).
2. `retarget.enabled = true` y `py .../av_retarget.py --setup` (crea `IK_AV_Base`, `IK_AV_Mannequin`, `RTG_AV_BaseToMannequin`
   con cadenas/FBIK autogeneradas y ops por defecto). Revisar la pose de retarget en el editor la primera vez.
3. `av_import_fbx.py` importa a `/Game/AV/Animations/_Source/<Category>` y deja el resultado retargeteado en `/Game/AV/Animations/<Category>`.

## Pose Search

`av_pose_search.py` crea el schema (canales por defecto del motor: trayectoria + pose; no pisa canales editados a mano) y una base
por valor de `PoseSearchDatabase`. Agrega solo animaciones ya importadas; nunca borra entradas manuales, solo las de assets borrados.
Para indexar espejadas (`bMirrorable=True`) hay que crear un `MirrorDataTable` del Mannequin y ponerlo en `pose_search.mirror_data_table`.

## Notas

- Los modulos Python quedan cacheados en la sesion del editor: si se edita un `.py` importado, reiniciar el editor o
  `py import importlib, av_ue_common; importlib.reload(av_ue_common)`.
- Todo el contenido del catalogo es original (sin assets de terceros). Las animaciones del template (`/Game/Characters/Mannequins/Anims`)
  no se usan como fuente.
