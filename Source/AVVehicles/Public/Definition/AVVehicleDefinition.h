// American Vice - definicion de vehiculo (P03): TODO el tuning de un vehiculo en un PrimaryDataAsset (tipo "AVVehicle").
// AAVVehicleBase la copia a Chaos antes de crear el estado fisico y reparte las sub-definiciones a P01/P02/P04/P08.
// Los defaults del constructor describen un compacto de 4 ruedas con huesos wheel_fl/fr/rl/rr, 2 asientos y 2 puertas,
// asi el juego funciona sin assets. ApplyClassPreset() (boton en el editor) rellena valores base por clase.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "AVCoreTypes.h"
#include "AVVehicleTypes.h"
#include "Assists/AVVehicleAssistTypes.h"
#include "AVVehicleDefinition.generated.h"

class UAVVehicleWheel;
class UAVTireDefinition;
class UAVVehicleDynamicsDefinition;
class UAVVehicleNetDefinition;
class UAVVehicleDamageDefinition;

/** Rueda del vehiculo (se traduce a FChaosWheelSetup). */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVWheelDefinition
{
	GENERATED_BODY()

	/** Hueso de la rueda en la malla. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	FName BoneName = NAME_None;

	/** Clase de rueda (P01). Nulo = UAVVehicleWheelFront / UAVVehicleWheelRear segun bFront. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	TSubclassOf<UAVVehicleWheel> WheelClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	FVector AdditionalOffset = FVector::ZeroVector;

	/** Rueda delantera (dirige). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	bool bFront = true;
};

UCLASS(BlueprintType)
class AVVEHICLES_API UAVVehicleDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UAVVehicleDefinition();

	/** Tipo de PrimaryAsset de las definiciones de vehiculo. */
	static const FPrimaryAssetType PrimaryAssetType;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** Definicion transitoria construida en codigo (defaults del constructor). Nunca nula. Solo game thread. */
	static UAVVehicleDefinition* GetCodeDefault();

	/** Rellena masa, motor, caja, direccion, ruedas, asientos y asistencias con valores base de VehicleClass. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "AV|Vehicle")
	void ApplyClassPreset();

	/** Igual que ApplyClassPreset pero para una clase dada (tambien cambia VehicleClass). */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void ApplyPresetForClass(EAVVehicleClass InClass);

	// ---- Identidad ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identity")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identity")
	EAVVehicleClass VehicleClass = EAVVehicleClass::Compact;

	// ---- Chasis ----
	/** Masa del chasis (kg). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "10.0"))
	float Mass = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "0.0"))
	float DragCoefficient = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "0.0"))
	float DownforceCoefficient = 0.1f;

	/** Ancho y alto del chasis (cm) para el area de arrastre de Chaos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "1.0"))
	float ChassisWidth = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "1.0"))
	float ChassisHeight = 140.f;

	/** Escala de inercia (adelante, derecha, arriba). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector InertiaTensorScale = FVector(1.f, 1.f, 1.f);

	/** Velocidad maxima (limitador por acelerador en las asistencias). <= 0 sin limite. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis", meta = (ClampMin = "0.0"))
	float MaxSpeedKmh = 180.f;

	/** Freno/reversa estilo arcade de Chaos (mantener freno detenido = marcha atras). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	bool bReverseAsBrake = true;

	// ---- Mecanica (structs de Chaos) ----
	UPROPERTY(EditAnywhere, Category = "Mechanical")
	FVehicleEngineConfig EngineSetup;

	UPROPERTY(EditAnywhere, Category = "Mechanical")
	FVehicleTransmissionConfig TransmissionSetup;

	UPROPERTY(EditAnywhere, Category = "Mechanical")
	FVehicleSteeringConfig SteeringSetup;

	UPROPERTY(EditAnywhere, Category = "Mechanical")
	FVehicleDifferentialConfig DifferentialSetup;

	// ---- Ruedas ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	TArray<FAVWheelDefinition> Wheels;

	// ---- Sub-definiciones de otros paquetes (nulo = defaults/settings de cada sistema) ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Systems")
	TObjectPtr<UAVTireDefinition> TireDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Systems")
	TObjectPtr<UAVVehicleDynamicsDefinition> DynamicsDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Systems")
	TObjectPtr<UAVVehicleNetDefinition> NetDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Systems")
	TObjectPtr<UAVVehicleDamageDefinition> DamageDefinition;

	// ---- Asistencias ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists")
	FAVVehicleAssistConfig Assists;

	/** Mantener erguido (motos / vehiculos inestables) con TargetRotationControl de Chaos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists")
	bool bUprightAssist = false;

	/** Rigidez de la ayuda para mantenerse erguido. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists", meta = (EditCondition = "bUprightAssist", ClampMin = "0.0"))
	float UprightStiffness = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists", meta = (EditCondition = "bUprightAssist", ClampMin = "0.0"))
	float UprightDamping = 2.f;

	/** Aceleracion angular maxima de la ayuda (rad/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists", meta = (EditCondition = "bUprightAssist", ClampMin = "0.0"))
	float UprightMaxAccel = 20.f;

	/** Inclinacion en curva por direccion (rad por unidad de direccion; motos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists", meta = (EditCondition = "bUprightAssist"))
	float UprightLeanFromSteering = 0.f;

	/** Inclinacion maxima en curva (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists", meta = (EditCondition = "bUprightAssist", ClampMin = "0.0", ClampMax = "80.0"))
	float UprightMaxLeanDeg = 35.f;

	// ---- Asientos y puertas ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seats")
	TArray<FAVSeatDefinition> Seats;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Doors")
	TArray<FAVDoorDefinition> Doors;

	/** Velocidad de apertura/cierre de puertas (grados/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Doors", meta = (ClampMin = "1.0"))
	float DoorOpenSpeedDegPerSec = 180.f;

	/** Eje LOCAL del hueso de puerta alrededor del que se abre. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Doors")
	FVector DoorHingeLocalAxis = FVector(0.f, 0.f, 1.f);

	// ---- Volante / IK ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering Wheel")
	FName SteeringWheelBone = TEXT("steering_wheel");

	/** Transform de la mano izquierda relativo al hueso del volante. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering Wheel")
	FTransform LeftHandOnWheel;

	/** Transform de la mano derecha relativo al hueso del volante. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering Wheel")
	FTransform RightHandOnWheel;

	/** Giro visual del volante con direccion a fondo (grados). 0 = sin giro procedural. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering Wheel", meta = (ClampMin = "0.0", UIMax = "900.0"))
	float SteeringWheelMaxAngleDeg = 270.f;

	/** Eje LOCAL del hueso del volante alrededor del que gira. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering Wheel")
	FVector SteeringWheelLocalAxis = FVector(1.f, 0.f, 0.f);

	// ---- Camara (fallback propia y override por vehiculo para P11 si > 0) ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float CameraArmLength = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	FVector CameraOffset = FVector(0.f, 0.f, 150.f);

protected:
	/** Rellena ruedas/asientos/puertas por defecto de un auto de 4 ruedas y 2 plazas. */
	void SetupDefaultCarLayout(int32 NumSeats);

	/** Rellena una moto (2 ruedas, 1 asiento sin puerta). */
	void SetupDefaultMotorcycleLayout();

	/** Curva de torque normalizada simple (pico a PeakRPM). */
	void SetupTorqueCurve(float PeakRPM, float LowTorqueNorm, float HighTorqueNorm);

	void SetupGears(const TArray<float>& ForwardRatios, float ReverseRatio, float FinalRatio, float ChangeUpRPM, float ChangeDownRPM, float GearChangeTime);
};
