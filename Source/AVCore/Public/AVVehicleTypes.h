// American Vice - tipos compartidos de vehiculos (P01-P04, P08, P13, P17-P19). Propiedad: arquitecto.
// No depende de Chaos Vehicles: lo pueden usar AVAnimation/AVTesting via IAVVehicleInterface.

#pragma once

#include "CoreMinimal.h"
#include "AVCoreTypes.h"
#include "AVVehicleTypes.generated.h"

class APawn;

/** Entrada del conductor (cruda o filtrada por asistencias). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVVehicleInputState
{
	GENERATED_BODY()

	/** [0..1] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	float Throttle = 0.f;

	/** [0..1]. Con el auto detenido actua como reversa (Chaos bUseAutoReverse). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	float Brake = 0.f;

	/** [-1..1], negativo = izquierda. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	float Steering = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	bool bHandbrake = false;

	/** Control en el aire [-1..1] (ayuda en aire, P03). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	float AirPitch = 0.f;

	/** Control en el aire [-1..1] (ayuda en aire, P03). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Input")
	float AirRoll = 0.f;

	void Reset() { *this = FAVVehicleInputState(); }
};

/** Telemetria de lectura (UI, bot P17, pruebas P19, stats P18). La calcula AAVVehicleBase (P03). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVVehicleTelemetry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	float SpeedKmh = 0.f;

	/** Con signo: negativo = marcha atras. */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	float ForwardSpeedKmh = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	float EngineRPM = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	int32 Gear = 0;

	/** Entrada aplicada (tras asistencias). */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	FAVVehicleInputState AppliedInput;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	int32 NumWheels = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	int32 NumWheelsOnGround = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	bool bIsInAir = false;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	bool bIsUpsideDown = false;

	/** Angulo entre velocidad y frente del vehiculo (grados). */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	float DriftAngleDeg = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	bool bAnyWheelSkidding = false;

	/** Salud global normalizada (P08). */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	float HealthNormalized = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Telemetry")
	FRotator Rotation = FRotator::ZeroRotator;
};

/** Definicion de puerta (dato; vive en UAVVehicleDefinition de P03). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVDoorDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	FName DoorName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	EAVVehicleSide Side = EAVVehicleSide::Left;

	/** Hueso de la puerta en la malla (se rota para abrir). NAME_None = sin puerta animada (moto). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	FName DoorBone = NAME_None;

	/** Angulo de apertura en grados (eje Z local del hueso). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	float OpenAngleDeg = 60.f;

	/** Donde se para el personaje para abrir/entrar (local al actor). X adelante, Y derecha. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	FTransform EntryLocalTransform;

	/** Socket opcional de la malla que reemplaza EntryLocalTransform si existe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	FName EntrySocket = NAME_None;

	/** Id de la parte desprendible en P08 (UAVVehicleDamageDefinition). Al soltarse -> EAVDoorState::Detached. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Door")
	FName DetachablePartId = NAME_None;
};

/** Definicion de asiento (dato; vive en UAVVehicleDefinition de P03). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVSeatDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Seat")
	FName SeatName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Seat")
	EAVSeatRole Role = EAVSeatRole::Passenger;

	/** Indice en Doors por donde se entra/sale. INDEX_NONE = sin puerta (moto). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Seat")
	int32 DoorIndex = INDEX_NONE;

	/** Socket de la malla donde se adjunta el personaje sentado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Seat")
	FName SeatSocket = NAME_None;

	/** Offset adicional relativo al socket (o al actor si no hay socket). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Seat")
	FTransform SeatOffset;
};

/** Estado runtime de un asiento (IAVVehicleInterface::GetSeats). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVSeatInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	int32 SeatIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	EAVSeatRole Role = EAVSeatRole::Passenger;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	int32 DoorIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	FName SeatSocket = NAME_None;

	/** Ocupante actual (replicado por el vehiculo). */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	TObjectPtr<APawn> Occupant = nullptr;

	/** Reservado por un personaje que esta entrando (valido en servidor; puede replicarse). */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Seat")
	TObjectPtr<APawn> ReservedBy = nullptr;

	bool IsFree() const { return Occupant == nullptr && ReservedBy == nullptr; }
};

/** Estado runtime de una puerta (IAVVehicleInterface::GetDoors). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVDoorInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Door")
	int32 DoorIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Door")
	EAVVehicleSide Side = EAVVehicleSide::Left;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Door")
	EAVDoorState State = EAVDoorState::Closed;

	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Door")
	bool bLocked = false;

	/** Transform en mundo donde el personaje se para para abrir/entrar. */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle|Door")
	FTransform EntryWorldTransform;
};
