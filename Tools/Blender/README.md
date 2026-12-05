# Pipeline de Blender (P14) - American Vice

Scripts de Python para Blender en modo background: limpieza de animaciones, retarget al esqueleto base
(compatible en nombres/jerarquia con SK_Mannequin de UE5), animaciones procedurales (ciclos de caminar/trotar/correr
y gestos) y exportacion FBX por lote con `manifest.json` para la importacion a Unreal (P15, `Tools/Unreal/Import`).

Probado con **Blender 5.2 LTS** (`D:\Blender\blender.exe`). Usa la API de Actions con slots/capas (4.4+/5.x),
con fallback a la API vieja donde es trivial. Sin dependencias externas (solo `bpy`/`mathutils` y los add-ons
incluidos `io_scene_fbx` e `io_anim_bvh`). Sin contenido de terceros: todo se genera desde codigo y JSON.

## Archivos

| Archivo | Que hace |
|---|---|
| `av_common.py` | Utilidades: rutas, nombres de huesos, construccion del esqueleto base, FK propia (`Rig`), IK de 2 huesos, escritura rapida de Actions horneadas (`ActionRecorder`), manifest. |
| `generate_procedural.py` | Genera el esqueleto base y las animaciones de `config/procedural_anims.json`; exporta FBX + manifest + `Characters/SK_AV_Base.fbx`. |
| `clean_animation.py` | Picos, ruido (gaussiano), cierre de loop y **pies deslizando** (deteccion de contacto + IK). |
| `retarget_to_base.py` | Retarget de cualquier rig humanoide (.fbx/.bvh/.glb/.blend) al esqueleto base. |
| `batch_export_fbx.py` | Exportacion FBX por lote de Actions marcadas (de .blend abiertos o de una carpeta de archivos). |
| `generate_test_vehicle.py` | (Opcional) auto de prueba original `SK_AV_TestCar` con huesos y shape keys de dano. |
| `tests/run_background_tests.py` | Pruebas automaticas en background (no tocan `Art/Export`). |
| `config/*.json` | Todo el tuning por datos (ver abajo). |

## Convenciones

- **Unidades**: metros en Blender; FBX con escala 1.0 (`apply_unit_scale`), ejes `axis_up=Z`, `axis_forward=-Y`,
  sin "Add Leaf Bones", animacion horneada 1 clave por frame (`config/export_settings.json`).
- **Personaje**: mira a **-Y**, izquierda (`_l`) en **+X**, Z arriba. Objeto armature llamado `Armature`
  (UE no crea un hueso extra para ese nodo). Pose de reposo en "A" (brazos a 45 grados).
- **Esqueleto base** (63 huesos): `root, pelvis, spine_01..05, neck_01, neck_02, head, clavicle/upperarm/lowerarm/hand _l/_r`,
  dedos `thumb/index/middle/ring/pinky_01..03_l/_r`, `thigh/calf/foot/ball _l/_r`,
  `ik_foot_root, ik_foot_l/r, ik_hand_root, ik_hand_gun, ik_hand_l/r` (los `ik_*` copian pies/manos en cada frame, como el Mannequin).
  Proporciones en `config/base_skeleton.json`.
- **Ejes locales de hueso**: Y a lo largo del hueso; Z = frente del hueso (adelante; arriba en pie/punta; palma en dedos).
  Rotacion local X+ = flexion (columna hacia adelante, dedos cierran). Espejo izquierda/derecha de Euler XYZ: `(x, -y, -z)`.
- **AnimId = columna `Name` del catalogo de P15** (`Content/Data/AnimCatalog.csv`, ej. `A_Loco_Walk_Fwd`);
  **Category = valor de `EAVAnimCategory`** (`Locomotion, Parkour, Vehicle, Melee, Weapons, Reactions, Police, Robbery,
  Pedestrian, Social, Phone, Arrest, Loot, Hideout, Gang`). Se valida al generar/exportar.
- Metadata en cada Action (propiedades custom): `av_id, av_category, av_loop, av_root_motion, av_fps, av_source`.
  `batch_export_fbx.py` exporta solo Actions con `av_id` (o todas con `--all-actions`).

## Salida (contrato con P15)

```
Art/Export/
  manifest.json
  Animations/<Category>/<AnimId>.fbx
  Characters/SK_AV_Base.fbx        esqueleto base + malla proxy (para crear el Skeleton fuente en UE)
  Vehicles/SK_AV_TestCar.fbx       auto de prueba (opcional)
```

`manifest.json` es una lista; `file` es **relativo a la carpeta del manifest** (P15 tambien prueba raiz del proyecto):

```json
[{ "id": "A_Loco_Walk_Fwd", "category": "Locomotion", "file": "Animations/Locomotion/A_Loco_Walk_Fwd.fbx",
   "frames": 34, "fps": 30, "loop": true, "root_motion": true,
   "project_path": "Art/Export/Animations/Locomotion/A_Loco_Walk_Fwd.fbx", "duration": 1.1,
   "skeleton": "Characters/SK_AV_Base.fbx", "source": "generate_procedural:locomotion", "generated_utc": "..." }]
```

