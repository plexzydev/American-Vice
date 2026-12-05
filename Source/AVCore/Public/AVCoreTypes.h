// American Vice - enums compartidos entre paquetes. Propiedad: arquitecto.
// Regla: agregar valores SOLO al final (los enums se serializan en assets y en red).

#pragma once

#include "CoreMinimal.h"
#include "AVCoreTypes.generated.h"

/** Tipo de impacto fisico/danio. */
UENUM(BlueprintType)
enum class EAVImpactType : uint8
{
	None,
	Bullet,
	Melee,
	Explosion,
	VehicleHit,   // atropello o choque de un vehiculo contra algo
	Fall,
	Collision,    // choque generico (vehiculo contra estatico, objeto lanzado)
	Fire
};

/** Calibre de bala. El impulso/danio por calibre vive en DataAssets (P06/P08/P09), no en codigo. */
UENUM(BlueprintType)
enum class EAVCaliber : uint8
{
	None,
	Pistol9mm,
	Pistol45,
	Revolver357,
	SMG9mm,
	Rifle556,
	Rifle762,
	Shotgun12Gauge,
	Sniper50
};

/** Zona del cuerpo de un personaje (para danio y reaccion). */
UENUM(BlueprintType)
enum class EAVBodyZone : uint8
{
	None,
	Head,
	Neck,
	Chest,
	Abdomen,
	Pelvis,
	LeftArm,
	RightArm,
	LeftHand,
	RightHand,
	LeftLeg,
	RightLeg,
	LeftFoot,
	RightFoot
};

/** Cadena de huesos del ragdoll activo (fuerza muscular por cadena). */
UENUM(BlueprintType)
enum class EAVBodyChain : uint8
{
	Legs,
	Torso,
	Arms,
	Head,
	Count UMETA(Hidden)
};

/** Tipo de superficie para el grip de neumaticos. Se mapea desde EPhysicalSurface (UAVTireSettings, P01). */
UENUM(BlueprintType)
enum class EAVSurfaceType : uint8
{
	Default,
	Asphalt,
	Concrete,
	Dirt,
	Gravel,
	Grass,
	Sand,
	Mud,
	Ice,
	Metal,
	Wood
};

/** Clima global (UAVEnvironmentSubsystem). */
UENUM(BlueprintType)
enum class EAVWeather : uint8
{
	Clear,
	Cloudy,
	Fog,
	Rain,
	Storm
};

/** Estado del ragdoll activo (P05). Cada estado tiene un perfil de fuerzas por cadena. */
UENUM(BlueprintType)
enum class EAVRagdollState : uint8
{
	Normal,       // animacion pura (fisica solo para hit reactions parciales)
	HitReaction,  // golpeado: mezcla parcial animacion/fisica
	Falling,      // cayendo: ragdoll completo con auto-proteccion (brazos adelante)
	Unconscious,  // inconsciente: ragdoll completo flojo
	Recovering,   // levantandose (P07 controla)
	Dead          // ragdoll completo sin recuperacion
};

/** Clase de vehiculo (tuning base, animaciones de entrada/salida). */
UENUM(BlueprintType)
enum class EAVVehicleClass : uint8
{
	Compact,
	Sports,
	Muscle,
	SUV,
	Truck,
	Motorcycle
};

/** Zona de danio de un vehiculo (P08). */
UENUM(BlueprintType)
enum class EAVVehicleZone : uint8
{
	Front,
	Rear,
	Left,
	Right,
	Roof,
	Count UMETA(Hidden)
};

/** Rol de un asiento. */
UENUM(BlueprintType)
enum class EAVSeatRole : uint8
{
	Driver,
	Passenger
};

/** Lado del vehiculo para puertas/entradas. */
UENUM(BlueprintType)
enum class EAVVehicleSide : uint8
{
	Left,
	Right
};

/** Estado replicado de una puerta. */
UENUM(BlueprintType)
enum class EAVDoorState : uint8
{
	Closed,
	Opening,
	Open,
	Closing,
	Detached     // la puerta se solto (P08); la entrada sigue siendo posible y sin animacion de abrir
};

/** Estado del personaje respecto a vehiculos (P13, replicado). */
UENUM(BlueprintType)
enum class EAVCharacterVehicleState : uint8
{
	None,
	MovingToDoor,
	OpeningDoor,
	Jacking,       // sacando al conductor
	Entering,
	InVehicle,
	Exiting,
	JumpingOut,    // salto con el vehiculo en movimiento -> ragdoll (P05)
	BeingJacked    // lo estan sacando del vehiculo
};

/** Tipo de accion de traversal (P12). */
UENUM(BlueprintType)
enum class EAVTraversalType : uint8
{
	None,
	Vault,       // saltar valla / obstaculo bajo y delgado
	MantleLow,   // trepar muro bajo
	MantleHigh,  // trepar muro alto
	DropDown     // bajar de un borde
};

/** Paso de locomocion (P10). */
UENUM(BlueprintType)
enum class EAVGait : uint8
{
	Walk,
	Jog,
	Sprint
};

/** Postura (P10). */
UENUM(BlueprintType)
enum class EAVStance : uint8
{
	Standing,
	Crouching
};
