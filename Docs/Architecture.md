# American Vice - Arquitectura (v1.1)

Cambios v1.1: seccion 0 (direccion del juego y estilo visual); camara en tercera persona en P11 (`Camera/`) con integracion en P10 y P03;
AVCore: `EAVInputAction::CameraSwitchShoulder` y `FAVAnimNames::CameraComponentTag`; categorias sandbox en el catalogo de P15.

Documento autosuficiente para los 18 implementadores que trabajan EN PARALELO y SIN COMPILAR.
Leelo completo antes de escribir codigo. Si algo de este documento contradice una API real del motor,
manda el header del motor: adapta la implementacion, pero NO cambies las firmas publicas de este contrato
(nombres de clases, funciones publicas y tipos que otros paquetes usan). Si es imposible cumplir una firma,
dejala declarada con una implementacion minima y explica el problema en tu reporte.

- Motor: UE 5.8 binario en `C:\Users\FedePC\Epic Games\UE_5.8` (PC original: `D:\Epic Games\UE_5.8`). Headers: `Engine\Source\**` y `Engine\Plugins\**\Source`.
- Proyecto: `E:\programacion\American-Vice-main\American-Vice-main` (PC original: `D:\UnrealProjects\AmericanVice`) (modulo de juego original `AmericanVice`, plantilla Third Person; NO se toca).
- Compilador: Visual Studio Build Tools 2022 en `E:\VisualStudio\BuildTools2022` (MSVC 14.44, Windows SDK 10.0.22621).
- Compilar (solo el arquitecto/integrador): `& "C:\Users\FedePC\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" AmericanViceEditor Win64 Development "-Project=E:\programacion\American-Vice-main\American-Vice-main\AmericanVice.uproject" -WaitMutex -NoHotReloadFromIDE`
- PC objetivo modesta (Ryzen 5 5600G, GPU integrada, 16 GB): todo sistema con limites configurables y ticks baratos.

---------------------------------------------------------------------------------------------------

## 0. Direccion del juego y estilo visual (contexto para TODAS las decisiones)

**Direccion**: sandbox criminal multijugador persistente (genero de referencia tipo "Rob Run"; todo original: nombres,
ciudad, personajes). Policias y criminales son jugadores reales; **cientos de jugadores por servidor (objetivo inicial 100+)**;
robos con botin fisico (bolsos que se cargan, sueltan y roban), nivel de busqueda, escondites construibles, bandas y
reinicios por temporada. Modo Historia ademas del multijugador.
Consecuencias tecnicas obligatorias:
- La red es sistema base, no un agregado: servidor con autoridad siempre; nada de RPCs por tick innecesarios (entrada
  continua -> la que ya replica el motor/Chaos o RPC unreliable con tasa limitada); estado persistente por propiedades replicadas.
- Replicacion eficiente: `NetDormancy` en actores que casi no cambian (rompibles, partes sueltas, objetos de escondite),
  `NetCullDistanceSquared`/relevancia por distancia, `NetUpdateFrequency`/`MinNetUpdateFrequency` adaptativos (P04),
  `FVector_NetQuantize*` y enums uint8 en structs replicados, `COND_*` (`COND_SkipOwner`, `COND_OwnerOnly`, `COND_InitialOnly`) donde aplique.
- Preparado para Iris / Replication Graph: nada de logica de relevancia que dependa de iterar todos los actores; la relevancia
  se expresa con las propiedades estandar del actor (cull distance, dormancy, owner) para que un graph/Iris la reemplace sin tocar gameplay.
- Lo cosmetico (particulas, ragdoll de proxies, deformacion visual, IK, camara) se simula local a partir de estado/eventos replicados
  y se apaga o degrada por distancia; todo con limites configurables.

**Estilo visual**: realista estilizado; tercera persona **por encima del hombro** (camara de P11); luz de dia clara;
**sin Lumen** (GI estatica/baked o sin GI dinamica, sombras baratas) para la PC objetivo con GPU integrada. Nada de efectos que
asuman hardware alto; todo efecto con escalabilidad (distancia/cantidad).

---------------------------------------------------------------------------------------------------

## 1. Reglas generales (obligatorias para todos)

1. **Solo escribis en tus rutas** (tabla de la seccion 5). No toques `*.Build.cs`, `*.Target.cs`, `AmericanVice.uproject`,
   `Config/*.ini`, nada de `Source/AVCore/**`, ni `<Mod>Module.h/.cpp`. Si necesitas una dependencia o un valor de ini
   que no esta, ponelo en tu reporte final ("Pedidos al arquitecto") y usa un default en el constructor de C++.
2. **Verifica cada API del motor leyendo su header** antes de usarla (nombre, firma, include, si esta exportada con
   `*_API`). No inventes APIs. Las firmas del motor citadas aca fueron verificadas en 5.8, salvo que diga "verificar".
3. **Prefijo AV** en todo tipo (`UAV`, `AAV`, `FAV`, `EAV`, `IAV`). Identificadores en ingles, comentarios en espanol, breves.
4. **Export**: toda clase/struct publica lleva la macro del modulo: `AVCORE_API`, `AVDAMAGE_API`, `AVRAGDOLL_API`,
   `AVVEHICLES_API`, `AVANIMATION_API`, `AVTESTING_API`. Enums `UENUM` no llevan macro.
5. **Includes**: relativos a la carpeta `Public/` del modulo, con subcarpeta: `#include "Tires/AVTireModelComponent.h"`,
   `#include "Interfaces/AVVehicleInterface.h"`, `#include "AVCoreTypes.h"`. El `.generated.h` siempre ultimo.
   En headers usa forward declarations; incluye lo pesado en el .cpp.
6. **Multijugador desde el dia 1**: servidor con autoridad. Estado persistente -> `UPROPERTY(Replicated / ReplicatedUsing=OnRep_X)`
   + `GetLifetimeReplicatedProps` (`#include "Net/UnrealNetwork.h"`). Pedidos del cliente -> `UFUNCTION(Server, Reliable, WithValidation)`
   con `_Validate` que rechace valores absurdos. Cosmetico -> `NetMulticast, Unreliable`. Componentes replicados:
   `SetIsReplicatedByDefault(true)` en el constructor. Un RPC Server solo funciona si el actor tiene owning connection
   (pawn poseido por un PlayerController): ver flujo de vehiculos en P03/P13.
7. **Datos, no constantes**: todo tuning en `UDataAsset`/`UPrimaryDataAsset` (por objeto) o `UDeveloperSettings`
   (global, `config=Game, defaultconfig`, defaults en el constructor). Si falta el asset, el sistema funciona con
   defaults de codigo y loguea un Warning una sola vez (no crashea).
8. **Rendimiento**: limites configurables (ragdolls, piezas, partes sueltas, distancias). Ticks con `PrimaryComponentTick.TickInterval`
   o desactivados cuando no hacen falta; nada de `TActorIterator` por frame; traces acotados; sin allocs por frame.
9. **Logs**: usa las categorias de `AVLog.h` (seccion 4.1). Nada de `LogTemp`.
10. **Thread-safety de animacion**: lo que lea `NativeThreadSafeUpdateAnimation` se copia en `NativeUpdateAnimation` (game thread).
11. **Sin contenido de terceros**. Paths de contenido del juego bajo `/Game/AV/...` (seccion 7).
12. Nada de `git commit` ni cambios de rama.

---------------------------------------------------------------------------------------------------

## 2. Modulos y dependencias

| Modulo | Tipo (.uproject) | Paquetes | Depende de (modulos AV) |
|---|---|---|---|
| AVCore | Runtime | Arquitecto | - |
| AVDamage | Runtime | P08, P09 | AVCore |
| AVRagdoll | Runtime | P05, P06, P07 | AVCore, AVDamage |
| AVVehicles | Runtime | P01, P02, P03, P04 | AVCore, AVDamage |
| AVAnimation | Runtime | P10, P11, P12, P13, P15 (struct) | AVCore, AVDamage, AVRagdoll, AVVehicles |
| AVTesting | **DeveloperTool** (no se compila en Shipping/Test) | P17, P18, P19 | todos |

Grafo sin ciclos: `AVCore <- AVDamage <- {AVRagdoll, AVVehicles} <- AVAnimation <- AVTesting`.
**AVRagdoll y AVVehicles NO se conocen entre si**: se hablan por interfaces de AVCore (`IAVRagdollInterface`,
`IAVVehicleOccupantInterface`, `IAVVehicleInterface`). AVDamage no conoce a nadie salvo AVCore.
El modulo `AmericanVice` (plantilla) no depende de los modulos AV y nadie depende de el.

### Dependencias de motor por modulo (ya puestas en los Build.cs; todas publicas)

- **AVCore**: Core, CoreUObject, Engine, DeveloperSettings, NetCore, PhysicsCore, InputCore, EnhancedInput, GameplayTags.
- **AVDamage**: + PhysicsCore, Chaos, ChaosCore, ChaosSolverEngine, GeometryCollectionEngine, FieldSystemEngine, Niagara, NetCore, DeveloperSettings (+ `SetupModulePhysicsSupport`).
- **AVRagdoll**: + AVDamage, PhysicsCore, Chaos, AnimGraphRuntime, AnimationCore, PhysicsControl, NetCore, DeveloperSettings.
- **AVVehicles**: + AVDamage, ChaosVehicles, ChaosVehiclesCore, ChaosVehiclesEngine, PhysicsCore, Chaos, InputCore, EnhancedInput, Niagara, NetCore, DeveloperSettings.
- **AVAnimation**: + AVDamage, AVRagdoll, AVVehicles, AnimGraphRuntime, AnimationCore, PoseSearch, MotionWarping, AnimationWarpingRuntime, AnimationLocomotionLibraryRuntime, Chooser, BlendStack, ControlRig, RigVM, PhysicsCore, InputCore, EnhancedInput, NetCore, GameplayTags, DeveloperSettings.
- **AVTesting**: publicas: todos los AV + InputCore, EnhancedInput, Json, JsonUtilities, FunctionalTesting, NetCore, DeveloperSettings; privadas: HTTP, HTTPServer, Sockets, Networking, ImageWrapper, RenderCore, RHI, Slate, SlateCore, EngineSettings, ChaosVehicles, PhysicsCore; en editor: UnrealEd, LevelEditor.
  Define publica `AV_WITH_DEV_TOOLS` (1 salvo Shipping). Envuelve con `#if AV_WITH_DEV_TOOLS` el codigo que abre sockets/HTTP.

## 3. Plugins habilitados (nombres verificados en `Engine\Plugins`)

EnhancedInput, ChaosVehiclesPlugin, PoseSearch, MotionWarping, AnimationWarping, AnimationLocomotionLibrary, Chooser,
BlendStack, ControlRig, IKRig, PhysicsControl, GeometryCollectionPlugin, ChaosSolverPlugin, Fracture (Editor), Niagara,
GameplayAbilities (para mas adelante; ningun modulo depende aun), RemoteControl, PythonScriptPlugin (Editor),
EditorScriptingUtilities (Editor), FunctionalTestingEditor (Editor), mas los existentes (ModelingToolsEditorMode, StateTree, GameplayStateTree).

Config agregada por el arquitecto: `DefaultEngine.ini` -> `[HTTPServer.Listeners] DefaultBindAddress=127.0.0.1`.

---------------------------------------------------------------------------------------------------

## 4. AVCore: contratos compartidos (YA ESCRITOS y compilados; leer los headers)

Todos en `Source/AVCore/Public/`. Resumen (el header es la referencia exacta):

### 4.1 `AVLog.h` - categorias de log
`LogAVCore, LogAVVehicles(P03), LogAVTires(P01), LogAVVehicleDynamics(P02), LogAVVehicleNet(P04), LogAVDamage(P08),
LogAVBreakables(P09), LogAVRagdoll(P05), LogAVImpactReaction(P06), LogAVRagdollRecovery(P07), LogAVAnimation(P10/P11),
LogAVTraversal(P12), LogAVVehicleInteraction(P13), LogAVAnimCatalog(P15), LogAVBot(P17), LogAVCommandServer(P18), LogAVTests(P19)`.

### 4.2 `AVCoreTypes.h` - enums
`EAVImpactType {None, Bullet, Melee, Explosion, VehicleHit, Fall, Collision, Fire}`
`EAVCaliber {None, Pistol9mm, Pistol45, Revolver357, SMG9mm, Rifle556, Rifle762, Shotgun12Gauge, Sniper50}`
`EAVBodyZone {None, Head, Neck, Chest, Abdomen, Pelvis, LeftArm, RightArm, LeftHand, RightHand, LeftLeg, RightLeg, LeftFoot, RightFoot}`
`EAVBodyChain {Legs, Torso, Arms, Head, Count}`
`EAVSurfaceType {Default, Asphalt, Concrete, Dirt, Gravel, Grass, Sand, Mud, Ice, Metal, Wood}` (mojado = humedad aparte)
`EAVWeather {Clear, Cloudy, Fog, Rain, Storm}`
`EAVRagdollState {Normal, HitReaction, Falling, Unconscious, Recovering, Dead}`
`EAVVehicleClass {Compact, Sports, Muscle, SUV, Truck, Motorcycle}`
`EAVVehicleZone {Front, Rear, Left, Right, Roof, Count}`
`EAVSeatRole {Driver, Passenger}`, `EAVVehicleSide {Left, Right}`
`EAVDoorState {Closed, Opening, Open, Closing, Detached}`
`EAVCharacterVehicleState {None, MovingToDoor, OpeningDoor, Jacking, Entering, InVehicle, Exiting, JumpingOut, BeingJacked}`
`EAVTraversalType {None, Vault, MantleLow, MantleHigh, DropDown}`
`EAVGait {Walk, Jog, Sprint}`, `EAVStance {Standing, Crouching}`

### 4.3 `AVImpactTypes.h`
```cpp
struct FAVImpactEvent { EAVImpactType Type; EAVCaliber Caliber; float Damage; float Impulse /*kg*cm/s*/;
  FVector_NetQuantize Location; FVector_NetQuantizeNormal Direction; FName HitBone; EAVBodyZone BodyZone;
  float Radius; float RelativeSpeed /*cm/s*/; TObjectPtr<AActor> Instigator; TObjectPtr<AActor> Causer; float ServerTime;
  bool IsValid() const; FVector GetImpulseVector() const; };
struct FAVDamageResult { bool bHandled; float AppliedDamage; float RemainingHealthNormalized; bool bKilledOrDestroyed;
  EAVBodyZone BodyZone; void Accumulate(const FAVDamageResult&); };
```

### 4.4 `AVVehicleTypes.h`
```cpp
struct FAVVehicleInputState { float Throttle /*0..1*/; float Brake /*0..1*/; float Steering /*-1..1*/; bool bHandbrake; float AirPitch; float AirRoll; void Reset(); };
struct FAVVehicleTelemetry { float SpeedKmh; float ForwardSpeedKmh; float EngineRPM; int32 Gear; FAVVehicleInputState AppliedInput;
  int32 NumWheels; int32 NumWheelsOnGround; bool bIsInAir; bool bIsUpsideDown; float DriftAngleDeg; bool bAnyWheelSkidding;
  float HealthNormalized; FVector Location; FRotator Rotation; };
struct FAVDoorDefinition { FName DoorName; EAVVehicleSide Side; FName DoorBone; float OpenAngleDeg; FTransform EntryLocalTransform; FName EntrySocket; FName DetachablePartId; };
struct FAVSeatDefinition { FName SeatName; EAVSeatRole Role; int32 DoorIndex; FName SeatSocket; FTransform SeatOffset; };
struct FAVSeatInfo { int32 SeatIndex; EAVSeatRole Role; int32 DoorIndex; FName SeatSocket; TObjectPtr<APawn> Occupant; TObjectPtr<APawn> ReservedBy; bool IsFree() const; };
struct FAVDoorInfo { int32 DoorIndex; EAVVehicleSide Side; EAVDoorState State; bool bLocked; FTransform EntryWorldTransform; };
```