`frames` = cantidad de frames exportados (inicio y fin inclusive). En los loops el ultimo frame repite al primero.
Cada exportacion **mezcla por `id`** con el manifest existente (`--replace-manifest` lo reescribe) y quita entradas cuyo FBX no existe.

## Uso

Todos se corren desde la raiz del proyecto (`D:\UnrealProjects\AmericanVice`); las rutas relativas se resuelven contra ella.
`--python-exit-code 1` hace que Blender devuelva error si el script falla.

```powershell
$B = "D:\Blender\blender.exe"

# 1) Animaciones procedurales -> Art/Export (FBX + manifest + Characters/SK_AV_Base.fbx)
& $B --background --factory-startup --python-exit-code 1 --python Tools/Blender/generate_procedural.py -- --skeleton
#    --list (ver definiciones)  --only A_Loco_Walk_Fwd,A_Social_Wave  --no-export  --save-blend C:/tmp/proc.blend
#    --out <carpeta>  --replace-manifest
#    Variantes in-place (deshabilitadas por defecto): --only A_Loco_Walk_Fwd_InPlace

# 2) Retarget de una captura al esqueleto base (+ limpieza de pies + exportar)
& $B --background --factory-startup --python-exit-code 1 --python Tools/Blender/retarget_to_base.py -- `
   --input C:/capturas/caminar.bvh --id A_Loco_Walk_Fwd --category Locomotion --loop true `
   --root-motion extract --fps 30 --clean default --relax-fingers --export
#    --map auto|mixamo_style|bvh_cmu_style|rigify_deform|ue_names|ruta.json   --in-place
#    --scale auto|<factor>  --source-ground auto|<m>  --source-facing auto|none|<grados>
#    --action <take> | --all-actions --id-prefix A_Mocap_   --save-blend C:/tmp/rt.blend

# 3) Limpieza de una animacion existente
& $B --background --factory-startup --python-exit-code 1 --python Tools/Blender/clean_animation.py -- `
   --input C:/anims/correr.fbx --preset mocap_noisy --loop true --id A_Loco_Jog_Fwd --category Locomotion --export
#    --ground-speed auto|<m/s>  --speed-threshold 0.6  --height-threshold 0.045  --sigma 1.5
#    --legs piernas.json (rigs con otros nombres)  --report C:/tmp/clean.json
#    Sobre un .blend abierto: & $B escena.blend --background --python Tools/Blender/clean_animation.py -- --action Walk

# 4) Exportacion por lote
& $B --background --factory-startup --python-exit-code 1 --python Tools/Blender/batch_export_fbx.py -- `
   --input Art/Source/Anims --recursive
#    --only Id1,Id2  --category Social  --dry-run  --skeleton  --replace-manifest
#    FBX/BVH sin metadata: --all-actions --default-category Pedestrian --default-loop true (id = nombre de archivo)
#    Sobre el .blend abierto: & $B escena.blend --background --python Tools/Blender/batch_export_fbx.py --

# 5) Auto de prueba (opcional)
& $B --background --factory-startup --python-exit-code 1 --python Tools/Blender/generate_test_vehicle.py --
```

### Flujo tipico para mocap / animaciones externas

1. `retarget_to_base.py --input <archivo> --id <Name del catalogo> --category <cat> --clean default --export`.
2. Revisar en Blender si hace falta (`--save-blend`), ajustar y re-exportar con `batch_export_fbx.py`.
3. En Unreal (P15): `Tools/Unreal/Import` importa todo lo del manifest.

## Configuracion (por datos)

- `config/procedural_anims.json`
  - `poses`: biblioteca de poses. `rot` = Euler XYZ local (grados); `aim` = direccion del hueso en espacio del personaje
    `[afuera, adelante, arriba]` relativo al lado (`z` = hacia donde mira el frente del hueso); `mirror` copia `_l` a `_r`;
    `include` compone poses; `pelvis_offset` `[izquierda, adelante, arriba]`.
  - `animations`: `type: locomotion` (parametros: `speed` m/s, `cadence` pasos/min o `stride_length` m por ciclo,
    `duty_factor`, `foot_lift`, `heel_strike_deg`, `toe_off_deg`, `toe_out_deg`, `step_width`, `crouch`, `pelvis_bob`,
    `bob_offset`, `pelvis_sway`, `pelvis_yaw_deg`, `pelvis_roll_deg`, `lean_forward_deg`, `spine_counter_ratio`,
    `head_stabilize`, `arm_swing_deg`, `arm_out_deg`, `elbow_base_deg`, `elbow_swing_deg`, `hand_pose`, `max_leg_extension`,
    `root_motion`) o `type: gesture` (`duration_frames`, `base_pose`, `keys[{frame, pose[]}]` con interpolacion suave,
    `oscillations[{bone, axis, amplitude_deg, frequency_hz|period_frames, start, end, fade_frames, phase}]`).
    `extends` hereda otra definicion; `enabled: false` solo se genera con `--only`.
  - Las piernas usan IK analitico: los pies apoyados quedan fijos en el mundo (root motion) o se mueven exactamente a la
    velocidad del suelo (in-place). Si un pie no se alcanza, la pelvis baja sola (`max_leg_extension`).
