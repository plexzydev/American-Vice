// American Vice - tipos de la camara en tercera persona por encima del hombro (P11).

#pragma once

#include "CoreMinimal.h"
#include "AVCameraTypes.generated.h"

/** Contexto de camara (perfil activo). Agregar valores SOLO al final. */
UENUM(BlueprintType)
enum class EAVCameraContext : uint8
{
	Street,
	Interior,
	Vehicle,
	Aiming,
	Ragdoll
};

/** Hombro sobre el que se ubica la camara. */
UENUM(BlueprintType)
enum class EAVCameraShoulder : uint8
{
	Right,
	Left
};

/** Perfil de camara para un contexto. Todos los campos se mezclan al cambiar de contexto. */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVCameraProfile
{
	GENERATED_BODY()

	/** Distancia de la camara detras del pivote (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "0"))
	float ArmLength = 300.f;

	/** Offset del hombro en espacio de la vista (X adelante, Y>0 hombro derecho; se espeja con Left; Z arriba). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FVector ShoulderOffset = FVector(0.0, 45.0, 60.0);

	/** Offset del pivote en mundo desde el origen del contexto (actor, vehiculo o pelvis). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FVector PivotOffset = FVector(0.0, 0.0, 50.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "5", ClampMax = "170"))
	float FieldOfView = 80.f;

	/** Tiempo de mezcla al ENTRAR a este contexto (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "0"))
	float BlendTime = 0.35f;

	/** Retraso de posicion del pivote (velocidad de interpolacion; 0 = sin lag). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "0"))
	float LocationLagSpeed = 12.f;

	/** Distancia maxima que el pivote puede quedar atras por el lag (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "0"))
	float MaxLagDistance = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "-89", ClampMax = "89"))
	float PitchMin = -70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "-89", ClampMax = "89"))
	float PitchMax = 60.f;

	/** Vehiculo: sin input de mirar, el yaw vuelve detras del rumbo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|AutoAlign")
	bool bAutoAlignBehindTarget = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|AutoAlign", meta = (ClampMin = "0"))
	float AutoAlignDelay = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|AutoAlign", meta = (ClampMin = "0"))
	float AutoAlignSpeed = 3.f;

	/** Velocidad minima del vehiculo para auto-alinear (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|AutoAlign", meta = (ClampMin = "0"))
	float AutoAlignMinSpeedKmh = 10.f;

	/** Brazo extra a SpeedForMaxBonusKmh (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Speed", meta = (ClampMin = "0"))
	float SpeedArmLengthBonus = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Speed", meta = (ClampMin = "1"))
	float SpeedForMaxBonusKmh = 120.f;

	/** FOV extra a SpeedForMaxBonusKmh (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Speed", meta = (ClampMin = "0"))
	float SpeedFieldOfViewBonus = 0.f;

	/** Mezcla de perfiles (ease ya aplicado por el llamador). LocationLagSpeed se mezcla en el dominio del tiempo (1/vel). */
	static FAVCameraProfile Blend(const FAVCameraProfile& A, const FAVCameraProfile& B, float Alpha);
};