### 4.5 Interfaces (`Interfaces/`)
Todas `UINTERFACE(meta=(CannotImplementInterfaceInBlueprint))`, funciones C++ `virtual` con implementacion neutra por
defecto (override solo lo que implementes). Se usan con `Cast<IAVX>(Obj)`. Pueden implementarlas actores O componentes.

**`IAVDamageable`** (`AVDamageable.h`) - danio de gameplay, SOLO servidor.
`FAVDamageResult ApplyImpact(const FAVImpactEvent&)`, `float GetHealth() const`, `float GetMaxHealth() const`,
`bool IsDestroyedOrDead() const`, `bool CanReceiveDamage() const`.
Implementan: `UAVVehicleDamageComponent` (P08), `AAVBreakableActor` (P09), `UAVHealthComponent` (P06).

**`IAVImpactReceiver`** (`AVImpactReceiver.h`) - reaccion fisica. Servidor recibe, el implementador replica y simula local.
`void ReceiveImpact(const FAVImpactEvent&, const FAVDamageResult&)`, `bool CanReactToImpact(const FAVImpactEvent&) const`.
Implementa: `UAVImpactReactionComponent` (P06).

**`IAVRagdollInterface`** (`AVRagdollInterface.h`). Implementa: `UAVActiveRagdollComponent` (P05).
`EAVRagdollState GetRagdollState() const`, `bool IsRagdollActive() const`,
`bool RequestRagdollState(EAVRagdollState NewState, float Duration = -1.f)` (servidor; cliente solo HitReaction local),
`void ApplyRagdollImpulse(FName BoneName, const FVector& Impulse, bool bVelocityChange = false)` (local),
`void StartFullRagdoll(const FVector& InheritedVelocity)` (servidor), `void RequestRecovery()` (servidor),
`float GetPhysicsBlendWeight() const`.

**`IAVVehicleInterface`** (`AVVehicleInterface.h`). Implementa: `AAVVehicleBase` (P03). [A] = solo autoridad.
```cpp
EAVVehicleClass GetVehicleClass() const;           USkeletalMeshComponent* GetVehicleMesh() const;
FAVVehicleTelemetry GetTelemetry() const;          FVector GetVehicleVelocity() const;   bool IsVehicleDestroyed() const;
TArray<FAVSeatInfo> GetSeats() const;  int32 GetNumSeats() const;  int32 GetDriverSeatIndex() const;
APawn* GetSeatOccupant(int32 SeatIndex) const;     int32 FindSeatIndexForPawn(const APawn* Pawn) const;
bool IsSeatFree(int32 SeatIndex) const;            FTransform GetSeatWorldTransform(int32 SeatIndex) const;
FName GetSeatAttachSocket(int32 SeatIndex) const;
bool ReserveSeat(APawn* Pawn, int32 SeatIndex);    /*[A]*/  void CancelSeatReservation(APawn* Pawn); /*[A]*/
bool OccupySeat(APawn* Pawn, int32 SeatIndex);     /*[A] no posee*/  void VacateSeat(APawn* Pawn); /*[A]*/
TArray<FAVDoorInfo> GetDoors() const;  EAVDoorState GetDoorState(int32 DoorIndex) const;
FTransform GetDoorEntryWorldTransform(int32 DoorIndex) const;  bool SetDoorState(int32 DoorIndex, EAVDoorState NewState); /*[A]*/
float GetSteeringNormalized() const;  bool GetDriverHandIKTargets(FTransform& OutLeftHand, FTransform& OutRightHand) const;
void SetDriverInputBlocked(bool bBlocked); /*[A]*/
```

**`IAVVehicleOccupantInterface`** (`AVVehicleOccupantInterface.h`). Implementa: `UAVVehicleInteractionComponent` (P13).
`bool IsInVehicle() const`, `AActor* GetCurrentVehicle() const`, `int32 GetCurrentSeatIndex() const`,
`EAVCharacterVehicleState GetVehicleState() const`, `void HandleExitRequest(AActor* Vehicle)` [A],
`void ForceExitVehicle(bool bRagdoll, const FVector& Velocity)` [A], `void HandleBeingJacked(APawn* Jacker)` [A].

### 4.6 `AVImpactLibrary.h` - `UAVImpactLibrary` (BlueprintFunctionLibrary)
```cpp
static FAVDamageResult ApplyImpactToActor(AActor* Target, const FAVImpactEvent& Event); // [A] UNICA entrada de impactos
static FAVImpactEvent MakeImpactFromHit(EAVImpactType, const FHitResult&, const FVector& Direction, float Damage, float Impulse, AActor* Instigator, AActor* Causer, EAVCaliber = None);
static EAVBodyZone GetDefaultBodyZoneForBone(FName BoneName);   // heuristica SK_Mannequin
static EAVBodyChain GetBodyChainForZone(EAVBodyZone Zone);
static EAVVehicleZone GetVehicleZoneFromLocalDirection(const FVector& LocalDirection, float RoofDotThreshold = 0.7f);
static IAVRagdollInterface* FindRagdoll(const AActor*);  static IAVVehicleOccupantInterface* FindVehicleOccupant(const AActor*);
static IAVVehicleInterface* FindVehicle(AActor*);
```
`ApplyImpactToActor`: llama `IAVDamageable::ApplyImpact` en actor+componentes (si `CanReceiveDamage`), acumula,
y luego `IAVImpactReceiver::ReceiveImpact(Event, Total)` en actor+componentes (si `CanReactToImpact`). Completa `ServerTime`.

### 4.7 `Input/AVInputConfig.h` - entrada compartida
`enum class EAVInputAction {Move, Look, Jump, Sprint, Crouch, Aim, Fire, Interact, VehicleThrottle, VehicleBrake, VehicleSteer, VehicleHandbrake, VehicleLook, VehicleExit, VehicleHorn, VehicleAirControl, CameraSwitchShoulder}`
(`CameraSwitchShoulder`: Bool, contexto a pie, default `V` / R3; P10 lo bindea -> `UAVCameraComponent::ToggleShoulder()` de P11.)
`UAVInputConfig : UDataAsset { TMap<EAVInputAction, TObjectPtr<UInputAction>> Actions; TObjectPtr<UInputMappingContext> OnFootMappingContext, VehicleMappingContext; int32 OnFootContextPriority=0, VehicleContextPriority=1;`
`UInputAction* FindAction(EAVInputAction) const; static const UAVInputConfig* Resolve(const UAVInputConfig* Override = nullptr); static const UAVInputConfig* GetCodeDefault(); }`
`Resolve` -> override, si no `UAVCoreSettings::DefaultInputConfig`, si no un default construido en codigo (WASD/mouse/gamepad).
Tipos de valor: Move/Look/VehicleLook/VehicleAirControl = Axis2D (X derecha/yaw/roll, Y adelante/pitch/pitch);
Throttle/Brake = Axis1D [0..1]; Steer = Axis1D [-1..1]; el resto Bool **sin triggers** -> bindear `ETriggerEvent::Started`/`Completed`
(y `Triggered` para ejes). El bot (P17) inyecta sobre ESTAS acciones.

### 4.8 `AVCoreSettings.h` - `UAVCoreSettings` (Project Settings > Game > American Vice Core)
`TSoftObjectPtr<UAVInputConfig> DefaultInputConfig; bool bUseCodeDefaultInputWhenMissing=true; TMap<EAVWeather,float> WeatherSurfaceWetness; float DefaultTimeOfDayHours=12; static const UAVCoreSettings* Get();`

### 4.9 `Environment/AVEnvironmentSubsystem.h` - `UAVEnvironmentSubsystem : UWorldSubsystem`
`float GetTimeOfDayHours() const; void SetTimeOfDayHours(float); EAVWeather GetWeather() const; void SetWeather(EAVWeather);`
`float GetSurfaceWetness() const /*0..1*/; void SetSurfaceWetnessOverride(float /*<0 quita*/); FAVOnEnvironmentChanged OnEnvironmentChanged; static UAVEnvironmentSubsystem* Get(const UObject* WorldContext);`
Solo estado (sin visuales). En red: solo el servidor llama `Set*`.

### 4.10 `AVAnimNames.h` - `FAVAnimNames` (FName estaticos)
Slots: `SlotFullBody="FullBody"`, `SlotUpperBody="UpperBody"`, `SlotAdditive="Additive"`.
Snapshot: `RagdollPoseSnapshot="AVRagdollSnapshot"`.
Warp targets: `WarpTraversalBegin="TraversalBegin"`, `WarpTraversalMiddle="TraversalMiddle"`, `WarpTraversalLand="TraversalLand"`,
`WarpVehicleDoor="VehicleDoor"`, `WarpVehicleSeat="VehicleSeat"`. Los montajes y el AnimBP usan exactamente estos nombres.
Camara: `CameraComponentTag="AVCamera"` (tag de componente que P11 pone en `UAVCameraComponent`; P03 lo busca en el conductor).

---------------------------------------------------------------------------------------------------

## 5. Tabla de propiedad de rutas

Cada paquete crea SOLO archivos dentro de sus carpetas. Public = headers, Private = .cpp (y headers internos).

| Duenio | Rutas |
|---|---|
| Arquitecto | `AmericanVice.uproject`, `Source/*.Target.cs`, `Source/*/*.Build.cs`, `Source/*/Public/<Mod>Module.h`, `Source/*/Private/<Mod>Module.cpp`, `Source/AVCore/**`, `Config/**`, `Docs/Architecture.md` |
| P01 Neumaticos | `Source/AVVehicles/Public/Tires/`, `Source/AVVehicles/Private/Tires/` |
| P02 Dinamica | `Source/AVVehicles/Public/Dynamics/`, `Source/AVVehicles/Private/Dynamics/` |
| P03 Definicion/asistencias/pawn | `Source/AVVehicles/Public/Base/`, `Private/Base/`, `Public/Definition/`, `Private/Definition/`, `Public/Assists/`, `Private/Assists/` (todas bajo `Source/AVVehicles/`) |
| P04 Red de vehiculos | `Source/AVVehicles/Public/Network/`, `Source/AVVehicles/Private/Network/` |
| P05 Ragdoll activo | `Source/AVRagdoll/Public/ActiveRagdoll/`, `Source/AVRagdoll/Private/ActiveRagdoll/` |
| P06 Reacciones | `Source/AVRagdoll/Public/Reactions/`, `Source/AVRagdoll/Private/Reactions/` |
| P07 Recuperacion | `Source/AVRagdoll/Public/Recovery/`, `Source/AVRagdoll/Private/Recovery/` |
| P08 Danio vehiculos | `Source/AVDamage/Public/VehicleDamage/`, `Source/AVDamage/Private/VehicleDamage/` |
| P09 Rompibles | `Source/AVDamage/Public/Breakables/`, `Source/AVDamage/Private/Breakables/` |
| P10 Personaje/locomocion | `Source/AVAnimation/Public/Character/`, `Private/Character/`, `Public/Locomotion/`, `Private/Locomotion/` |
| P11 Capas/IK/Camara | `Source/AVAnimation/Public/IK/`, `Private/IK/`, `Public/Layers/`, `Private/Layers/`, `Public/Camera/`, `Private/Camera/` |
| P12 Traversal | `Source/AVAnimation/Public/Traversal/`, `Source/AVAnimation/Private/Traversal/` |
| P13 Entrar/salir vehiculos | `Source/AVAnimation/Public/VehicleInteraction/`, `Source/AVAnimation/Private/VehicleInteraction/` |
| P14 Pipeline Blender | `Tools/Blender/**`, `Art/Export/**` (salida FBX generada) |
| P15 Importacion/catalogo | `Tools/Unreal/Import/**`, `Content/Data/AnimCatalog.csv`, `Source/AVAnimation/Public/Catalog/`, `Source/AVAnimation/Private/Catalog/` |
| P17 Bot | `Source/AVTesting/Public/Bot/`, `Source/AVTesting/Private/Bot/` |
| P18 Comandos/cheats | `Source/AVTesting/Public/DevTools/`, `Source/AVTesting/Private/DevTools/` |
| P19 Pruebas/mapas | `Source/AVTesting/Public/Tests/`, `Source/AVTesting/Private/Tests/`, `Tools/Unreal/TestMaps/**` |

---------------------------------------------------------------------------------------------------

## 6. Contratos por paquete

Notacion: **Crea** = clases que el paquete escribe (con su archivo). **Provee** = firmas publicas que OTROS usan
(obligatorias, exactas). **Usa** = lo que consume de otros (con la firma exacta, definida tambien en el contrato del otro).
Las propiedades listadas de DataAssets son el minimo; podes agregar mas. Las funciones "Provee" son obligatorias;
podes agregar mas funciones publicas.

### Flujo de entrada / vehiculo (vista general P01-P04, P08, P13)

```
[Input local del conductor] -> AAVVehicleBase (P03) arma FAVVehicleInputState crudo
   -> UAVVehicleAssistComponent::ProcessInput (P03) -> UAVVehicleMovementComponent::ApplyVehicleInput (P04)
   -> setters de Chaos (SetThrottleInput...) -> Chaos replica la entrada al servidor (ServerUpdateState, ya existe en Chaos)
Cada tick en AAVVehicleBase (donde se simula: servidor y conductor local):
   UAVTireModelComponent (P01) ajusta friccion por rueda; UAVVehicleDynamicsComponent (P02) CoM/antivuelco/enderezado;
   UAVVehicleDamageComponent (P08) -> P03 lee GetEnginePowerMultiplier()/IsWheelPunctured() y los aplica (SetMaxEngineTorque, SetWheelGripScale).
Red: UAVVehicleNetComponent (P04) frecuencia adaptativa, relevancia, modo de replicacion fisica y suavizado de proxies.
```

Inicializacion (P03, antes de que Chaos cree el estado fisico: en el constructor/`OnConstruction`/`PreRegisterAllComponents`
copiar la definicion a las propiedades de Chaos; si cambia en runtime, `RecreatePhysicsState()`), luego en `BeginPlay`:
```cpp
TireModel->InitializeTires(AVMovement, Def->TireDefinition);
Dynamics->InitializeDynamics(AVMovement, Def->DynamicsDefinition);
Assists->InitializeAssists(AVMovement, TireModel, Def->Assists);
NetComponent->InitializeNet(AVMovement, Def->NetDefinition);
DamageComponent->InitializeDamage(Def->DamageDefinition, GetMesh(), AVMovement->Wheels.Num());
```
Todos los `Initialize*` aceptan definicion nula (usan defaults / settings) y pueden llamarse mas de una vez.

---

### P01 - Modelo de neumaticos (AVVehicles/Tires)

**Crea**
- `Tires/AVTireTypes.h`:
  - `USTRUCT FAVPacejkaCurve { float B=10.f; float C=1.9f; float D=1.f; float E=0.97f; float Evaluate(float Slip) const; }` (formula magica simplificada: `D*sin(C*atan(B*x - E*(B*x - atan(B*x))))`).
  - `USTRUCT FAVSurfaceGrip { float LongitudinalGrip=1.f; float LateralGrip=1.f; float RollingResistance=0.f; float WetGripMultiplier=0.75f; }`
  - `USTRUCT FAVTireWheelState { int32 WheelIndex=-1; bool bInContact=false; EAVSurfaceType Surface=Default; float SlipRatio=0; float SlipAngleDeg=0; float GripFactor=1; float NormalLoad=0; bool bSkidding=false; }`
