// American Vice - datos de IK que produce UAVCharacterIKComponent (P11) y consumen el AnimBP (P10), las capas y Control Rig.

#pragma once

#include "CoreMinimal.h"
#include "AVIKTypes.generated.h"

/**
 * Resultado de IK de un frame (game thread). P10 lo copia en NativeUpdateAnimation; las capas (P11) tambien.
 * Convenciones:
 *  - Pelvis: PelvisOffsetZ (cm, <= 0) se suma a la pelvis en espacio mundo antes del IK de pies.
 *  - Pies: LeftFootOffset/RightFootOffset son traslaciones en mundo para el efector del pie YA compensadas
 *    por PelvisOffsetZ (efector = pie animado + offset). Rotaciones en mundo (sumar a la rotacion del pie).
 *  - Manos: objetivos en espacio mundo.
 *  - Mirada: punto en mundo ya limitado por los angulos del config.
 */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVIKAnimData
{
	GENERATED_BODY()

	// ---- Pies / pelvis ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	FVector LeftFootOffset = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	FVector RightFootOffset = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	FRotator LeftFootRotation = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	FRotator RightFootRotation = FRotator::ZeroRotator;

	/** Desplazamiento vertical de la pelvis (cm, negativo = baja). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	float PelvisOffsetZ = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	float LeftFootAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	float RightFootAlpha = 0.f;

	// ---- Mirada ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|LookAt")
	FVector LookAtLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|LookAt")
	float LookAtAlpha = 0.f;

	// ---- Manos ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Hands")
	FTransform LeftHandTarget = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Hands")
	FTransform RightHandTarget = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Hands")
	float LeftHandAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Hands")
	float RightHandAlpha = 0.f;

	// ---- Apuntado (relativo al actor, grados) ----

	/** Yaw de apuntado relativo al actor [-180..180]. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Aim")
	float AimYaw = 0.f;

	/** Pitch de apuntado [-90..90]. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Aim")
	float AimPitch = 0.f;

	// ---- Extras (P11) ----

	/** true si el IK de pies esta calculando este frame (a pie, en piso, cerca de camara). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK|Feet")
	bool bFootIKActive = false;

	/** true si el componente esta activo (visible y cerca de la camara local). Si es false todo esta en reposo. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK")
	bool bIKRelevant = false;
};
