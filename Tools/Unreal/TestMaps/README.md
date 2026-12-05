# Mapas y pruebas automaticas (P19)

Scripts de editor para crear los mapas de prueba y el contenido minimo que usan las pruebas de `AVTesting`.

## Scripts

| Script | Que hace |
|---|---|
| `create_test_content.py` | Opcional. Si existe `/Game/AV/Vehicles/TestCar/SK_AV_TestCar`, crea `DA_AV_TestCar` (UAVVehicleDefinition con ruedas `wheel_fl/fr/rl/rr`, puertas `door_fl/fr`, asientos `seat_fl/fr`) y `BP_AV_TestCar` (hijo de `AAVVehicleBase`). `--reset` reescribe la definicion. |
| `create_test_maps.py` | Crea o regenera los 4 mapas en `/Game/AV/TestMaps`, los PhysicalMaterials `PM_AV_Asphalt/Dirt/Grass/Wet` y materiales de color en `/Game/AV/TestMaps/Materials`. `--maps DriveTrack AnimRoom` limita los mapas; `--reset-materials` reaplica friccion y colores. |

Correr en el editor (Output Log en modo Python, o `-ExecutePythonScript=` en linea de comandos):

```
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/TestMaps/create_test_content.py"
py "D:/UnrealProjects/AmericanVice/Tools/Unreal/TestMaps/create_test_maps.py"
```

Orden recomendado: primero importar el auto (`Tools/Blender/generate_test_vehicle.py` + `Tools/Unreal/Import`), luego `create_test_content.py`, luego `create_test_maps.py`. Volver a correr es seguro: solo se borran los actores con tag `AVTestGenerated`.

## Mapas

| Mapa | Contenido | Pruebas colocadas |
|---|---|---|
| `L_AV_DriveTrack` | 4 rectas de 1.2 km (asfalto, mojado, tierra, pasto) con marcas cada 25 m, pad de 130 m con anillo de radio 40 m, pad para subir/bajar, zona de rampas (5/10/15 grados) y lomas | `FT_Braking_<Superficie>`, `FT_Cornering_Right/Left`, `FT_EnterExit_Driver` |
| `L_AV_FallField` | Plataformas de 2/5/10 m con escalera, escalera larga con descanso, carril con rampa de atropello | `FT_Ragdoll_Ground`, `FT_Ragdoll_Fall_2m/5m/10m`, `FT_Ragdoll_Stairs` |
| `L_AV_DestructionZone` | Carril de 420 m, filas de postes, cajas, faroles y vallas (`AAVBreakableSimpleActor`), muro final y muros a 0/30/60 grados | (para pruebas manuales y bots) |
| `L_AV_AnimRoom` | Sala 80 x 80 m: carril de locomocion, vault 60/90/120 cm, mantle 70/110 y 150/190/225 cm, caidas 150/300 cm, pendientes 10-40 grados, escalones de 10/20/30 cm y bloques irregulares para IK | `FT_Locomotion_Gaits` |

Todos usan `AAVTestGameMode` como GameMode override (pawn = `UAVTestSettings::TestCharacterClass` o `AAVCharacter`).

Los limites de cada prueba se editan en el actor (Details > AV|Test) o en las constantes al principio de `create_test_maps.py` (`BRAKING_TESTS`, `CORNERING_*`, alturas de traversal, etc.).

## Correr las pruebas

- Editor: `Tools > Session Frontend > Automation`, filtrar `AmericanVice` (specs) y `Project.Functional Tests` (mapas).
- Linea de comandos:

```
UnrealEditor-Cmd.exe AmericanVice.uproject -ExecCmds="Automation RunTests AmericanVice;Quit" -unattended -nullrhi -log
UnrealEditor-Cmd.exe AmericanVice.uproject -ExecCmds="Automation RunTests Project.Functional Tests;Quit" -unattended -log
```

Specs (`Source/AVTesting/Private/Tests/Specs`):

| Nombre | Que valida |
|---|---|
| `AmericanVice.Core.*` | Zonas del cuerpo/vehiculo, tipos de impacto e input por defecto (AVCore) |
| `AmericanVice.Tests.PerfRecorder` / `.Settings` | Recolector de rendimiento (estadisticas, JSON, archivo) y ajustes de pruebas |
| `AmericanVice.Animation.GaitClassification` | Clasificacion de paso por velocidad (UAVLocomotionConfig) |
| `AmericanVice.World.*` | Mundo de juego temporal: locomocion del personaje, ragdoll activa y se levanta, auto acelera y frena |

## Contenido faltante

Si falta contenido (auto de prueba sin malla/PhysicsAsset/ruedas, personaje sin malla), la prueba se marca como **omitida** con un aviso `OMITIDA: ...` y resultado exitoso, no como fallo. Para que falle, desactivar `Skip When Content Missing` en `Project Settings > Game > American Vice Tests`.

Ajustes en `Project Settings > Game > American Vice Tests` (`UAVTestSettings`): clase de personaje y vehiculo de prueba, malla y AnimInstance de respaldo, directorio de reportes, umbral de hitch, frames de calentamiento, FPS minimo para aviso.

## Reportes de rendimiento

Cada prueba (functional test y casos de `AmericanVice.World`) graba FPS promedio/minimo, frame time promedio/maximo, game thread, render thread, memoria, hitches y metricas propias (distancia de frenado, roll maximo, tiempo de recuperacion...):

- `Saved/AVTests/Perf/<Prueba>_<fecha>.json` - una muestra completa por corrida.
- `Saved/AVTests/Perf/history.csv` - una linea por corrida, para comparar entre builds.

Con `-nullrhi` el render thread y el FPS no son representativos: usar la corrida con RHI para comparar rendimiento.