- `Tires/AVTireDefinition.h`: `UCLASS(BlueprintType) UAVTireDefinition : UDataAsset` con: `FAVPacejkaCurve Longitudinal, Lateral; TMap<EAVSurfaceType, FAVSurfaceGrip> SurfaceGrip; float LoadSensitivity; float GripLossRate; float GripRecoveryRate; float MinSlidingGrip; float FrontGripScale=1; float RearGripScale=1; float HandbrakeRearLateralScale; float DriftLateralGripScale; float DriftAssist; float PuncturedGripScale=0.35f;` y los parametros base que se empujan a Chaos (`FrictionForceMultiplier, CorneringStiffness, SideSlipModifier, SlipThreshold, SkidThreshold`).
- `Tires/AVTireSettings.h`: `UAVTireSettings : UDeveloperSettings` (config=Game, defaultconfig): `TMap<TEnumAsByte<EPhysicalSurface>, EAVSurfaceType> PhysicalSurfaceMap; TSoftObjectPtr<UAVTireDefinition> DefaultTireDefinition; float SimulatedProxyTickInterval=0.1f; static const UAVTireSettings* Get();`
- `Tires/AVVehicleWheel.h`: `UAVVehicleWheel : UChaosVehicleWheel` (BlueprintType, Blueprintable) + `UAVVehicleWheelFront` (dirige, sin freno de mano) y `UAVVehicleWheelRear` (traccion, freno de mano). Propiedad `TObjectPtr<UAVTireDefinition> TireDefinitionOverride`.
- `Tires/AVTireModelComponent.h`: `UAVTireModelComponent : UActorComponent`.

**Provee**
```cpp
// UAVTireModelComponent
void InitializeTires(UChaosWheeledVehicleMovementComponent* InMovement, const UAVTireDefinition* InDefinition);
UFUNCTION(BlueprintCallable) void SetWheelGripScale(int32 WheelIndex, float Scale);   // P03 (pinchazo P08)
UFUNCTION(BlueprintPure) float GetWheelGripScale(int32 WheelIndex) const;
UFUNCTION(BlueprintPure) FAVTireWheelState GetTireState(int32 WheelIndex) const;
UFUNCTION(BlueprintPure) int32 GetNumWheels() const;
UFUNCTION(BlueprintPure) bool IsDrifting() const;
UFUNCTION(BlueprintPure) float GetDriftAngleDeg() const;
UFUNCTION(BlueprintPure) bool IsAnyWheelSkidding() const;
UFUNCTION(BlueprintPure) float GetMaxSlipRatio(bool bDrivenWheelsOnly) const;  // TCS/ABS de P03
// clases de rueda: UAVVehicleWheel, UAVVehicleWheelFront, UAVVehicleWheelRear (P03 las usa en FAVWheelDefinition::WheelClass)
```
**Usa (motor, verificado)**: `UChaosWheeledVehicleMovementComponent::GetWheelState(int) -> const FWheelStatus&`
(campos `bInContact, PhysMaterial (TWeakObjectPtr<UPhysicalMaterial>), SlipAngle, SlipMagnitude, bIsSkidding, SpringForce, NormalizedSuspensionLength`),
`SetWheelFrictionMultiplier(int, float)`, `SetWheelSlipGraphMultiplier(int, float)`, `Wheels` (array), `GetHandbrakeInput()`, `GetForwardSpeed()`.
`UChaosVehicleWheel` campos: `FrictionForceMultiplier, CorneringStiffness, SideSlipModifier, SlipThreshold, SkidThreshold, LateralSlipGraph, bAffectedBySteering, bAffectedByHandbrake, bAffectedByEngine, AxleType`.
**Usa (AVCore)**: `UAVEnvironmentSubsystem::GetSurfaceWetness()`, `EAVSurfaceType`.
**Red**: sin replicacion propia. Corre donde se simula fisica con autoridad o prediccion (servidor y conductor local);
en proxies simulados solo calcula estado visual (derrape/humo) con `SimulatedProxyTickInterval`.
**Nota**: no reescribir Chaos: el modelo actua por rueda sobre los multiplicadores de friccion/slip de Chaos cada tick
(y, si hace falta, una fuerza lateral correctiva pequena via `AddForceAtLocation` sobre el cuerpo raiz).

---

### P02 - Suspension, masa y transferencia de peso (AVVehicles/Dynamics)

**Crea**
- `Dynamics/AVVehicleDynamicsDefinition.h`: `USTRUCT FAVAxleSuspension { float SpringRate; float SpringPreload; float DampingRatio; float MaxRaise; float MaxDrop; float AntiRollStiffness; }` y `UAVVehicleDynamicsDefinition : UDataAsset { FVector BaseCenterOfMassOffset; float LongitudinalCoMShift; float LateralCoMShift; float CoMShiftInterpSpeed; float LongitudinalWeightTransferScale; float LateralWeightTransferScale; FAVAxleSuspension FrontSuspension, RearSuspension; float BumpImpulseScale; float MaxBumpImpulse; float RolloverResistance; float RolloverAngleDeg; bool bAutoRightEnabled; float AutoRightDelay; float AutoRightTorque; float AutoRightMaxSpeedKmh; float AirborneAngularDamping; }`
- `Dynamics/AVVehicleDynamicsComponent.h`: `UAVVehicleDynamicsComponent : UActorComponent`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleFlipped, AActor*, Vehicle);
void InitializeDynamics(UChaosWheeledVehicleMovementComponent* InMovement, const UAVVehicleDynamicsDefinition* InDefinition);
UFUNCTION(BlueprintPure) FVector GetCurrentCenterOfMassOffset() const;
UFUNCTION(BlueprintPure) float GetLongitudinalLoadTransfer() const;  // -1 atras .. 1 adelante
UFUNCTION(BlueprintPure) float GetLateralLoadTransfer() const;       // -1 izq .. 1 der
UFUNCTION(BlueprintPure) int32 GetNumWheelsOnGround() const;
UFUNCTION(BlueprintPure) bool IsAirborne() const;
UFUNCTION(BlueprintPure) bool IsUpsideDown() const;
UFUNCTION(BlueprintPure) bool IsOnSide() const;
UFUNCTION(BlueprintPure) float GetUpsideDownTime() const;
UFUNCTION(BlueprintCallable) void SetAutoRightEnabled(bool bEnabled);
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void RequestAutoRight();
UPROPERTY(BlueprintAssignable) FAVOnVehicleFlipped OnVehicleFlipped;
```
**Usa (motor)**: `UChaosWheeledVehicleMovementComponent::SetSuspensionParams(float Rate, float Damping, float Preload, float MaxRaise, float MaxDrop, int32 WheelIndex)`,
`GetWheelState`, `bEnableCenterOfMassOverride / CenterOfMassOverride` (verificar si cambia en runtime; si no, usar
`FBodyInstance::COMNudge` + `UpdateMassProperties` o `SetCenterOfMass` del primitive - verificar), `EnableSelfRighting(bool)`,
`UChaosVehicleWheel::RollbarScaling`. Primero usar lo que Chaos ya tiene (rollbar, arcade controls); sumar fuerzas solo donde falte.
**Red**: fuerzas solo donde hay autoridad/prediccion; nada en proxies simulados. `OnVehicleFlipped` dispara en servidor.

---

### P03 - Definicion de vehiculo, asistencias y pawn base (AVVehicles/Definition, Assists, Base)

**Crea**
- `Assists/AVVehicleAssistTypes.h`:
  - `UENUM enum class EAVVehicleAssist : uint8 { ABS, TractionControl, Stability, SteeringAssist, AirControl };`
  - `USTRUCT FAVVehicleAssistConfig { bool bABS=true; float ABSSlipThreshold; float ABSPulseHz; bool bTractionControl=true; float TCSSlipThreshold; float TCSThrottleCut; bool bStability=true; float StabilityYawGain; bool bSteeringAssist=true; FRuntimeFloatCurve SteeringLimitBySpeedKmh; float CounterSteerAssist; float SteeringReturnSpeed; bool bAirControl=true; float AirPitchTorque; float AirRollTorque; float AirYawDamping; }`
- `Assists/AVVehicleAssistComponent.h`: `UAVVehicleAssistComponent : UActorComponent`.
- `Definition/AVVehicleDefinition.h`: `USTRUCT FAVWheelDefinition { FName BoneName; TSubclassOf<UAVVehicleWheel> WheelClass; FVector AdditionalOffset; bool bFront; }` y
  `UAVVehicleDefinition : UPrimaryDataAsset` (PrimaryAssetType `"AVVehicle"`):
  `FText DisplayName; EAVVehicleClass VehicleClass; float Mass=1500; float DragCoefficient; float DownforceCoefficient; float MaxSpeedKmh;`
  `FVehicleEngineConfig EngineSetup; FVehicleTransmissionConfig TransmissionSetup; FVehicleSteeringConfig SteeringSetup; FVehicleDifferentialConfig DifferentialSetup;` (structs de Chaos)
  `TArray<FAVWheelDefinition> Wheels;`
  `TObjectPtr<UAVTireDefinition> TireDefinition; TObjectPtr<UAVVehicleDynamicsDefinition> DynamicsDefinition; TObjectPtr<UAVVehicleNetDefinition> NetDefinition; TObjectPtr<UAVVehicleDamageDefinition> DamageDefinition;`
  `FAVVehicleAssistConfig Assists; TArray<FAVSeatDefinition> Seats; TArray<FAVDoorDefinition> Doors;`
  `FName SteeringWheelBone="steering_wheel"; FTransform LeftHandOnWheel; FTransform RightHandOnWheel; float DoorOpenSpeedDegPerSec=180; float CameraArmLength=600; FVector CameraOffset;`
- `Base/AVVehicleBase.h`: `AAVVehicleBase : AWheeledVehiclePawn, IAVVehicleInterface` (no abstracta, para derivar BPs).

**Provee**
```cpp
// UAVVehicleAssistComponent
void InitializeAssists(UChaosWheeledVehicleMovementComponent* InMovement, UAVTireModelComponent* InTires, const FAVVehicleAssistConfig& InConfig);
FAVVehicleInputState ProcessInput(const FAVVehicleInputState& RawInput, float DeltaSeconds);
UFUNCTION(BlueprintCallable) void SetAssistEnabled(EAVVehicleAssist Assist, bool bEnabled);
UFUNCTION(BlueprintPure) bool IsAssistEnabled(EAVVehicleAssist Assist) const;
UFUNCTION(BlueprintPure) bool IsAssistActive(EAVVehicleAssist Assist) const;   // intervino en el ultimo tick

// AAVVehicleBase
AAVVehicleBase(const FObjectInitializer& ObjectInitializer);
   // -> Super(ObjectInitializer.SetDefaultSubobjectClass<UAVVehicleMovementComponent>(AWheeledVehiclePawn::VehicleMovementComponentName))