- `config/clean_presets.json`: `default`, `light`, `mocap_noisy`, `foot_lock_only`, `smooth_only` (umbrales de picos,
  sigma del suavizado, cierre de loop, deteccion de contacto, mezcla, cadenas de pierna).
- `config/export_settings.json`: opciones de `bpy.ops.export_scene.fbx` por tipo (`animation`, `skeletal_mesh`, `vehicle`).
- `config/bone_maps/*.json`: mapas `target <- source` (`mixamo_style`, `bvh_cmu_style`, `rigify_deform`, `ue_names`).
  `mirror_replace` completa el lado derecho; `strip_namespace` ignora `prefijo:`; `--map auto` elige el que mas huesos resuelve.
- `config/base_skeleton.json`: proporciones del esqueleto base. `config/test_vehicle.json`: medidas y dano del auto.

## Algoritmos (resumen)

- **Retarget**: rotaciones en espacio mundo como delta desde el reposo del rig fuente, con alineacion previa de la
  direccion de cada hueso (corrige T-pose vs A-pose y FBX cuyo "reposo" es el primer frame). Corrige automaticamente
  el eje arriba (archivos Y-up mal convertidos) y el frente (yaw) usando promedios del clip. Traslacion de pelvis escalada
  por la relacion de largo de piernas; altura relativa al piso del rig fuente (tobillo minimo). Root motion: `none`,
  `extract` (XY de la pelvis al `root`) o `source` (hueso root del rig fuente). Remuestreo a `--fps` con subframes.
- **Pies**: contacto = altura bajo umbral **y** velocidad bajo umbral en un marco que se mueve con el suelo
  (`ground_speed: auto` la estima en ciclos in-place). Por tramo de contacto se bloquea tobillo o punta, el offset se
  suaviza y se mezcla en los bordes; luego IK de 2 huesos conserva el plano de la rodilla y la orientacion del pie.
  Los tramos que cruzan el borde de un loop se tratan como continuos.
- **Ruido**: filtro gaussiano por canal (cuaterniones con continuidad de signo), quitado de picos aislados, cierre de loop.

## Notas para Unreal (P15)

- Los ejes locales de hueso del esqueleto base **no** son los del Mannequin: las animaciones deben importarse sobre
  el Skeleton creado desde `Art/Export/Characters/SK_AV_Base.fbx` y retargetearse al Mannequin con IK Retargeter
  (config de P15: `retarget.enabled = true`). Importarlas directo sobre `SK_Mannequin` da rotaciones incorrectas.
- El auto de prueba mira a **+X** en Blender (convencion de vehiculos de UE); ruedas `wheel_fl/fr/rl/rr` en el centro
  de cada rueda; shape keys `dmg_front, dmg_rear, dmg_left, dmg_right, dmg_roof` -> morph targets.
- Si la orientacion importada no es la esperada, se cambia `axis_forward`/`axis_up` en `config/export_settings.json`
  (o la rotacion de importacion en UE) sin tocar codigo.

## Pruebas

```powershell
& "D:\Blender\blender.exe" --background --factory-startup --python-exit-code 1 `
   --python Tools/Blender/tests/run_background_tests.py -- [--out C:/tmp/av_tests] [--only skeleton,clean] [--report r.json]
```

Cubre: jerarquia/nombres del esqueleto vs contrato y FK propia vs Blender; generacion de todas las animaciones
(loops cerrados, pies sin deslizar, root motion = velocidad x duracion, huesos ik_* siguiendo pies/manos, poses de
gestos); limpieza (pico eliminado, deslizamiento reducido, estimacion de velocidad de suelo); retarget desde un rig
estilo Mixamo en T-pose, girado y escalado (direccion de huesos < 2 grados, pies en el piso); exportacion FBX +
reimportacion (63 huesos, sin leaf bones, frames) + esquema del manifest; lote desde .blend; auto de prueba (huesos,
pesos rigidos, shape keys que sobreviven al FBX). Resultado actual: 7/7 OK en Blender 5.2 (~3 s).

## Limitaciones conocidas

- Las animaciones procedurales son placeholders funcionales (blockout), no reemplazan captura/animacion a mano.
- El retarget conserva direcciones de hueso; el giro (twist) del antebrazo depende de la pose de reposo del rig fuente.
- La limpieza de pies asume piso plano (altura `auto` = minimo del clip, o `ground_height` fijo).
