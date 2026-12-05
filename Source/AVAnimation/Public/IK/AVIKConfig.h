// American Vice - tuning del IK del personaje (P11): pies sobre terreno, pelvis, mirada y manos.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "AVIKConfig.generated.h"

UCLASS(BlueprintType)
class AVANIMATION_API UAVIKConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Devuelve Override o, si es nulo, el CDO (defaults de codigo). Nunca nullptr. */
	static const UAVIKConfig* Resolve(const UAVIKConfig* Override);

	// ---- Huesos ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName LeftFootBone = TEXT("foot_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName RightFootBone = TEXT("foot_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName PelvisBone = TEXT("pelvis");

	/** Origen de la mirada (si no existe se usa GetPawnViewLocation). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName HeadBone = TEXT("head");

	// ---- Pies ----

	/** Altura sobre la base de la capsula desde donde arranca el trace (cm). Tambien limita cuanto puede subir un pie. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float FootTraceUp = 50.f;

	/** Distancia bajo la base de la capsula que cubre el trace (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float FootTraceDown = 75.f;

	/** Cuanto puede bajar la pelvis como maximo (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float MaxPelvisOffset = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float FootInterpSpeed = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float PelvisInterpSpeed = 10.f;

	/** Velocidad de mezcla de los alpha de pies (entrar/salir del IK). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float FootAlphaInterpSpeed = 10.f;

	/** Inclinacion maxima del pie respecto al piso (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0", ClampMax = "80"))
	float MaxFootTiltDeg = 30.f;

	/** Sobre esta velocidad horizontal (cm/s) el IK de pies se apaga (correr no lo necesita). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float FootIKMaxSpeed = 300.f;

	/** Intervalo minimo entre traces de pies (s). 0 = cada tick. Los valores se suavizan igual cada tick. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet", meta = (ClampMin = "0"))
	float TraceInterval = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet")
	bool bTraceComplex = false;

	/** Curva opcional de la animacion (0..1) que pondera el pie izquierdo (ej. 0 en el aire del paso). None = sin curva. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet")
	FName LeftFootIKCurveName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feet")
	FName RightFootIKCurveName = NAME_None;

	// ---- Mirada ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0", ClampMax = "180"))
	float LookAtMaxYaw = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0", ClampMax = "90"))
	float LookAtMaxPitch = 40.f;

	/** Angulo extra fuera del limite de yaw en el que la mirada se desvanece (objetivo detras). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "1"))
	float LookAtFadeOutAngle = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0"))
	float LookAtInterpSpeed = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0"))
	float LookAtMaxDistance = 1500.f;

	// ---- Manos ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands", meta = (ClampMin = "0"))
	float HandAlphaInterpSpeed = 10.f;

	/** Conductor: manos al volante desde IAVVehicleInterface::GetDriverHandIKTargets si no hay objetivo explicito. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	bool bAutoDriverHandIK = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands", meta = (ClampMin = "0", ClampMax = "1"))
	float DriverHandIKAlpha = 1.f;

	// ---- Rendimiento ----

	/** Mas lejos que esto de la camara local el IK se apaga (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Performance", meta = (ClampMin = "0"))
	float MaxIKDistanceFromCamera = 3000.f;

	/** Tick del componente cuando esta inactivo (lejos/no visible), solo para detectar cuando reactivarse (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Performance", meta = (ClampMin = "0.02"))
	float InactiveTickInterval = 0.25f;

	/** Tolerancia de WasRecentlyRendered (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Performance", meta = (ClampMin = "0"))
	float RenderedTolerance = 0.5f;

	/** En servidor dedicado no se calcula IK (es cosmetico). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Performance")
	bool bDisableOnDedicatedServer = true;
};