UFUNCTION(BlueprintPure) UAVVehicleDefinition* GetVehicleDefinition() const;
UAVVehicleMovementComponent* GetAVMovement() const;
UAVTireModelComponent* GetTireModel() const;
UAVVehicleDynamicsComponent* GetDynamics() const;
UAVVehicleAssistComponent* GetAssists() const;
UAVVehicleNetComponent* GetNetComponent() const;
UAVVehicleDamageComponent* GetDamageComponent() const;
USpringArmComponent* GetCameraBoom() const;  UCameraComponent* GetCamera() const;   // camara propia = FALLBACK (conductor IA/bot sin camara AV)
virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;     // delega en la camara del conductor (ver "Camara" abajo)
UPROPERTY(EditAnywhere, Category="AV|Camera") bool bUseDriverCamera = true;
UFUNCTION(BlueprintCallable) void SetRawDriverInput(const FAVVehicleInputState& RawInput);   // input local y pruebas P19
UFUNCTION(BlueprintPure) FAVVehicleInputState GetRawDriverInput() const;
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void ResetVehicleTo(const FTransform& NewTransform); // teleporte, velocidad 0 (P18/P19)
UFUNCTION(Server, Reliable, WithValidation) void ServerRequestExit();   // conductor pide salir
virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override; // delega en P04
// + TODAS las funciones de IAVVehicleInterface (seccion 4.5)
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AV|Vehicle") TObjectPtr<UAVVehicleDefinition> VehicleDefinition;
```
Estado replicado (P03): `UPROPERTY(ReplicatedUsing=OnRep_SeatOccupants) TArray<TObjectPtr<APawn>> SeatOccupants;`
`UPROPERTY(ReplicatedUsing=OnRep_DoorStates) TArray<EAVDoorState> DoorStates;` (reservas solo en servidor).
Puertas: el vehiculo anima el hueso `DoorBone` localmente segun `DoorStates` (rotacion procedural, sin AnimBP obligatorio).
Entrada: P03 bindea `VehicleThrottle/Brake/Steer/Handbrake/VehicleLook/VehicleExit/VehicleHorn/VehicleAirControl` de
`UAVInputConfig::Resolve(InputConfig)` y agrega `VehicleMappingContext` en `PossessedBy`/`NotifyControllerChanged`
(cliente local) y lo quita al salir. `VehicleExit` -> `ServerRequestExit()` -> en servidor: conductor =
`GetSeatOccupant(GetDriverSeatIndex())` -> `UAVImpactLibrary::FindVehicleOccupant(Driver)->HandleExitRequest(this)`.
Defaults si `VehicleDefinition == nullptr`: 4 ruedas en huesos `wheel_fl, wheel_fr, wheel_rl, wheel_rr`, 2 asientos
(`seat_fl` conductor puerta 0, `seat_fr` pasajero puerta 1), puertas `door_fl` (Left), `door_fr` (Right).
Danio: `BeginPlay` bindea `DamageComponent->OnPartDetached` (si coincide con `FAVDoorDefinition::DetachablePartId` -> `DoorStates[i]=Detached`)
y `OnVehicleDestroyed` (servidor: `SetDriverInputBlocked(true)` y para cada ocupante `FindVehicleOccupant(P)->ForceExitVehicle(true, GetVelocity())`).
Cada tick: `AVMovement->SetMaxEngineTorque(Def->EngineSetup.MaxTorque * DamageComponent->GetEnginePowerMultiplier())` (solo si cambio)
y para cada rueda pinchada `TireModel->SetWheelGripScale(i, TireDef->PuncturedGripScale)`.
Telemetria: `GetTelemetry()` combina Chaos (`GetForwardSpeed`, `GetEngineRotationSpeed`, `GetCurrentGear`), P02 (`GetNumWheelsOnGround`, `IsAirborne`, `IsUpsideDown`), P01 (`GetDriftAngleDeg`, `IsAnyWheelSkidding`), P08 (`GetHealthNormalized`).
**Camara** (contrato con P11): el perfil "vehiculo" lo calcula la camara del PERSONAJE (P11), no el vehiculo. `CalcCamera`:
`if (bUseDriverCamera) { APawn* Driver = GetSeatOccupant(GetDriverSeatIndex()); for (UCameraComponent* C : componentes UCameraComponent del Driver)
if (C->IsActive() && C->ComponentHasTag(FAVAnimNames::CameraComponentTag)) { C->GetCameraView(DeltaTime, OutResult); return; } } Super::CalcCamera(DeltaTime, OutResult);`
(`UCameraComponent::GetCameraView` es `ENGINE_API virtual`, verificado). Sin dependencia de AVAnimation. `VehicleLook` (Axis2D) ->
`AddControllerYawInput(X)` / `AddControllerPitchInput(Y)` (la rotacion de control la usa la camara de P11). La camara propia
(`CameraBoom` con `Def->CameraArmLength/CameraOffset`) solo se usa si no hay conductor con camara AV.
`CameraArmLength`/`CameraOffset` de la definicion ademas sirven a P11 como override por vehiculo (`CameraArmLength > 0`).
**Usa**: P01, P02, P04, P08 (firmas en sus secciones); `IAVVehicleOccupantInterface` (AVCore); `FAVAnimNames::CameraComponentTag` (AVCore).
**Nota**: ABS/TCS de Chaos por rueda (`SetABSEnabled`, `SetTractionControlEnabled`) pueden usarse ademas del filtrado de entrada.

---

### P04 - Red y prediccion de vehiculos (AVVehicles/Network)

**Crea**
- `Network/AVVehicleMovementComponent.h`: `UAVVehicleMovementComponent : UChaosWheeledVehicleMovementComponent`.
- `Network/AVVehicleNetDefinition.h`: `UAVVehicleNetDefinition : UDataAsset { EPhysicsReplicationMode ReplicationMode; float MinNetUpdateFrequency=5; float MaxNetUpdateFrequency=30; float FullRateDistance=3000; float MinRateDistance=15000; float RelevancyDistance=25000; float IdleNetUpdateFrequency=2; float ProxySmoothingSpeed; float MaxSmoothingCorrection; }` (`EPhysicsReplicationMode` esta en `Engine/EngineTypes.h`).
- `Network/AVVehicleNetSettings.h`: `UAVVehicleNetSettings : UDeveloperSettings { TSoftObjectPtr<UAVVehicleNetDefinition> DefaultNetDefinition; float AdaptiveUpdateInterval=0.5f; static const UAVVehicleNetSettings* Get(); }`
- `Network/AVVehicleNetComponent.h`: `UAVVehicleNetComponent : UActorComponent`.

**Provee**
```cpp
// UAVVehicleMovementComponent
UAVVehicleMovementComponent(const FObjectInitializer& ObjectInitializer);
void ApplyVehicleInput(const FAVVehicleInputState& Input);   // usa SetThrottleInput/SetBrakeInput/SetSteeringInput/SetHandbrakeInput/SetPitchInput/SetRollInput
const FAVVehicleInputState& GetAppliedInput() const;
// UAVVehicleNetComponent
void InitializeNet(UAVVehicleMovementComponent* InMovement, const UAVVehicleNetDefinition* InDefinition);
bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation, bool bDefaultRelevant) const;
UFUNCTION(BlueprintPure) float GetCurrentNetUpdateFrequency() const;
UFUNCTION(BlueprintPure) float GetLastCorrectionError() const;
```
**Usa (motor, verificado)**: `UChaosVehicleMovementComponent` ya replica `ReplicatedState` y envia `ServerUpdateState(...)`
desde el cliente que controla; tiene `bUsingNetworkPhysicsPrediction` y `NetworkPhysicsComponent` (prediccion/resimulacion
de Chaos, `Physics/NetworkPhysicsComponent.h`, `Physics/NetworkPhysicsSettingsComponent.h`). `AActor::SetPhysicsReplicationMode(EPhysicsReplicationMode)`.
`AActor::SetNetUpdateFrequency`/`SetMinNetUpdateFrequency` (verificar nombres en 5.8; las propiedades directas estan deprecadas).
**Regla**: NO duplicar la replicacion de entrada de Chaos. Extender: elegir modo de replicacion fisica (PredictiveInterpolation
o Resimulation segun definicion), frecuencia adaptativa por distancia a jugadores/velocidad, relevancia por distancia, suavizado
visual de proxies si hace falta. Si la prediccion de Chaos requiere un ajuste de ini (Project Settings > Physics > Physics Prediction),
pedilo en el reporte; no edites ini.

---

### P05 - Controlador de ragdoll activo (AVRagdoll/ActiveRagdoll)

**Crea**
- `ActiveRagdoll/AVRagdollTypes.h`:
  - `USTRUCT FAVRagdollChainStrength { float OrientationStrength; float AngularVelocityStrength; float PositionStrength; float VelocityStrength; float MaxLinearForce; float MaxAngularForce; float PhysicsBlendWeight; }`
  - `USTRUCT FAVRagdollStateProfile { TMap<EAVBodyChain, FAVRagdollChainStrength> Chains; float BlendInTime; float BlendOutTime; float DefaultDuration=-1; bool bSimulateFullBody; bool bProtectiveArms; bool bBalance; float BalanceStrength; }`
  - `USTRUCT FAVBoneList { TArray<FName> Bones; }`
  - `USTRUCT FAVRagdollNetState { EAVRagdollState State=Normal; FVector_NetQuantize10 InheritedVelocity; uint8 Counter=0; }`
- `ActiveRagdoll/AVRagdollProfile.h`: `UAVRagdollProfile : UDataAsset { TMap<EAVRagdollState, FAVRagdollStateProfile> States; TMap<EAVBodyChain, FAVBoneList> ChainRootBones; FName PelvisBone="pelvis"; FName HeadBone="head"; float RestLinearSpeedThreshold=20; }`
  (defaults de cadenas para SK_Mannequin: Legs=`thigh_l, thigh_r`; Torso=`spine_01`; Arms=`upperarm_l, upperarm_r`; Head=`neck_01`).
- `ActiveRagdoll/AVRagdollSettings.h`: `UAVRagdollSettings : UDeveloperSettings { int32 MaxFullRagdolls=6; int32 MaxPartialRagdolls=10; float MaxSimulationDistance=6000; float DeadFreezeTime=8; TSoftObjectPtr<UAVRagdollProfile> DefaultProfile; static const UAVRagdollSettings* Get(); }`
- `ActiveRagdoll/AVRagdollBudgetSubsystem.h`: `UAVRagdollBudgetSubsystem : UWorldSubsystem`.
- `ActiveRagdoll/AVActiveRagdollComponent.h`: `UAVActiveRagdollComponent : UActorComponent, IAVRagdollInterface`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnRagdollStateChanged, EAVRagdollState, OldState, EAVRagdollState, NewState);
// UAVActiveRagdollComponent
void InitializeRagdoll(USkeletalMeshComponent* InMesh, UPhysicalAnimationComponent* InPhysicalAnimation);
// IAVRagdollInterface: GetRagdollState, IsRagdollActive, RequestRagdollState, ApplyRagdollImpulse, StartFullRagdoll, RequestRecovery, GetPhysicsBlendWeight (override)
UFUNCTION(BlueprintCallable) void PlayHitReaction(FName BoneName, const FVector& Impulse, float Duration);          // local (P06)
UFUNCTION(BlueprintCallable) void SetChainStrengthMultiplier(EAVBodyChain Chain, float Multiplier, float Duration);  // local (P06)
UFUNCTION(BlueprintPure) FVector GetPelvisLocation() const;
UFUNCTION(BlueprintPure) FVector GetPelvisVelocity() const;
UFUNCTION(BlueprintPure) bool IsAtRest() const;
void StopSimulationForRecovery();   // P07: apaga la simulacion conservando la pose (P07 ya guardo el snapshot)
void NotifyRecoveryFinished();      // P07: vuelve a Normal (en servidor replica)
UAVRagdollProfile* GetProfile() const;
USkeletalMeshComponent* GetMesh() const;
UPROPERTY(BlueprintAssignable) FAVOnRagdollStateChanged OnRagdollStateChanged;
UPROPERTY(EditAnywhere) TObjectPtr<UAVRagdollProfile> Profile;
// UAVRagdollBudgetSubsystem
bool RequestFullRagdollSlot(UAVActiveRagdollComponent* Requester, int32 Priority);   // puede expulsar al de menor prioridad/mas lejano
bool RequestPartialSlot(UAVActiveRagdollComponent* Requester);
void ReleaseSlot(UAVActiveRagdollComponent* Requester);
int32 GetActiveFullRagdolls() const;  int32 GetActivePartialRagdolls() const;
```
**Usa (motor)**: `UPhysicalAnimationComponent` (`PhysicsEngine/PhysicalAnimationComponent.h`): `SetSkeletalMeshComponent`,
`ApplyPhysicalAnimationSettingsBelow(FName, const FPhysicalAnimationData&, bool)`, `ApplyPhysicalAnimationProfileBelow`,
`SetStrengthMultiplyer` (verificar ortografia en el header); `USkeletalMeshComponent::SetAllBodiesBelowSimulatePhysics`,
`SetAllBodiesBelowPhysicsBlendWeight`, `AddImpulseToAllBodiesBelow`, `AddImpulse(Impulse, BoneName, bVelChange)`.
Opcional: PhysicsControl (`UPhysicsControlComponent`) si da mejor resultado.
**Usa (P07)**: `UAVRagdollRecoveryComponent::StartRecovery()` (desde `RequestRecovery`, buscado con `GetOwner()->FindComponentByClass<UAVRagdollRecoveryComponent>()`).
**Red**: `UPROPERTY(ReplicatedUsing=OnRep_NetState) FAVRagdollNetState NetState`. El servidor decide Falling/Unconscious/Dead/Recovering;
cada maquina simula su ragdoll local. Durante ragdoll completo el servidor hace seguir la capsula a la pelvis (CMC en MOVE_None)
para que la posicion replicada sea razonable. HitReaction es local y cosmetico.
**Auto-proteccion/balance**: en Falling, si `bProtectiveArms`, subir fuerza de brazos hacia una pose de proteccion; balance basico
en HitReaction aplicando torque/fuerza en pelvis hacia la vertical.

---

### P06 - Reacciones a impactos (AVRagdoll/Reactions)

**Crea**
- `Reactions/AVImpactReactionTypes.h`:
  - `UENUM enum class EAVImpactReactionResult : uint8 { None, Flinch, Stumble, Fall, Launched, Knockout };`
  - `USTRUCT FAVBulletReactionConfig { float ImpulseMultiplier=1; float HitReactionDuration=0.3f; float StumbleChance; float FallChance; }`
  - `USTRUCT FAVVehicleHitReactionConfig { float StumbleSpeedKmh=8; float FallSpeedKmh=18; float LaunchSpeedKmh=35; float LaunchImpulseScale=1; float LaunchUpAngleDeg=25; float MaxLaunchSpeed=2500; }`
  - `USTRUCT FAVExplosionReactionConfig { float RagdollImpulseThreshold; float UpwardBias; FRuntimeFloatCurve FalloffByDistance; }`
- `Reactions/AVImpactReactionDefinition.h`: `UAVImpactReactionDefinition : UDataAsset { TMap<EAVCaliber, FAVBulletReactionConfig> Bullets; TMap<EAVBodyZone, float> ZoneImpulseMultiplier; TMap<FName, EAVBodyZone> BoneZoneOverrides; FAVVehicleHitReactionConfig VehicleHit; FAVExplosionReactionConfig Explosion; float MeleeStumbleImpulse; TSoftObjectPtr<UAnimMontage> StumbleForward, StumbleBackward, StumbleLeft, StumbleRight; float MaxReactionsPerSecond=8; }`
- `Reactions/AVImpactReactionComponent.h`: `UAVImpactReactionComponent : UActorComponent, IAVImpactReceiver`.
- `Reactions/AVHealthComponent.h`: `UAVHealthComponent : UActorComponent, IAVDamageable`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnImpactReaction, const FAVImpactEvent&, Event, EAVImpactReactionResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnHealthChanged, float, NewHealth, float, Delta);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnDeath, AActor*, Killer);
// UAVImpactReactionComponent
virtual void ReceiveImpact(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult) override;   // servidor
virtual bool CanReactToImpact(const FAVImpactEvent& Event) const override;  // false dentro de vehiculo (IAVVehicleOccupantInterface::GetVehicleState()==InVehicle)
UFUNCTION(BlueprintCallable) EAVImpactReactionResult SimulateImpactLocal(const FAVImpactEvent& Event);   // tambien pruebas/cheats
UFUNCTION(BlueprintPure) EAVBodyZone ResolveBodyZone(FName BoneName) const;
UPROPERTY(BlueprintAssignable) FAVOnImpactReaction OnImpactReaction;
UPROPERTY(EditAnywhere) TObjectPtr<UAVImpactReactionDefinition> Definition;
// UAVHealthComponent (IAVDamageable: ApplyImpact, GetHealth, GetMaxHealth, IsDestroyedOrDead, CanReceiveDamage)
UFUNCTION(BlueprintPure) float GetHealthNormalized() const;
UFUNCTION(BlueprintPure) bool IsWounded() const;
UFUNCTION(BlueprintPure) float GetWoundedAmount() const;      // 0 sano .. 1 casi muerto (P10/P11)
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void SetHealth(float NewHealth);
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void Revive();
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void SetInvulnerable(bool bInvulnerable);   // cheat god (P18)
UPROPERTY(BlueprintAssignable) FAVOnHealthChanged OnHealthChanged;
UPROPERTY(BlueprintAssignable) FAVOnDeath OnDeath;
UPROPERTY(EditAnywhere) float MaxHealth = 100.f;   // + TMap<EAVBodyZone,float> ZoneDamageMultiplier; float KnockoutDamageThreshold; float WoundedThresholdNormalized=0.4f;
```
**Usa (P05)**: `UAVActiveRagdollComponent::PlayHitReaction(FName, const FVector&, float)`, `SetChainStrengthMultiplier(EAVBodyChain, float, float)`,
`IAVRagdollInterface::RequestRagdollState`, `StartFullRagdoll`, `ApplyRagdollImpulse`.
**Red**: `ReceiveImpact` (servidor) decide el resultado (estados persistentes via P05 `RequestRagdollState/StartFullRagdoll`, que replican) y llama
`UFUNCTION(NetMulticast, Unreliable) MulticastImpactReaction(const FAVImpactEvent&, EAVImpactReactionResult)`; cada maquina simula impulso/flinch localmente.
Salud: `UPROPERTY(ReplicatedUsing=OnRep_Health) float Health`. Al morir: `FindRagdoll(Owner)->RequestRagdollState(EAVRagdollState::Dead)`.
Knockout (danio de un golpe >= umbral) -> `RequestRagdollState(Unconscious)`.
**Regla de atropellos**: los eventos `VehicleHit` los GENERA SOLO P08 (vehiculo). P06 solo reacciona (no detecta choques con autos).

---

### P07 - Recuperacion / levantarse (AVRagdoll/Recovery)

**Crea**
- `Recovery/AVRecoveryTypes.h`: `UENUM enum class EAVRagdollFacing : uint8 { FaceUp, FaceDown };` y
  `USTRUCT FAVRecoveryNetState { bool bRecovering=false; EAVRagdollFacing Facing=FaceUp; FVector_NetQuantize10 FinalLocation; float FinalYaw=0; uint8 Counter=0; }`
- `Recovery/AVRagdollRecoveryDefinition.h`: `UAVRagdollRecoveryDefinition : UDataAsset { TSoftObjectPtr<UAnimMontage> GetUpFaceUpMontage, GetUpFaceDownMontage; float MinTimeInRagdoll=1.5f; float UnconsciousMinTime=4; float RestSpeedThreshold=20; float MaxTimeToRest=6; float PoseBlendTime=0.25f; float GroundTraceDistance=200; FName PelvisBone="pelvis"; FName FacingBone="spine_03"; bool bAutoRecover=true; }`
- `Recovery/AVRagdollRecoveryComponent.h`: `UAVRagdollRecoveryComponent : UActorComponent`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnRecoveryStarted, EAVRagdollFacing, Facing);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAVOnRecoveryFinished);
void InitializeRecovery(UAVActiveRagdollComponent* InRagdoll, USkeletalMeshComponent* InMesh, UCapsuleComponent* InCapsule);
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) bool StartRecovery();
UFUNCTION(BlueprintPure) bool CanRecover() const;
UFUNCTION(BlueprintPure) bool IsRecovering() const;
UFUNCTION(BlueprintPure) EAVRagdollFacing GetFacing() const;
UFUNCTION(BlueprintPure) float GetRecoveryBlendAlpha() const;     // AnimBP (P10)
UFUNCTION(BlueprintPure) FName GetPoseSnapshotName() const;       // == FAVAnimNames::RagdollPoseSnapshot
UPROPERTY(BlueprintAssignable) FAVOnRecoveryStarted OnRecoveryStarted;
UPROPERTY(BlueprintAssignable) FAVOnRecoveryFinished OnRecoveryFinished;
UPROPERTY(EditAnywhere) TObjectPtr<UAVRagdollRecoveryDefinition> Definition;
```
**Usa (P05)**: `IsAtRest()`, `GetPelvisLocation()`, `GetRagdollState()`, `StopSimulationForRecovery()`, `NotifyRecoveryFinished()`, `OnRagdollStateChanged`.
**Usa (motor)**: `UAnimInstance::SavePoseSnapshot(FName)`, `Montage_Play`, `UCharacterMovementComponent::SetMovementMode`.
**Flujo**: servidor (con `bAutoRecover`) espera reposo -> `StartRecovery` calcula facing (eje del `FacingBone`), ubicacion final
(trace al piso bajo la pelvis) y yaw; replica `UPROPERTY(ReplicatedUsing=OnRep_RecoveryState) FAVRecoveryNetState`.
Cada maquina: `SavePoseSnapshot` -> `StopSimulationForRecovery` -> recolocar capsula en FinalLocation/FinalYaw y la malla en
su offset relativo sin salto -> montaje de levantarse en `FAVAnimNames::SlotFullBody` (el AnimBP mezcla desde el snapshot)
-> al terminar `NotifyRecoveryFinished` y CMC a `MOVE_Walking`. Los clientes corrigen a la ubicacion del servidor (la pose final queda sincronizada).

