// American Vice - utilidades de IK para AnimBP y Control Rig (P11). Las funciones marcadas BlueprintThreadSafe
// se pueden usar en el hilo de animacion (Property Access / funciones thread-safe del AnimBP).

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "IK/AVIKTypes.h"
#include "AVIKFunctionLibrary.generated.h"

class AActor;
class UAVCharacterIKComponent;

UCLASS()
class AVANIMATION_API UAVIKFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Componente de IK del actor (game thread). */
	UFUNCTION(BlueprintPure, Category = "AV|IK")
	static UAVCharacterIKComponent* GetCharacterIKComponent(const AActor* Actor);

	/** Rotacion (mundo) que alinea el pie con la normal del piso, limitada a MaxTiltDeg. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FRotator ComputeFootRotationFromNormal(const FVector& GroundNormal, float MaxTiltDeg = 30.f);

	/** Offset de pelvis (<= 0) para que el pie mas bajo llegue al piso. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static float ComputePelvisOffset(float LeftFootOffsetZ, float RightFootOffsetZ, float MaxPelvisOffset = 40.f);

	/** Offset (mundo) del efector del pie, escalado por su alpha. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FVector GetWeightedFootOffset(const FAVIKAnimData& Data, bool bLeftFoot);

	/** Efector del pie en mundo: posicion animada del pie + offset de IK (sin alpha). */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FVector GetFootEffectorWorldLocation(const FAVIKAnimData& Data, bool bLeftFoot, const FVector& AnimatedFootWorldLocation);

	/** Objetivo de mano convertido a espacio de componente (para Two Bone IK / Control Rig en component space). */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FTransform GetHandTargetInComponentSpace(const FAVIKAnimData& Data, bool bLeftHand, const FTransform& ComponentToWorld);

	/** Punto de mirada en espacio de componente. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FVector GetLookAtLocationInComponentSpace(const FAVIKAnimData& Data, const FTransform& ComponentToWorld);

	/** Limita una direccion local (X adelante) a los angulos maximos de yaw/pitch. Devuelve un vector unitario. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FVector ClampLookDirection(const FVector& LocalDirection, float MaxYawDeg = 70.f, float MaxPitchDeg = 40.f);

	/** Mezcla lineal de dos resultados de IK (transiciones de capas). */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FAVIKAnimData BlendIKAnimData(const FAVIKAnimData& A, const FAVIKAnimData& B, float Alpha);

	/** Escala todos los alpha de IK (ej. apagar IK durante un montaje de cuerpo completo). */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (BlueprintThreadSafe))
	static FAVIKAnimData ScaleIKAlphas(const FAVIKAnimData& Data, float FeetScale = 1.f, float HandsScale = 1.f, float LookAtScale = 1.f);
};
