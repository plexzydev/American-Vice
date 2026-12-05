// American Vice - P07 Recuperacion: tuning de levantarse (DataAsset por tipo de personaje).
// Si el componente no tiene Definition se usan los defaults de esta clase (CDO) y se loguea un Warning una vez.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "AlphaBlend.h"
#include "UObject/SoftObjectPtr.h"
#include "AVRagdollRecoveryDefinition.generated.h"

class UAnimMontage;
class UCurveFloat;

UCLASS(BlueprintType)
class AVRAGDOLL_API UAVRagdollRecoveryDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	// ---- Montajes (slot FAVAnimNames::SlotFullBody, sin desplazamiento de root motion) ----

	/** Levantarse desde boca arriba. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages")
	TSoftObjectPtr<UAnimMontage> GetUpFaceUpMontage;

	/** Levantarse desde boca abajo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages")
	TSoftObjectPtr<UAnimMontage> GetUpFaceDownMontage;

	/** Velocidad de reproduccion de los montajes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float MontagePlayRate = 1.f;

	/** Blend-in propio del montaje. 0 = el AnimBP mezcla desde el snapshot con GetRecoveryBlendAlpha. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages", meta = (ClampMin = "0.0"))
	float MontageBlendInTime = 0.f;

	/** Blend-out al cancelar la recuperacion (nuevo ragdoll durante el levantarse). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages", meta = (ClampMin = "0.0"))
	float AbortBlendOutTime = 0.1f;

	/** Duracion de la recuperacion si no hay montaje (solo mezcla snapshot -> locomocion). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages", meta = (ClampMin = "0.0"))
	float NoMontageRecoveryTime = 0.6f;

	/** Margen extra del temporizador de seguridad sobre la duracion del montaje (por si el montaje no avanza, ej. servidor dedicado sin tick de pose). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montages", meta = (ClampMin = "0.0"))
	float SafetyTimeMargin = 0.5f;

	// ---- Tiempos y reposo (solo servidor, recuperacion automatica) ----

	/** Tiempo minimo en ragdoll (Falling) antes de poder levantarse solo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float MinTimeInRagdoll = 1.5f;

	/** Tiempo minimo si esta inconsciente. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float UnconsciousMinTime = 4.f;

	/** Velocidad de la pelvis (cm/s) por debajo de la cual se considera en reposo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float RestSpeedThreshold = 20.f;

	/** Tiempo continuo en reposo para confirmar antes de levantarse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float RestConfirmTime = 0.3f;

	/** Si despues del tiempo minimo no llega al reposo en este tiempo, se levanta igual. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float MaxTimeToRest = 6.f;

	/** Intervalo del chequeo de recuperacion automatica (tick del servidor solo mientras hay ragdoll). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.02"))
	float AutoRecoverCheckInterval = 0.2f;

	/** El servidor inicia la recuperacion solo cuando se cumple el reposo/tiempo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing")
	bool bAutoRecover = true;

	// ---- Mezcla desde el snapshot ----

	/** Tiempo de mezcla snapshot (pose del ragdoll) -> animacion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blend", meta = (ClampMin = "0.0"))
	float PoseBlendTime = 0.25f;

	/** Curva de la mezcla. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blend")
	EAlphaBlendOption PoseBlendOption = EAlphaBlendOption::HermiteCubic;

	/** Curva propia si PoseBlendOption == Custom. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blend")
	TObjectPtr<UCurveFloat> PoseBlendCustomCurve;

	/** Si un cliente aplica la recuperacion con mas atraso que esto (entro tarde), salta en el montaje y no mezcla snapshot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blend", meta = (ClampMin = "0.0"))
	float LateCatchUpThreshold = 0.5f;

	// ---- Deteccion de facing / heading ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName PelvisBone = TEXT("pelvis");

	/** Hueso alto de la columna: define la direccion pelvis -> cabeza y (opcional) el eje del pecho. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName FacingBone = TEXT("spine_03");

	/** Huesos izquierdo/derecho para el eje lateral (pecho = Cross(derecha, columna)). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName LeftSideBone = TEXT("thigh_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName RightSideBone = TEXT("thigh_r");

	/** Usar un eje local del FacingBone como normal del pecho en vez de los huesos laterales. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	bool bUseFacingBoneAxis = false;

	/** Eje local del FacingBone que apunta hacia adelante del pecho (solo si bUseFacingBoneAxis). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones", meta = (EditCondition = "bUseFacingBoneAxis"))
	FVector FacingBoneChestAxis = FVector(0.f, 1.f, 0.f);

	/** Yaw final relativo a la direccion pelvis->cabeza. Boca arriba: 180 (mira hacia los pies al sentarse). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	float FaceUpYawOffsetDeg = 180.f;

	/** Boca abajo: 0 (mira hacia donde estaba la cabeza). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	float FaceDownYawOffsetDeg = 0.f;

	/** Offset del root del montaje respecto a la pelvis (espacio local del yaw final, solo XY se usa). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FVector FaceUpRootOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FVector FaceDownRootOffset = FVector::ZeroVector;

	// ---- Ubicacion final ----

	/** Distancia del trace al piso bajo la pelvis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement", meta = (ClampMin = "0.0"))
	float GroundTraceDistance = 200.f;

	/** El trace arranca esta altura por encima de la pelvis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement", meta = (ClampMin = "0.0"))
	float GroundTraceUp = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement")
	TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_Visibility;

	/** Separacion extra entre la base de la capsula y el piso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement", meta = (ClampMin = "0.0"))
	float GroundClearance = 2.f;

	/** Si el trace no encuentra piso: altura estimada de la pelvis acostada sobre el piso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement", meta = (ClampMin = "0.0"))
	float FallbackPelvisHeight = 15.f;

	/** Mover la capsula a un lugar libre si la ubicacion final penetra geometria (UWorld::FindTeleportSpot). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Placement")
	bool bResolvePenetration = true;
};