---

### P08 - Danio de vehiculos (AVDamage/VehicleDamage)

**Crea**
- `VehicleDamage/AVVehicleDamageTypes.h`:
  - `UENUM enum class EAVDeformationMode : uint8 { None, MorphTargets, BoneDisplacement };`
  - `USTRUCT FAVZoneDamageConfig { float MaxHealth=100; float CollisionDamageScale=1; TArray<FName> MorphTargets; TArray<FName> DeformBones; FVector MaxBoneDisplacement; float MaxMorphWeight=1; }`
  - `USTRUCT FAVDetachablePartConfig { FName PartId; FName BoneName; EAVVehicleZone Zone; float DetachBelowZoneHealth=0.25f; TSoftObjectPtr<UStaticMesh> PhysicsMesh; float Lifetime=20; }`
  - `USTRUCT FAVGlassConfig { FName GlassId; EAVVehicleZone Zone; FName MaterialSlotName; FName BoneName; float BreakDamage=10; }`
  - `USTRUCT FAVWheelDamageConfig { int32 WheelIndex; FName WheelBone; float PunctureChancePerBullet=0.5f; }`
  - `USTRUCT FAVZoneHealthState { EAVVehicleZone Zone; float Health; }`
- `VehicleDamage/AVVehicleDamageDefinition.h`: `UAVVehicleDamageDefinition : UDataAsset { EAVDeformationMode DeformationMode; float MaxHealth=1000; TMap<EAVVehicleZone, FAVZoneDamageConfig> Zones; TArray<FAVDetachablePartConfig> Parts; TArray<FAVGlassConfig> Glass; TArray<FAVWheelDamageConfig> Wheels; EAVVehicleZone EngineZone=Front; FRuntimeFloatCurve EnginePowerByHealth; float MinImpactSpeedForDamage=300; FRuntimeFloatCurve CollisionDamageBySpeed; float PedestrianHitMinSpeed=150; TSoftObjectPtr<UNiagaraSystem> SmokeFX, FireFX, ExplosionFX; float SmokeBelowEngineHealth=0.4f; float FireBelowEngineHealth=0.15f; float FireTimeToExplode=8; float ExplosionDamage; float ExplosionRadius; float ExplosionImpulse; }`
- `VehicleDamage/AVVehicleDamageSettings.h`: `UAVVehicleDamageSettings : UDeveloperSettings { int32 MaxDetachedParts=12; float DefaultPartLifetime=20; float CollisionDamageCooldown=0.2f; float ImpactForwardCooldownPerActor=0.5f; TSoftObjectPtr<UAVVehicleDamageDefinition> DefaultDamageDefinition; static const UAVVehicleDamageSettings* Get(); }`
- `VehicleDamage/AVDetachedPartActor.h`: `AAVDetachedPartActor : AActor` (NO replicado, cosmetico local, vida limitada, limite global).
- `VehicleDamage/AVVehicleDamageComponent.h`: `UAVVehicleDamageComponent : UActorComponent, IAVDamageable`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehiclePartDetached, FName, PartId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnWheelPunctured, int32, WheelIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnVehicleZoneDamaged, EAVVehicleZone, Zone, float, HealthNormalized);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleDestroyed, AActor*, Vehicle);
void InitializeDamage(const UAVVehicleDamageDefinition* InDefinition, USkeletalMeshComponent* InMesh, int32 InNumWheels);
// IAVDamageable: ApplyImpact, GetHealth, GetMaxHealth, IsDestroyedOrDead, CanReceiveDamage (override)
UFUNCTION(BlueprintPure) float GetHealthNormalized() const;
UFUNCTION(BlueprintPure) float GetZoneHealthNormalized(EAVVehicleZone Zone) const;
UFUNCTION(BlueprintPure) float GetEngineHealthNormalized() const;
UFUNCTION(BlueprintPure) float GetEnginePowerMultiplier() const;   // [0..1] (P03 lo aplica)
UFUNCTION(BlueprintPure) bool IsWheelPunctured(int32 WheelIndex) const;
UFUNCTION(BlueprintPure) bool IsPartDetached(FName PartId) const;
UFUNCTION(BlueprintPure) bool IsVehicleDestroyed() const;
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void RepairAll();
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void Explode(AActor* InstigatorActor);
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void PunctureWheel(int32 WheelIndex);
UPROPERTY(BlueprintAssignable) FAVOnVehiclePartDetached OnPartDetached;
UPROPERTY(BlueprintAssignable) FAVOnWheelPunctured OnWheelPunctured;
UPROPERTY(BlueprintAssignable) FAVOnVehicleZoneDamaged OnZoneDamaged;
UPROPERTY(BlueprintAssignable) FAVOnVehicleDestroyed OnVehicleDestroyed;
```
**Colisiones (servidor)**: bindea `InMesh->OnComponentHit` (activar `SetNotifyRigidBodyCollision(true)`), calcula zona con
`UAVImpactLibrary::GetVehicleZoneFromLocalDirection` y danio por velocidad relativa (con cooldown). Si el otro actor NO es
vehiculo (`Cast<IAVVehicleInterface>` falla) y la velocidad relativa >= `PedestrianHitMinSpeed`, genera un `FAVImpactEvent`
`Type=VehicleHit, RelativeSpeed, Impulse, Instigator=conductor (GetSeatOccupant del vehiculo via IAVVehicleInterface del owner), Causer=owner`
y llama `UAVImpactLibrary::ApplyImpactToActor(Other, Event)` (cooldown por actor). Vehiculo contra vehiculo: cada uno procesa su propio hit.
Explosion: aplica `ApplyImpactToActor` (Type=Explosion) a actores en radio (overlap acotado) y dispara `OnVehicleDestroyed`.
**Red**: `UPROPERTY(ReplicatedUsing=OnRep_DamageState)`: array de `FAVZoneHealthState`, `uint8 PuncturedWheelsMask`,
`uint32 DetachedPartsMask`, `uint32 BrokenGlassMask`, `bool bDestroyed`, `uint8 FireState`. Los OnRep aplican visuales
(morphs/huesos/vidrios/FX) y sueltan partes como `AAVDetachedPartActor` LOCALES. No depende de Chaos Vehicles.

---

### P09 - Objetos rompibles (AVDamage/Breakables)

**Crea**
- `Breakables/AVBreakableTypes.h`: `UENUM enum class EAVBreakableMode : uint8 { Simple, GeometryCollection };` y
  `USTRUCT FAVBreakState { bool bBroken=false; FVector_NetQuantize ImpactLocation; FVector_NetQuantizeNormal ImpulseDirection; float ImpulseStrength=0; uint8 Counter=0; }`
- `Breakables/AVBreakableDefinition.h`: `UAVBreakableDefinition : UDataAsset { EAVBreakableMode Mode; float MaxHealth=50; float BreakImpulseThreshold; float VehicleBreakSpeedKmh=15; TMap<EAVImpactType,float> DamageMultipliers; bool bBlockVehiclesUntilBroken=false; bool bBecomeDynamicWhole=false; TArray<TSoftObjectPtr<UStaticMesh>> SimplePieceMeshes; float PieceImpulseScale=1; float DebrisLifetime=15; TSoftObjectPtr<UNiagaraSystem> BreakFX; TSoftObjectPtr<USoundBase> BreakSound; float RespawnTime=-1; float VehicleSpeedLossFraction=0.1f; }`
- `Breakables/AVBreakableSettings.h`: `UAVBreakableSettings : UDeveloperSettings { int32 MaxActivePieces=150; int32 MaxActiveGeometryCollections=6; float DefaultDebrisLifetime=15; float DebrisCullDistance=8000; static const UAVBreakableSettings* Get(); }`
- `Breakables/AVBreakableActor.h`: `UCLASS(Abstract) AAVBreakableActor : AActor, IAVDamageable`.
- `Breakables/AVBreakableSimpleActor.h`: `AAVBreakableSimpleActor : AAVBreakableActor` (sin Chaos Destruction: `UStaticMeshComponent`; al romper oculta y suelta piezas simples o se vuelve dinamico entero; postes, cajas, hidrantes, cercas).
- `Breakables/AVBreakableGeometryCollectionActor.h`: `AAVBreakableGeometryCollectionActor : AAVBreakableActor` (`UGeometryCollectionComponent`, quieto/dormido hasta romper; vidrieras, muros).
- `Breakables/AVBreakableSubsystem.h`: `UAVBreakableSubsystem : UTickableWorldSubsystem`.

**Provee**
```cpp
// AAVBreakableActor
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void Break(const FAVImpactEvent& Cause);
UFUNCTION(BlueprintPure) bool IsBroken() const;
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void ResetBreakable();
// IAVDamageable (override)
UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAVBreakableDefinition> Definition;
protected: UPROPERTY(ReplicatedUsing=OnRep_BreakState) FAVBreakState BreakState;  virtual void SimulateBreakLocal(const FAVBreakState& State);
// UAVBreakableSubsystem
bool TryAcquirePieces(int32 Count);   void ReleasePieces(int32 Count);
void RegisterDebris(UPrimitiveComponent* Piece, float Lifetime);    // limpieza automatica (vida + distancia)
int32 GetActivePieceCount() const;    int32 GetMaxActivePieces() const;
UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly) void ResetAllBreakables();   // P18
```
**Red barata**: se replica solo `BreakState` (una vez); las piezas se simulan localmente y NO se replican. Actores con
`NetUpdateFrequency` baja y dormancia (`DORM_DormantAll` hasta romper; usar `FlushNetDormancy` al cambiar).
**Autos**: si `bBlockVehiclesUntilBroken` (muro), la ruptura llega por `ApplyImpact` desde P08 (`VehicleHit`). Si no (poste/caja),
la colision con el canal Vehicle es Overlap y P09 detecta el overlap con un actor `IAVVehicleInterface`, compara `GetTelemetry().SpeedKmh`
con `VehicleBreakSpeedKmh` y rompe (puede frenar un poco al vehiculo con un impulso en contra). Balas: via `ApplyImpact`.

---

### P10 - Personaje, locomocion y Motion Matching (AVAnimation/Character, Locomotion)

**Crea**
- `Locomotion/AVLocomotionTypes.h`:
  - `UENUM enum class EAVLocomotionDatabaseKey : uint8 { Standing, Crouching, Sprinting, Aiming, Wounded, InAir };`
  - `USTRUCT FAVLocomotionAnimData { FVector Velocity; FVector Acceleration; float Speed2D; float Direction; float LeanAngle; float AimYaw; float AimPitch; bool bIsMoving; bool bHasAcceleration; bool bIsInAir; bool bIsCrouching; bool bIsSprinting; bool bIsAiming; EAVGait Gait; EAVStance Stance; float WoundedAmount; EAVCharacterVehicleState VehicleState; bool bIsInVehicle; EAVSeatRole SeatRole; EAVVehicleClass VehicleClass; float VehicleSteering; EAVRagdollState RagdollState; float RagdollBlendWeight; bool bIsRecovering; bool bIsTraversing; EAVTraversalType TraversalType; float GroundDistance; }` (todos `UPROPERTY(BlueprintReadOnly)`).
- `Locomotion/AVLocomotionConfig.h`: `UAVLocomotionConfig : UDataAsset { float WalkSpeed=200; float JogSpeed=450; float SprintSpeed=650; float CrouchSpeed=180; float AimingSpeed=250; float WoundedSpeedScale=0.7f; float MaxLeanAngle=15; float LeanInterpSpeed=6; TMap<EAVLocomotionDatabaseKey, TObjectPtr<UPoseSearchDatabase>> MotionMatchingDatabases; FPoseSearchTrajectoryData TrajectoryData; float HistorySamplingInterval=0.04f; int32 HistoryCount=10; float PredictionSamplingInterval=0.2f; int32 PredictionCount=8; }`
- `Locomotion/AVCharacterAnimInstance.h`: `UAVCharacterAnimInstance : UAnimInstance` (Transient, Blueprintable).
- `Character/AVCharacter.h`: `AAVCharacter : ACharacter` (personaje jugable/NPC base del juego).

**Provee**
```cpp
// AAVCharacter
AAVCharacter(const FObjectInitializer& ObjectInitializer);
// Componentes creados en el constructor (CreateDefaultSubobject) + getters:
UAVCameraComponent* GetAVCamera() const;     // P11; adjunta al RootComponent (capsula), SIN spring arm (la camara hace su propia colision)
UCameraComponent* GetFollowCamera() const;   // devuelve el mismo componente (compatibilidad)
UPhysicalAnimationComponent* GetPhysicalAnimationComponent() const;
UAVActiveRagdollComponent* GetRagdollComponent() const;          // P05
UAVRagdollRecoveryComponent* GetRecoveryComponent() const;       // P07
UAVImpactReactionComponent* GetImpactReactionComponent() const;  // P06
UAVHealthComponent* GetHealthComponent() const;                  // P06
UAVCharacterIKComponent* GetIKComponent() const;                 // P11
UAVTraversalComponent* GetTraversalComponent() const;            // P12
UMotionWarpingComponent* GetMotionWarpingComponent() const;      // motor
UAVVehicleInteractionComponent* GetVehicleInteractionComponent() const; // P13
UFUNCTION(BlueprintPure) bool IsSprinting() const;
UFUNCTION(BlueprintPure) bool IsAiming() const;
UFUNCTION(BlueprintPure) EAVGait GetGait() const;
UFUNCTION(BlueprintPure) EAVStance GetStance() const;
UFUNCTION(BlueprintPure) float GetWoundedAmount() const;   // de UAVHealthComponent::GetWoundedAmount()
UFUNCTION(BlueprintCallable) void SetSprinting(bool bNewSprinting);   // local -> ServerSetSprinting
UFUNCTION(BlueprintCallable) void SetAiming(bool bNewAiming);         // local -> ServerSetAiming
UFUNCTION(BlueprintCallable) void SetOnFootInputEnabled(bool bEnabled);   // P13 (pasajero / animaciones de entrada)
const UAVInputConfig* GetInputConfig() const;   // UAVInputConfig::Resolve(InputConfig)
UAVLocomotionConfig* GetLocomotionConfig() const;
UPROPERTY(EditAnywhere) TObjectPtr<UAVInputConfig> InputConfig;
UPROPERTY(EditAnywhere) TObjectPtr<UAVLocomotionConfig> LocomotionConfig;
// UAVCharacterAnimInstance
UPROPERTY(BlueprintReadOnly) FAVLocomotionAnimData LocomotionData;
UPROPERTY(BlueprintReadOnly) FAVIKAnimData IKData;                // copiado de P11
UPROPERTY(BlueprintReadOnly) FTransformTrajectory Trajectory;     // Animation/TrajectoryTypes.h (FPoseSearchQueryTrajectory esta deprecado)
UPROPERTY(BlueprintReadOnly) FName RagdollPoseSnapshotName;       // de P07
UPROPERTY(BlueprintReadOnly) float RecoveryBlendAlpha;            // de P07
const FAVLocomotionAnimData& GetLocomotionData() const;
UFUNCTION(BlueprintPure, meta=(BlueprintThreadSafe)) UPoseSearchDatabase* GetActiveMotionMatchingDatabase() const;
```
Replicacion: `UPROPERTY(Replicated) bool bIsSprinting, bIsAiming;` + `UFUNCTION(Server, Reliable, WithValidation) ServerSetSprinting(bool)`, `ServerSetAiming(bool)`; agachado con `Crouch()/UnCrouch()` del motor.
Entrada (`SetupPlayerInputComponent` + `NotifyControllerChanged` agrega `OnFootMappingContext`): Move, Look, Jump
(**primero** `GetTraversalComponent()->TryTraversal()`; si devuelve false -> `Jump()`), Sprint, Crouch, Aim,
Interact (`GetVehicleInteractionComponent()->HandleInteractInput()`), CameraSwitchShoulder (Started -> `GetAVCamera()->ToggleShoulder()`).
Rotacion: a pie `bUseControllerRotationYaw=false`, `CMC->bOrientRotationToMovement=true`; apuntando (`bIsAiming`, en servidor,
cliente duenio y en `OnRep`) `bOrientRotationToMovement=false` + `bUseControllerDesiredRotation=true` (el personaje mira hacia la camara).
La camara NO usa `bUsePawnControlRotation`: `UAVCameraComponent` calcula la vista en `GetCameraView` (P11).
BeginPlay: `Ragdoll->InitializeRagdoll(GetMesh(), PhysicalAnimation)`, `RagdollRecovery->InitializeRecovery(Ragdoll, GetMesh(), GetCapsuleComponent())`.
AnimInstance: en `NativeUpdateAnimation` (game thread) copia de los componentes; en `NativeThreadSafeUpdateAnimation` deriva valores
y genera la trayectoria con `UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(this, TrajectoryData, DeltaTime, Trajectory, DesiredControllerYawLastUpdate, Trajectory, ...)` (verificar firma en `PoseSearch/PoseSearchTrajectoryLibrary.h`).
El AnimBP debe tener: nodo Motion Matching (base de datos desde `GetActiveMotionMatchingDatabase`), Pose History, slots
`FullBody`, `UpperBody`, `Additive` y nodo Pose Snapshot con `RagdollPoseSnapshotName`. El AnimBP lo arma el usuario en editor;
P10 deja todo expuesto. Esqueleto: SK_Mannequin.
**Usa**: P05 `InitializeRagdoll`, `GetRagdollState`, `GetPhysicsBlendWeight`; P06 `UAVHealthComponent::GetWoundedAmount`;
P07 `InitializeRecovery`, `IsRecovering`, `GetRecoveryBlendAlpha`, `GetPoseSnapshotName`; P11 `UAVCharacterIKComponent::GetIKAnimData`;
P12 `TryTraversal`, `IsTraversing`, `GetCurrentTraversalType`; P13 `HandleInteractInput`, `GetVehicleState`, `IsInVehicle`, `GetCurrentVehicle`, `GetCurrentSeatIndex`;
`IAVVehicleInterface::GetVehicleClass`, `GetSteeringNormalized`, `GetSeats`;
P11 `UAVCameraComponent` (`Camera/AVCameraComponent.h`): `CreateDefaultSubobject<UAVCameraComponent>(TEXT("AVCamera"))`, `ToggleShoulder()`.

---

### P11 - Capas, IK, apuntado y camara (AVAnimation/IK, Layers, Camera)

**Crea**
- `IK/AVIKTypes.h`: `USTRUCT(BlueprintType) FAVIKAnimData { FVector LeftFootOffset; FVector RightFootOffset; FRotator LeftFootRotation; FRotator RightFootRotation; float PelvisOffsetZ; float LeftFootAlpha; float RightFootAlpha; FVector LookAtLocation; float LookAtAlpha; FTransform LeftHandTarget; FTransform RightHandTarget; float LeftHandAlpha; float RightHandAlpha; float AimYaw; float AimPitch; }` (todo `UPROPERTY(BlueprintReadOnly)`; objetivos de mano en espacio mundo).
- `IK/AVIKConfig.h`: `UAVIKConfig : UDataAsset { FName LeftFootBone="foot_l"; FName RightFootBone="foot_r"; FName PelvisBone="pelvis"; float FootTraceUp=50; float FootTraceDown=75; float MaxPelvisOffset=40; float FootInterpSpeed=15; float PelvisInterpSpeed=10; float MaxFootTiltDeg=30; float FootIKMaxSpeed=300; float LookAtMaxYaw=70; float LookAtMaxPitch=40; float LookAtInterpSpeed=8; float LookAtMaxDistance=1500; TEnumAsByte<ECollisionChannel> TraceChannel=ECC_Visibility; float MaxIKDistanceFromCamera=3000; }`
- `IK/AVCharacterIKComponent.h`: `UAVCharacterIKComponent : UActorComponent`.
- `Layers/AVAnimLayerConfig.h`: `UAVAnimLayerConfig : UDataAsset { FName UpperBodyRootBone="spine_01"; float AimUpperBodyWeight=1; TSoftObjectPtr<UAnimSequence> BreathingAdditive, FatigueAdditive, WoundedAdditive; float FatigueBuildUpRate=0.15f; float FatigueRecoverRate=0.1f; }`
- `Layers/AVLayerAnimInstance.h`: `UAVLayerAnimInstance : UAnimInstance` (base de Linked Anim Layers).

**Provee**
```cpp
// UAVCharacterIKComponent
const FAVIKAnimData& GetIKAnimData() const;                                        // P10 lo copia cada frame
UFUNCTION(BlueprintCallable) void SetLookAtTarget(FVector WorldLocation, float Alpha = 1.f);
UFUNCTION(BlueprintCallable) void ClearLookAtTarget();
UFUNCTION(BlueprintCallable) void SetHandIKTarget(bool bLeftHand, const FTransform& WorldTarget, float Alpha);   // armas, puertas (P13)
UFUNCTION(BlueprintCallable) void ClearHandIKTarget(bool bLeftHand);
UFUNCTION(BlueprintCallable) void SetFootIKEnabled(bool bEnabled);
UPROPERTY(EditAnywhere) TObjectPtr<UAVIKConfig> Config;
// UAVLayerAnimInstance
UPROPERTY(BlueprintReadOnly) FAVLocomotionAnimData LocomotionData;   // copia del UAVCharacterAnimInstance principal
UPROPERTY(BlueprintReadOnly) FAVIKAnimData IKData;
UPROPERTY(BlueprintReadOnly) float UpperBodyBlendWeight;  float BreathingAlpha;  float FatigueAlpha;  float WoundedAlpha;  (todos BlueprintReadOnly)
UPROPERTY(EditAnywhere) TObjectPtr<UAVAnimLayerConfig> LayerConfig;
```
Comportamiento: traces de pies en game thread (con `TickInterval` y apagado lejos de camara, en vehiculo, en ragdoll o a velocidad > `FootIKMaxSpeed`).
En vehiculo como conductor: manos desde `IAVVehicleInterface::GetDriverHandIKTargets` del vehiculo de `IAVVehicleOccupantInterface::GetCurrentVehicle()`.
Exponer funciones `BlueprintPure, BlueprintThreadSafe` utiles para AnimBP/Control Rig (ej. en una `UBlueprintFunctionLibrary` `UAVIKFunctionLibrary` en `IK/`).
**Usa**: P10 `UAVCharacterAnimInstance::GetLocomotionData()` (desde `UAVLayerAnimInstance`, via `GetOwningComponent()->GetAnimInstance()`); AVCore interfaces.

#### P11 (cont.) - Camara en tercera persona por encima del hombro (AVAnimation/Camera)

**Crea**
- `Camera/AVCameraTypes.h`:
  - `UENUM(BlueprintType) enum class EAVCameraContext : uint8 { Street, Interior, Vehicle, Aiming, Ragdoll };`
  - `UENUM(BlueprintType) enum class EAVCameraShoulder : uint8 { Right, Left };`
  - `USTRUCT(BlueprintType) FAVCameraProfile { float ArmLength=300; FVector ShoulderOffset=FVector(0,45,60) /*Y>0 hombro derecho; se espeja con Left*/;
    FVector PivotOffset=FVector(0,0,50) /*desde el pivote*/; float FieldOfView=80; float BlendTime=0.35f; float LocationLagSpeed=12 /*0=sin lag*/;
    float PitchMin=-70; float PitchMax=60; bool bAutoAlignBehindTarget=false; float AutoAlignDelay=1.5f; float AutoAlignSpeed=3;
    float SpeedArmLengthBonus=0; float SpeedForMaxBonusKmh=120; }` (todo `UPROPERTY(EditAnywhere, BlueprintReadWrite)`).
- `Camera/AVCameraConfig.h`: `UAVCameraConfig : UDataAsset { TMap<EAVCameraContext, FAVCameraProfile> Profiles; float ProbeRadius=12;
  TEnumAsByte<ECollisionChannel> ProbeChannel=ECC_Camera; float CollisionRecoverSpeed=6; float MinDistanceToPivot=20; float HideOwnerDistance=50;
  float ShoulderSwitchBlendTime=0.25f; EAVCameraShoulder DefaultShoulder=Right; bool bDetectInteriorByTrace=true; float InteriorRoofTraceHeight=500;
  float InteriorCheckInterval=0.25f; bool bUseVehicleDefinitionOverrides=true;
  UFUNCTION(BlueprintPure) FAVCameraProfile GetProfile(EAVCameraContext Context) const; }`
  El constructor llena `Profiles` con defaults para los 5 contextos (orientativo: Interior 170/FOV75, Street 300/80, Vehicle 650/85 con
  `bAutoAlignBehindTarget=true` y `SpeedArmLengthBonus=150`, Aiming 110/FOV60/ShoulderOffset(0,60,65)/BlendTime 0.15, Ragdoll 380/80).
  Si `Config` es nulo se usa `GetDefault<UAVCameraConfig>()` (CDO con esos defaults) + Warning una vez.
- `Camera/AVCameraContextVolume.h`: `AAVCameraContextVolume : AVolume { UPROPERTY(EditAnywhere) EAVCameraContext Context=Interior; UPROPERTY(EditAnywhere) int32 Priority=0; }`
  (marca interiores/tuneles a mano). Se registran en `Camera/AVCameraVolumeSubsystem.h` `UAVCameraVolumeSubsystem : UWorldSubsystem`
  (`RegisterVolume/UnregisterVolume` en BeginPlay/EndPlay; `bool FindContextAt(const FVector& Point, EAVCameraContext& OutContext) const` usando
  `AVolume::EncompassesPoint(FVector, float, float*)`, verificado). Nada de iterar actores del mundo.
- `Camera/AVCameraComponent.h`: `UAVCameraComponent : UCameraComponent` (Blueprintable, `ClassGroup=(AV)`).

**Provee**
```cpp
UAVCameraComponent(const FObjectInitializer& ObjectInitializer);   // agrega ComponentTags FAVAnimNames::CameraComponentTag; bUsePawnControlRotation=false
virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;  // calcula pivote + perfil mezclado + colision
UFUNCTION(BlueprintCallable) void ToggleShoulder();
UFUNCTION(BlueprintCallable) void SetShoulder(EAVCameraShoulder NewShoulder);
UFUNCTION(BlueprintPure) EAVCameraShoulder GetShoulder() const;
UFUNCTION(BlueprintPure) EAVCameraContext GetCurrentContext() const;
UFUNCTION(BlueprintCallable) void SetContextOverride(EAVCameraContext Context);   // cinematicas / pruebas / P18
UFUNCTION(BlueprintCallable) void ClearContextOverride();
UFUNCTION(BlueprintPure) FVector GetAimPivotLocation() const;     // origen para traces de apuntado (armas futuras)
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AV|Camera") TObjectPtr<UAVCameraConfig> Config;
```
**Comportamiento**
- Contexto (prioridad): override > `Ragdoll` (`UAVImpactLibrary::FindRagdoll(Owner)->IsRagdollActive()`) > `Vehicle`
  (`UAVImpactLibrary::FindVehicleOccupant(Owner)->IsInVehicle()`) > `Aiming` (`Cast<AAVCharacter>(Owner)->IsAiming()`) >
  `Interior` (volumen de `UAVCameraVolumeSubsystem`, o si `bDetectInteriorByTrace` un trace hacia arriba de `InteriorRoofTraceHeight` que pega techo,
  evaluado cada `InteriorCheckInterval`, no por frame) > `Street`.
- Pivote: Vehicle -> actor del vehiculo (`GetCurrentVehicle()`); Ragdoll -> hueso `pelvis` de la malla del owner; resto -> owner + `PivotOffset` (suavizado al agacharse).
  Con `bUseVehicleDefinitionOverrides`, si el vehiculo es `AAVVehicleBase` y `GetVehicleDefinition()->CameraArmLength > 0`, usa ese largo y suma `CameraOffset`.
- Rotacion: `GetControlRotation()` del controller de `Cast<APawn>(Owner)`; si no tiene (conductor: el PC posee el vehiculo) usa el controller del vehiculo.
  Pitch limitado por perfil. Auto-alineado (Vehicle): sin input de mirar durante `AutoAlignDelay`, interpola el yaw de control hacia el rumbo de la velocidad
  del vehiculo con `SetControlRotation` SOLO en el `APlayerController` local (no afecta la fisica ni la red).
- Mezcla: al cambiar de contexto interpola todos los campos del perfil en `BlendTime` (ease in/out); hombro con `ShoulderSwitchBlendTime`.
  Brazo extra por velocidad del vehiculo (`SpeedArmLengthBonus` a `SpeedForMaxBonusKmh`, de `IAVVehicleInterface::GetTelemetry().SpeedKmh`).
- Colision: sphere sweep pivote -> posicion deseada (`ProbeRadius`, `ProbeChannel`, ignorando owner, vehiculo y ocupantes); acerca al instante, se aleja con
  `CollisionRecoverSpeed`; si queda a menos de `HideOwnerDistance` oculta la malla del owner solo para el jugador local.
- Red: **nada replicado** (cosmetico local). Solo calcula cuando es la vista activa (GetCameraView lo llama el camera manager local; el vehiculo de P03
  lo llama desde su `CalcCamera` cuando el personaje conduce). Sin tick salvo el chequeo de interior por timer. Cero allocs por frame.
**Usa**: P10 `AAVCharacter::IsAiming()`; P03 `AAVVehicleBase::GetVehicleDefinition()` (`CameraArmLength`, `CameraOffset`); AVCore `UAVImpactLibrary::FindRagdoll/FindVehicleOccupant`,
`IAVVehicleInterface::GetTelemetry/GetVehicleVelocity`, `FAVAnimNames::CameraComponentTag`. **Lo usan**: P10 (crea el componente y bindea el hombro), P03 (`CalcCamera` por tag).

---

### P12 - Traversal con Motion Warping (AVAnimation/Traversal)

**Crea**
- `Traversal/AVTraversalTypes.h`:
  - `USTRUCT FAVTraversalCheckResult { EAVTraversalType Type=None; FVector_NetQuantize FrontLedgeLocation; FVector_NetQuantizeNormal FrontLedgeNormal; FVector_NetQuantize BackLedgeLocation; FVector_NetQuantize BackFloorLocation; float ObstacleHeight=0; float ObstacleDepth=0; bool bHasBackLedge=false; bool bHasBackFloor=false; bool IsValid() const; }`
  - `USTRUCT FAVTraversalActionConfig { EAVTraversalType Type; float MinHeight; float MaxHeight; float MinDepth; float MaxDepth; float MaxApproachDistance; float MinApproachSpeed; bool bRequiresBackFloor; TSoftObjectPtr<UAnimMontage> Montage; float PlayRate=1; }`
  - `USTRUCT FAVTraversalNetState { FAVTraversalCheckResult Result; uint8 Counter=0; }`
- `Traversal/AVTraversalDefinition.h`: `UAVTraversalDefinition : UDataAsset { TArray<FAVTraversalActionConfig> Actions; float ForwardTraceDistance=150; float TraceRadius=30; TEnumAsByte<ECollisionChannel> TraceChannel=ECC_Visibility; float ServerValidationTolerance=50; }`
- `Traversal/AVTraversalComponent.h`: `UAVTraversalComponent : UActorComponent`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnTraversalStarted, EAVTraversalType, Type);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnTraversalFinished, EAVTraversalType, Type, bool, bInterrupted);
UFUNCTION(BlueprintCallable) bool TryTraversal();     // local: detecta, predice (montaje local) y llama ServerRequestTraversal; false si no hay accion
UFUNCTION(BlueprintCallable) bool DetectTraversal(FAVTraversalCheckResult& OutResult) const;
UFUNCTION(BlueprintPure) bool IsTraversing() const;
UFUNCTION(BlueprintPure) EAVTraversalType GetCurrentTraversalType() const;
UPROPERTY(BlueprintAssignable) FAVOnTraversalStarted OnTraversalStarted;
UPROPERTY(BlueprintAssignable) FAVOnTraversalFinished OnTraversalFinished;
UPROPERTY(EditAnywhere) TObjectPtr<UAVTraversalDefinition> Definition;
```
**Red**: `UFUNCTION(Server, Reliable, WithValidation) ServerRequestTraversal(const FAVTraversalCheckResult& ClientResult)`: el servidor
re-detecta y valida (tolerancia), y publica `UPROPERTY(ReplicatedUsing=OnRep_TraversalState) FAVTraversalNetState`; proxies simulados
reproducen el montaje con los mismos warp targets; el cliente que predijo y fue rechazado cancela el montaje.
**Usa (motor)**: `UMotionWarpingComponent::AddOrUpdateWarpTargetFromTransform(FName, FTransform)` (warp targets `FAVAnimNames::WarpTraversal*`),
`UCharacterMovementComponent::SetMovementMode(MOVE_Flying)` durante el montaje, slot `FAVAnimNames::SlotFullBody`.
El componente encuentra `UMotionWarpingComponent` en el owner (`FindComponentByClass`). No traversal si esta en vehiculo/ragdoll.

