// American Vice - tipos de locomocion compartidos (P10). Los leen el AnimBP, las capas (P11) y las pruebas (P19).

#pragma once

#include "CoreMinimal.h"
#include "AVCoreTypes.h"
#include "AVLocomotionTypes.generated.h"

/** Clave de base de datos de Motion Matching segun el estado del personaje. Agregar SOLO al final. */
UENUM(BlueprintType)
enum class EAVLocomotionDatabaseKey : uint8
{
	Standing,
	Crouching,
	Sprinting,
	Aiming,
	Wounded,
	InAir
};

/**
 * Variables de locomocion que calcula UAVCharacterAnimInstance (en el hilo de animacion) para el AnimBP.
 * Todo es solo lectura desde Blueprint.
 */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVLocomotionAnimData
{
	GENERATED_BODY()

	/** Velocidad mundo (cm/s). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	FVector Velocity = FVector::ZeroVector;

	/** Aceleracion de entrada mundo (en proxies simulados la replicada o derivada de la velocidad). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	FVector Acceleration = FVector::ZeroVector;

	/** Velocidad horizontal (cm/s). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float Speed2D = 0.f;

	/** Angulo de la velocidad relativo al frente del actor [-180..180], positivo = derecha. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float Direction = 0.f;

	/** Inclinacion lateral al girar (grados, positivo = derecha). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float LeanAngle = 0.f;

	/** Yaw de apuntado relativo al actor [-180..180]. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float AimYaw = 0.f;

	/** Pitch de apuntado [-90..90]. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float AimPitch = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsMoving = false;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bHasAcceleration = false;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsInAir = false;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsCrouching = false;

	/** Sprint efectivo (intencion + condiciones). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsSprinting = false;

	/** Apuntado efectivo (intencion + condiciones). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsAiming = false;

	/** Paso derivado de la velocidad y los umbrales de UAVLocomotionConfig. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	EAVGait Gait = EAVGait::Walk;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	EAVStance Stance = EAVStance::Standing;

	/** 0 sano .. 1 casi muerto (UAVHealthComponent, P06). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float WoundedAmount = 0.f;

	// ---- Vehiculo (P13) ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|Vehicle")
	EAVCharacterVehicleState VehicleState = EAVCharacterVehicleState::None;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Vehicle")
	bool bIsInVehicle = false;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Vehicle")
	EAVSeatRole SeatRole = EAVSeatRole::Driver;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Vehicle")
	EAVVehicleClass VehicleClass = EAVVehicleClass::Compact;

	/** Volante normalizado [-1..1] (solo conductor). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Vehicle")
	float VehicleSteering = 0.f;

	// ---- Ragdoll / recuperacion (P05 / P07) ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|Ragdoll")
	EAVRagdollState RagdollState = EAVRagdollState::Normal;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Ragdoll")
	float RagdollBlendWeight = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Ragdoll")
	bool bIsRecovering = false;

	// ---- Traversal (P12) ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|Traversal")
	bool bIsTraversing = false;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Traversal")
	EAVTraversalType TraversalType = EAVTraversalType::None;

	/** Distancia al piso (cm). 0 apoyado; en el aire, trace acotado (UAVLocomotionConfig::GroundTraceDistance si no hay piso). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float GroundDistance = 0.f;

	// ---- Extras (P10) ----

	/** Velocidad vertical (cm/s, positivo = sube). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float VerticalSpeed = 0.f;

	/** Velocidad de giro del actor (grados/s). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	float YawRate = 0.f;

	/** Clave de base de datos de Motion Matching elegida este frame. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|MotionMatching")
	EAVLocomotionDatabaseKey DatabaseKey = EAVLocomotionDatabaseKey::Standing;
};