---

### P13 - Entrar y salir de vehiculos (AVAnimation/VehicleInteraction)

**Crea**
- `VehicleInteraction/AVVehicleInteractionTypes.h`:
  - `USTRUCT FAVVehicleEntryAnims { TSoftObjectPtr<UAnimMontage> OpenDoor, Enter, Exit, JackDriver, BeingJacked, JumpOut; }`
  - `USTRUCT FAVVehicleClassEntryAnims { FAVVehicleEntryAnims Left; FAVVehicleEntryAnims Right; }`
  - `USTRUCT FAVVehicleInteractionNetState { EAVCharacterVehicleState State=None; TObjectPtr<AActor> Vehicle; int32 SeatIndex=-1; int32 DoorIndex=-1; uint8 Counter=0; float StateStartServerTime=0; }`
- `VehicleInteraction/AVVehicleEntryDefinition.h`: `UAVVehicleEntryDefinition : UDataAsset { TMap<EAVVehicleClass, FAVVehicleClassEntryAnims> Anims; float SearchRadius=600; float DoorAcceptanceRadius=40; float WalkToDoorTimeout=4; float StateTimeout=5; float JumpOutMinSpeedKmh=25; float JumpOutInheritVelocityScale=0.8f; float ExitClearanceRadius=40; bool bAllowCarjack=true; }`
- `VehicleInteraction/AVVehicleInteractionComponent.h`: `UAVVehicleInteractionComponent : UActorComponent, IAVVehicleOccupantInterface`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnVehicleStateChanged, EAVCharacterVehicleState, OldState, EAVCharacterVehicleState, NewState);
UFUNCTION(BlueprintCallable) void HandleInteractInput();     // P10: a pie -> entrar al mejor; pasajero -> salir
UFUNCTION(BlueprintCallable) bool FindBestEntry(AActor*& OutVehicle, int32& OutSeatIndex) const;
UFUNCTION(BlueprintCallable) void RequestEnterVehicle(AActor* Vehicle, int32 SeatIndex);   // -> ServerRequestEnter
UFUNCTION(BlueprintCallable) void RequestExitVehicle();                                    // -> ServerRequestExit (solo pasajero; el conductor sale via P03)
UFUNCTION(BlueprintCallable) void CancelEntry();
// IAVVehicleOccupantInterface (override): IsInVehicle, GetCurrentVehicle, GetCurrentSeatIndex, GetVehicleState, HandleExitRequest, ForceExitVehicle, HandleBeingJacked
UPROPERTY(BlueprintAssignable) FAVOnVehicleStateChanged OnVehicleStateChanged;
UPROPERTY(EditAnywhere) TObjectPtr<UAVVehicleEntryDefinition> Definition;
```
**Red / flujo (servidor con autoridad, estado `UPROPERTY(ReplicatedUsing=OnRep_NetState) FAVVehicleInteractionNetState`)**:
1. Cliente (personaje poseido) `ServerRequestEnter(Vehicle, Seat)` (Server, Reliable, WithValidation: distancia <= SearchRadius*1.5, vehiculo valido).
2. Servidor: `IAVVehicleInterface::ReserveSeat`; estado `MovingToDoor` (camina a `GetDoorEntryWorldTransform`; con motion warping `FAVAnimNames::WarpVehicleDoor`),
   `OpeningDoor` (`SetDoorState(Door, Opening/Open)`), si hay conductor y es carjack: `Jacking` + `FindVehicleOccupant(Driver)->HandleBeingJacked(Owner)`,
   `Entering` (montaje, warp `WarpVehicleSeat`), `InVehicle`: `OccupySeat`, adjuntar a `GetVehicleMesh()` en `GetSeatAttachSocket`, capsula sin colision, CMC `MOVE_None`;
   si es conductor: `Controller->Possess(Vehicle)` (guardar referencia al personaje). Puerta a `Closing/Closed`.
3. Salida del conductor: llega por `AAVVehicleBase::ServerRequestExit` (el personaje ya no esta poseido, no puede enviar RPCs) ->
   `HandleExitRequest(Vehicle)`: si `GetTelemetry().SpeedKmh >= JumpOutMinSpeedKmh` -> `JumpingOut` (desadjuntar, `FindRagdoll(Owner)->StartFullRagdoll(VehicleVelocity*JumpOutInheritVelocityScale)`)
   si no `Exiting` (montaje). En ambos: `VacateSeat`, `SetDriverInputBlocked(true)` si era conductor, `Controller->Possess(Character)`.
4. Pasajero: `RequestExitVehicle()` -> `ServerRequestExit()` desde el personaje (sigue poseido).
5. Robustez: timeout por estado (`StateTimeout`), cancelar si el vehiculo se destruye/aleja/el asiento se ocupa; `CancelSeatReservation`;
   `ForceExitVehicle` desde P03 (explosion). Clientes: OnRep reproduce montajes y adjunta/desadjunta localmente.
**Usa**: `IAVVehicleInterface` (todas las de asientos/puertas/telemetria), `IAVRagdollInterface::StartFullRagdoll`, `AAVCharacter::SetOnFootInputEnabled(bool)` (P10),
`UAVCharacterIKComponent::SetHandIKTarget` (P11, opcional para la manija), `UMotionWarpingComponent`, montajes en `SlotFullBody`.

---

### P14 - Pipeline Blender (Tools/Blender)

**Crea** en `Tools/Blender/`: `README.md`, `av_common.py` (utilidades, nombres de huesos), `clean_animation.py` (pies deslizando:
bloquear contactos por umbral de velocidad/altura; ruido: filtro de curvas), `retarget_to_base.py` (retarget a esqueleto base compatible
con SK_Mannequin UE5: `root, pelvis, spine_01..spine_05, neck_01, neck_02, head, clavicle_l/r, upperarm_l/r, lowerarm_l/r, hand_l/r` (+ dedos),
`thigh_l/r, calf_l/r, foot_l/r, ball_l/r`, `ik_foot_root, ik_foot_l/r, ik_hand_root, ik_hand_gun, ik_hand_l/r`), `generate_procedural.py`
(ciclos walk/jog/sprint parametrizados por velocidad/zancada/cadencia; gestos basicos: saludar, senalar, encogerse de hombros, mirar telefono),
`batch_export_fbx.py` (escala 1.0, Z arriba/-Y adelante segun convencion UE, sin "Add Leaf Bones", "Bake Animation"),
`generate_test_vehicle.py` (opcional: auto de prueba original con huesos `root, body, wheel_fl, wheel_fr, wheel_rl, wheel_rr, door_fl, door_fr, hood, trunk, bumper_front, bumper_rear, steering_wheel, seat_fl, seat_fr`
y shape keys `dmg_front, dmg_rear, dmg_left, dmg_right, dmg_roof`), `tests/run_background_tests.py`.
Ejecucion: `D:\Blender\blender.exe --background --python Tools/Blender/<script>.py -- <args>`. Si podes ejecutar Blender, corre la prueba en background.
**Salida (contrato con P15)**: `Art/Export/Animations/<Category>/<AnimId>.fbx` (AnimId = columna `Name` del catalogo P15, Category = valor de `EAVAnimCategory`),
`Art/Export/Vehicles/SK_AV_TestCar.fbx`. Un JSON por lote `Art/Export/manifest.json` (`[{ "id", "category", "file", "frames", "fps", "loop", "root_motion" }]`).

---

### P15 - Importacion a Unreal y catalogo (Tools/Unreal/Import, Content/Data/AnimCatalog.csv, AVAnimation/Catalog)

**Crea**
- `Catalog/AVAnimCatalogRow.h` (+ `Private/Catalog/AVAnimCatalogRow.cpp` si hace falta):
  - `UENUM(BlueprintType) enum class EAVAnimCatalogStatus : uint8 { Pending UMETA(DisplayName="Pendiente"), InProgress, Created, Imported, Integrated };`
  - `UENUM(BlueprintType) enum class EAVAnimCategory : uint8 { Locomotion, Parkour, Vehicle, Melee, Weapons, Reactions, Police, Robbery, Pedestrian, Social, Phone, Arrest, Loot, Hideout, Gang };`
    (sandbox: `Arrest` = rendirse con manos arriba, ser arrestado/esposado, arrestar; `Loot` = cargar bolso de botin en la espalda, meter dinero al bolso,
    soltar/levantar bolso, abrir caja fuerte; `Hideout` = construir/colocar objetos del escondite, usar banco de trabajo; `Gang` = gestos/saludos de banda.)
  - `USTRUCT(BlueprintType) struct AVANIMATION_API FAVAnimCatalogRow : public FTableRowBase { EAVAnimCategory Category; FString Scene; FString Description; EAVAnimCatalogStatus Status=Pending; FString SourceFile; TSoftObjectPtr<UAnimSequenceBase> Asset; FName PoseSearchDatabase; bool bLooping=false; bool bRootMotion=false; bool bMirrorable=false; int32 Priority=2; FString Notes; }`
- `Content/Data/AnimCatalog.csv`: cabecera exacta `Name,Category,Scene,Description,Status,SourceFile,Asset,PoseSearchDatabase,bLooping,bRootMotion,bMirrorable,Priority,Notes`;
  `Status=Pending` en todas (equivale a "pendiente"); enums por nombre (`Locomotion`), bools `True/False`. TODAS las animaciones necesarias por escena
  (locomocion, parkour, vehiculos, cuerpo a cuerpo, armas, reacciones, policia, robos, peatones, social, telefono, y del sandbox: rendirse con manos arriba,
  ser arrestado/esposado, cargar bolso de botin en la espalda, meter dinero al bolso, construir/colocar objetos del escondite, abrir caja fuerte,
  usar banco de trabajo, gestos de banda), incluyendo las que usan P06/P07/P12/P13.
- `Tools/Unreal/Import/`: `README.md`, `av_import_fbx.py` (lote desde `Art/Export/manifest.json` -> `/Game/AV/Animations/<Category>/<AnimId>`),
  `av_retarget.py` (IK Rig/Retargeter al Mannequin: `/Game/AV/Animations/Retarget/`), `av_pose_search.py` (crea/actualiza `UPoseSearchSchema`
  `/Game/AV/Animations/PoseSearch/PSS_AV_Default` y bases `PSD_<Nombre>` segun la columna `PoseSearchDatabase`), `av_catalog.py`
  (crea/actualiza DataTable `/Game/Data/DT_AnimCatalog` desde el CSV y actualiza `Status`/`Asset`), opcional import de `SK_AV_TestCar.fbx` a `/Game/AV/Vehicles/TestCar/`.
**Usa**: salida de P14 (seccion P14). Los nombres de bases de datos deben coincidir con lo que P10 espera en `UAVLocomotionConfig::MotionMatchingDatabases` (los asigna el usuario).

---

### P17 - Jugador bot (AVTesting/Bot)

**Crea**
- `Bot/AVBotTypes.h`:
  - `UENUM enum class EAVBotAction : uint8 { Wait, Move, MoveToLocation, Look, LookAtLocation, Jump, Sprint, Crouch, Interact, Throttle, Brake, Steer, Handbrake, DriveRoute, StopVehicle, ExitVehicle, ConsoleCommand };`
  - `UENUM enum class EAVBotCondition : uint8 { None, Elapsed, IsOnFoot, IsInVehicle, IsDriver, SpeedAboveKmh, SpeedBelowKmh, NearLocation, IsRagdoll, IsGrounded, IsInAir, VehicleUpright, VehicleUpsideDown };`
  - `USTRUCT FAVBotConditionSpec { EAVBotCondition Condition; float Value; FVector Location; float Radius=200; bool bNegate=false; }`
  - `USTRUCT FAVBotStep { FString Name; EAVBotAction Action; FVector2D Axis; float Value; FVector Location; TArray<FVector> Route; float Duration; FString Command; TArray<FAVBotConditionSpec> SuccessConditions; TArray<FAVBotConditionSpec> FailConditions; float Timeout=10; bool bContinueOnFailure=false; }`
  - `USTRUCT FAVBotStepResult { int32 StepIndex; FString StepName; bool bSuccess; float DurationSeconds; FString Message; }`
  - `USTRUCT FAVBotRunResult { FString SequenceName; bool bSuccess; bool bFinished; float TotalSeconds; TArray<FAVBotStepResult> Steps; FString FailureReason; FString ToJsonString() const; }`
- `Bot/AVBotSequence.h`: `UAVBotSequence : UPrimaryDataAsset { FString SequenceName; FString Description; TSoftObjectPtr<UWorld> Map; TArray<FAVBotStep> Steps; float GlobalTimeout=120; }`
- `Bot/AVBotRunnerSubsystem.h`: `UAVBotRunnerSubsystem : UTickableWorldSubsystem`.

**Provee**
```cpp
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnBotSequenceFinished, const FAVBotRunResult&, Result);
UFUNCTION(BlueprintCallable) bool StartSequence(UAVBotSequence* Sequence, APlayerController* PlayerController = nullptr);  // nullptr = primer jugador local
UFUNCTION(BlueprintCallable) void StopSequence(bool bMarkFailed = true);
UFUNCTION(BlueprintPure) bool IsRunning() const;
UFUNCTION(BlueprintPure) FAVBotRunResult GetCurrentResult() const;
UFUNCTION(BlueprintPure) FAVBotRunResult GetLastResult() const;
UPROPERTY(BlueprintAssignable) FAVOnBotSequenceFinished OnSequenceFinished;
```
**Reglas**: el bot SOLO inyecta entradas (`UEnhancedInputLocalPlayerSubsystem` via `IEnhancedInputSubsystemInterface::InjectInputForAction(const UInputAction*, FInputActionValue, const TArray<UInputModifier*>&, const TArray<UInputTrigger*>&)`
o `StartContinuousInputInjectionForAction`/`StopContinuousInputInjectionForAction`) sobre las acciones de `UAVInputConfig::Resolve(...)`;
NO llama funciones internas para actuar. Para LEER condiciones puede usar: `AAVCharacter`, `IAVVehicleOccupantInterface`, `IAVVehicleInterface::GetTelemetry`, `IAVRagdollInterface`.
DriveRoute: steering proporcional al angulo al waypoint, throttle/brake por velocidad objetivo (`Value` km/h). Resultados a `LogAVBot` y a
`Saved/AVBot/<SequenceName>_<YYYYMMDD_HHMMSS>.json`. Tambien sequencias creadas en codigo (`NewObject<UAVBotSequence>`) para P18/P19.

---

### P18 - Servidor de comandos y consola de trucos (AVTesting/DevTools)

**Crea**
- `DevTools/AVDevToolsSettings.h`: `UAVDevToolsSettings : UDeveloperSettings` (config=Game, defaultconfig) `{ bool bEnableCommandServer=true; int32 CommandServerPort=30080; bool bStartInPIE=true; TMap<FName, TSoftClassPtr<APawn>> VehicleClasses; TMap<FName, TSoftObjectPtr<UAVBotSequence>> BotSequences; TMap<FName, TSoftObjectPtr<UWorld>> MapAliases; FString ScreenshotDirectory=TEXT("AVScreenshots"); static const UAVDevToolsSettings* Get(); }`
  Defaults de `MapAliases`: `drivetrack -> /Game/AV/TestMaps/L_AV_DriveTrack`, `fallfield -> /Game/AV/TestMaps/L_AV_FallField`, `destruction -> /Game/AV/TestMaps/L_AV_DestructionZone`, `animroom -> /Game/AV/TestMaps/L_AV_AnimRoom`.
  Default de `VehicleClasses`: `testcar -> /Game/AV/Vehicles/TestCar/BP_AV_TestCar.BP_AV_TestCar_C`.
- `DevTools/AVCommandServerSubsystem.h`: `UAVCommandServerSubsystem : UGameInstanceSubsystem` (+ `FTickableGameObject` si necesita tick para jobs).
- `DevTools/AVCheatManagerExtension.h`: `UAVCheatManagerExtension : UCheatManagerExtension`.

**Provee**
```cpp
using FAVCommandResponder = TFunction<void(TSharedRef<FJsonObject> Result)>;
using FAVCommandHandler = TFunction<void(const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)>;
void RegisterCommand(FName Name, FAVCommandHandler Handler, const FString& Help);   // extensible (P19 puede registrar "run_tests")
bool IsServerRunning() const;
int32 GetPort() const;
// UAVCheatManagerExtension (UFUNCTION(Exec)):
AVSpawnVehicle(FName VehicleId), AVTeleport(float X, float Y, float Z), AVSetTime(float Hours), AVSetWeather(FName Weather),
AVRagdoll(), AVGetUp(), AVImpact(float Impulse), AVRepairVehicle(), AVExplodeVehicle(), AVGod(), AVRunBot(FName SequenceId),
AVStopBot(), AVStats(), AVResetBreakables(), AVToggleAssist(FName Assist)
```
**Protocolo** (HTTPServer `FHttpServerModule::Get().GetHttpRouter(Port, true)`, `IHttpRouter::BindRoute`, `StartAllListeners()`;
bind 127.0.0.1 por ini ya configurado; ademas rechazar requests cuyo peer no sea loopback si la API lo permite):
`POST /command` body `{"id":"opcional","cmd":"<nombre>","args":{...}}` -> `{"id":...,"ok":true,"result":{...}}` o `{"id":...,"ok":false,"error":"..."}`.
`GET /status` (version, mapa, fps), `GET /commands` (lista + ayuda). Comandos: `ping, status, list_commands, load_map{map|alias}, teleport{x,y,z,yaw?},
spawn_vehicle{id,x?,y?,z?,yaw?,enter?}, set_time{hours}, set_weather{weather}, run_bot{sequence} -> {job}, job_status{job}, stop_bot, screenshot{name?,width?,height?} -> {path},
stats -> {fps, frame_ms, game_ms, render_ms, memory_used_mb, memory_available_mb, actors, vehicles, active_ragdolls, active_pieces}, exec{command}, ragdoll{state}, repair_vehicle, reset_breakables`.
Los handlers corren en game thread; operaciones largas (map load, bot) devuelven `job` y se consultan con `job_status`.
Todo el codigo HTTP/sockets bajo `#if AV_WITH_DEV_TOOLS`; subsistema `ShouldCreateSubsystem` false en Shipping y si `!bEnableCommandServer`.
Cheats: registrar `UCheatManager::RegisterForOnCheatManagerCreated` y `CheatManager->AddCheatManagerExtension(NewObject<UAVCheatManagerExtension>(CheatManager))`;
en PIE/standalone no-shipping habilitar cheats para el jugador local si hace falta (`APlayerController::EnableCheats`). No tocar el modulo `AmericanVice`.
"Preferi Remote Control si alcanza": el plugin RemoteControl queda habilitado para uso manual del editor, pero los comandos de juego
(mapa, bot, captura, stats) los sirve este servidor propio (Remote Control no cubre bots/jobs ni builds de juego sin config extra).
**Usa**: P17 `UAVBotRunnerSubsystem::StartSequence/StopSequence/IsRunning/GetCurrentResult/GetLastResult`, `FAVBotRunResult::ToJsonString`;
P03 `AAVVehicleBase::ResetVehicleTo`, `GetDamageComponent()`; P08 `RepairAll`, `Explode`; P03 `GetAssists()->SetAssistEnabled`;
P05/P07 via `IAVRagdollInterface`; P06 `UAVHealthComponent::SetInvulnerable`; P09 `UAVBreakableSubsystem::ResetAllBreakables/GetActivePieceCount`;
P05 `UAVRagdollBudgetSubsystem::GetActiveFullRagdolls`; AVCore `UAVEnvironmentSubsystem::SetTimeOfDayHours/SetWeather`; P13 `IAVVehicleOccupantInterface` y
`UAVVehicleInteractionComponent::RequestEnterVehicle` (spawn_vehicle con enter=true).

---

### P19 - Pruebas automaticas y mapas de prueba (AVTesting/Tests, Tools/Unreal/TestMaps)

**Crea**
- `Tests/AVPerfRecorder.h`: `struct AVTESTING_API FAVPerfSample { FString TestName; float AvgFps; float MinFps; float AvgFrameMs; float MaxFrameMs; float AvgGameThreadMs; float MemoryUsedMB; float DurationSeconds; }` y
  `class AVTESTING_API FAVPerfRecorder { void Start(UWorld* World, const FString& TestName); void Tick(float DeltaSeconds); FAVPerfSample Stop(); static void WriteReport(const FAVPerfSample& Sample); }`
  (escribe `Saved/AVTests/Perf/<TestName>_<fecha>.json` y agrega una fila a `Saved/AVTests/Perf/history.csv`).
- `Tests/AVTestGameMode.h`: `AAVTestGameMode : AGameModeBase` (DefaultPawnClass = `AAVCharacter`).
- `Tests/AVFunctionalTestBase.h`: `AAVFunctionalTestBase : AFunctionalTest` (perf en `PrepareTest/StartTest/FinishTest`, helpers `AAVVehicleBase* SpawnTestVehicle(const FTransform&)` usando `UAVDevToolsSettings::VehicleClasses["testcar"]` o `AAVVehicleBase` puro, `AAVCharacter* SpawnTestCharacter(const FTransform&)`).
- Functional tests (`Tests/AVFT_*.h`): `AAVFT_VehicleBraking { float StartSpeedKmh=100; float MaxBrakingDistanceMeters=45; }`, `AAVFT_VehicleCornering { float RadiusMeters=40; float SpeedKmh=60; float MaxRollDeg=35; }`,
  `AAVFT_RagdollRecovery { float RecoveryTimeout=10; }`, `AAVFT_LocomotionSpeed`, `AAVFT_VehicleEnterExit { float Timeout=15; }`.
- Automation Specs (`Private/Tests/Specs/*.cpp`, `#if WITH_DEV_AUTOMATION_TESTS`, nombres `AmericanVice.<Area>.<Prueba>`):
  AVCore (zonas de hueso, zona de vehiculo, input default), y specs que levanten mundo de prueba para vehiculo/ragdoll/animacion si es viable.
- `Tools/Unreal/TestMaps/`: `README.md`, `create_test_maps.py` (crea con `/Engine/BasicShapes/*` y `EditorLevelLibrary/LevelEditorSubsystem`:
  `/Game/AV/TestMaps/L_AV_DriveTrack` (recta 1 km para frenado, curva radio 40 m, rampas, superficies con PhysicalMaterials
  `/Game/AV/TestMaps/Materials/PM_AV_Asphalt|Dirt|Grass|Wet`), `L_AV_FallField` (plataformas a 2/5/10 m, escaleras, rampa de atropello),
  `L_AV_DestructionZone` (lineas de postes/cajas `AAVBreakableSimpleActor` y muros), `L_AV_AnimRoom` (obstaculos de traversal a alturas
  de la definicion de P12, pendientes, escalones para IK), con GameMode override `AAVTestGameMode` y actores de functional test colocados),
  `create_test_content.py` (opcional: `BP_AV_TestCar` hijo de `AAVVehicleBase` y `DA_AV_TestCar` si existe `/Game/AV/Vehicles/TestCar/SK_AV_TestCar`).
**Usa**: P03 `AAVVehicleBase::SetRawDriverInput`, `GetTelemetry`, `ResetVehicleTo`; P02 `IsUpsideDown`; P05 `IAVRagdollInterface::StartFullRagdoll/GetRagdollState`;
P07 `UAVRagdollRecoveryComponent::IsRecovering`, `OnRecoveryFinished`; P10 `UAVCharacterAnimInstance::GetLocomotionData()`, `AAVCharacter`;
P13 `UAVVehicleInteractionComponent::RequestEnterVehicle/RequestExitVehicle`, `GetVehicleState`; P17 `UAVBotRunnerSubsystem` (opcional); P18 `UAVDevToolsSettings`.
Si falta el contenido (vehiculo/mapa), la prueba se marca como omitida con mensaje claro, no como fallo de codigo.

---------------------------------------------------------------------------------------------------

## 7. Convenciones de contenido

- `/Game/AV/Vehicles/<Nombre>/` (BP_AV_<Nombre>, DA_AV_<Nombre>, SK_AV_<Nombre>), `/Game/AV/Animations/<Category>/`, `/Game/AV/Animations/PoseSearch/`,
  `/Game/AV/Animations/Retarget/`, `/Game/AV/TestMaps/`, `/Game/AV/Data/` (DataAssets de tuning), `/Game/Data/DT_AnimCatalog`.
- PrimaryAssetTypes: `AVVehicle` (`UAVVehicleDefinition`), `AVBotSequence` (`UAVBotSequence`). (Registro en AssetManager settings: pedido al arquitecto si hace falta).
- El AnimBP del personaje y los BP de vehiculos se crean en el editor por el usuario; el C++ expone todo lo necesario.

## 8. Checklist de entrega de cada implementador

1. Solo archivos en tus rutas. 2. Firmas "Provee" exactas. 3. Includes verificados contra headers de UE 5.8.
4. `*_API` en clases publicas. 5. Replicacion declarada y `GetLifetimeReplicatedProps` implementado. 6. Defaults sin assets.
7. Reporte final: archivos creados, APIs del motor usadas (header), dudas, y "Pedidos al arquitecto" (deps/ini) si los hay.

---------------------------------------------------------------------------------------------------

## 9. Estado de integracion (2026-12-05)

**Compilacion**: `AmericanViceEditor Win64 Development` compila sin errores ni warnings (UE 5.8, MSVC 14.44), con los 6 modulos AV
y los 18 paquetes incluidos (ninguno excluido). Build.cs/Target.cs sin cambios: ningun implementador reporto dependencias faltantes
y no aparecieron errores de link.
Nota: todos los archivos estan sin commitear, asi que UBT (Adaptive Unity) los compilo fuera de unity. Los helpers locales estan en
namespaces con nombre por archivo; igual conviene una compilacion completa despues del primer commit para confirmar el modo unity.

**Correcciones del integrador** (cambios minimos, sin tocar firmas de contrato):
- P11 `Camera/AVCameraContextVolume.cpp`: variable local `Brush` ocultaba `AVolume::Brush` (C4458 = error) -> `BrushComp`.
- P13 `VehicleInteraction/AVVehicleInteractionComponent.cpp` (`ResolveExitLocation`): `GetDoorEntryWorldTransform(...)` se pasaba como FVector -> `.GetLocation()`.
- P18 `DevTools/AVCommandServerSubsystem.cpp`: faltaba `#include "GameFramework/CheatManager.h"` (TSubclassOf<UCheatManager> incompleto).
- Pendientes de integracion pedidos en los reportes, aplicados:
  - P05 -> P10: `AAVCharacter` pone `GetMesh()->bEnablePhysicsOnDedicatedServer = true` (ragdoll en servidor dedicado).
  - P09 -> P03: `AAVVehicleBase` activa `SetGenerateOverlapEvents(true)` en la malla (rompibles por overlap).
  - P04 -> P03: `AAVVehicleBase::ResetVehicleTo` llama `NetComponent->RequestImmediateNetUpdate()`.
  - (Ya estaban: P04 `IsNetRelevantFor` delegado y `SetServerInputBlocked`; P02/P01/P03/P04/P08 `Initialize*` en BeginPlay.)
- P19 `Tests/AVTestHelpers.cpp`: `SpawnTestVehicle` no spawnea una clase de vehiculo sin malla (Chaos dispara un ensure que
  hacia fallar la prueba); ahora la prueba queda OMITIDA con el motivo, como pide el contrato.

**Revision rapida**: todas las clases con `UPROPERTY(Replicated*)` implementan `GetLifetimeReplicatedProps` y registran cada propiedad;
no hay miembros puntero a UObject sin `UPROPERTY` en headers publicos; sin warnings del compilador.

**Pruebas automaticas** (`UnrealEditor-Cmd ... -ExecCmds="Automation RunTests AmericanVice; Quit" -unattended -nullrhi`):
29/29 Success, exit code 0. `AmericanVice.Core.*` (16), `AmericanVice.Tests.*` (7), `AmericanVice.Animation.GaitClassification` (3),
`AmericanVice.World.Character` y `AmericanVice.World.Ragdoll` (pasan con defaults de codigo, sin assets),
`AmericanVice.World.Vehicle` OMITIDA (no existe `BP_AV_TestCar`; el fallback `AAVVehicleBase` no tiene malla).
Los functional tests `AVFT_*` necesitan los mapas `L_AV_*` (se crean con `Tools/Unreal/TestMaps/create_test_maps.py` en el editor).
En el arranque aparecen 14 lineas `LogAutomationTest: Error: Condition failed` antes de inicializar el motor (frame 0, sin pruebas
corriendo); no afectan el resultado y no se identifico su origen (no hay log de modulos AV asociado).

**Pendiente (requiere editor/contenido, ver reportes de cada paquete)**:
- Importar `Art/Export/Vehicles/SK_AV_TestCar.fbx` y correr `create_test_content.py` -> `BP_AV_TestCar` (habilita la prueba de vehiculo,
  `spawn_vehicle testcar` y los AVFT de vehiculo). Correr `create_test_maps.py`.
- DataAssets `DA_AV_*` (neumaticos, dinamica, red, danio, rompibles, ragdoll, reacciones, recuperacion, locomocion, IK, camara, traversal,
  entrada a vehiculos) y montajes; hoy todo corre con defaults de codigo (Warning una vez).
- AnimBP del personaje derivado de `UAVCharacterAnimInstance` (Pose History, Motion Matching, Pose Snapshot, slots FullBody/UpperBody/Additive, IK).
- Registrar PrimaryAssetTypes `AVVehicle` y `AVBotSequence` en AssetManager settings.
- P14/P15: activar `retarget.enabled` en `Tools/Unreal/Import/av_import_config.json` (el esqueleto base no tiene los ejes del Mannequin).
- Decisiones de arquitecto abiertas: Physics Prediction (Resimulation) para vehiculos, `net.IsPushModelEnabled=1`, destruir el personaje en Logout si manejaba.
- Pruebas en PIE con servidor dedicado + 2-3 clientes (vehiculos, ragdoll, entrada/salida, rompibles) y ajuste de tuning.
