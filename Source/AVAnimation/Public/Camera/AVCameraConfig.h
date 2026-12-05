// American Vice - perfiles de camara por contexto (P11): interior (cerca), calle (media), vehiculo (lejos),
// apuntando (zoom al hombro) y ragdoll. Colision, cambio de hombro y deteccion de interiores.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "Camera/AVCameraTypes.h"
#include "AVCameraConfig.generated.h"

UCLASS(BlueprintType)
class AVANIMATION_API UAVCameraConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Llena Profiles con defaults para los 5 contextos. */
	UAVCameraConfig();

	/** Perfil del contexto (default de codigo si falta en el mapa). */
	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	FAVCameraProfile GetProfile(EAVCameraContext Context) const;

	/** Igual que GetProfile pero sin copia (nullptr si no esta en el mapa). */
	const FAVCameraProfile* FindProfile(EAVCameraContext Context) const { return Profiles.Find(Context); }

	/** Perfiles por contexto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Profiles")
	TMap<EAVCameraContext, FAVCameraProfile> Profiles;

	// ---- Colision ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0"))
	float ProbeRadius = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision")
	TEnumAsByte<ECollisionChannel> ProbeChannel = ECC_Camera;

	/** Velocidad con la que la camara se vuelve a alejar despues de una colision (acercar es instantaneo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0"))
	float CollisionRecoverSpeed = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0"))
	float MinDistanceToPivot = 20.f;

	/** Si la camara queda mas cerca que esto del pivote, se oculta la malla del dueno para el jugador local (a pie). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0"))
	float HideOwnerDistance = 50.f;

	// ---- Hombro ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shoulder", meta = (ClampMin = "0"))
	float ShoulderSwitchBlendTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shoulder")
	EAVCameraShoulder DefaultShoulder = EAVCameraShoulder::Right;

	// ---- Interiores ----

	/** Si no hay volumen, un trace hacia arriba que pega techo marca interior. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interior")
	bool bDetectInteriorByTrace = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interior", meta = (ClampMin = "0"))
	float InteriorRoofTraceHeight = 500.f;

	/** Cada cuanto se evalua interior/volumen (s). No por frame. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interior", meta = (ClampMin = "0.02"))
	float InteriorCheckInterval = 0.25f;

	/** Chequeos consecutivos iguales para cambiar interior/exterior (evita parpadeo bajo aleros y puentes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interior", meta = (ClampMin = "1"))
	int32 InteriorConfirmChecks = 2;

	// ---- Vehiculo ----

	/** Usa CameraArmLength/CameraOffset de UAVVehicleDefinition (P03) si CameraArmLength > 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	bool bUseVehicleDefinitionOverrides = true;

	/** Suavizado del bonus por velocidad (evita bombeo del brazo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle", meta = (ClampMin = "0"))
	float SpeedBonusInterpSpeed = 2.f;

	// ---- Pivote ----

	/** Hueso pivote en ragdoll. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pivot")
	FName RagdollPivotBone = TEXT("pelvis");

	/** Cuanto baja el pivote al agacharse (cm), suavizado con CrouchBlendSpeed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pivot", meta = (ClampMin = "0"))
	float CrouchPivotDrop = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pivot", meta = (ClampMin = "0"))
	float CrouchBlendSpeed = 8.f;

	// ---- Control ----

	/** Limita tambien el pitch de la rotacion de control (jugador local) para no tener zona muerta del mouse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Control")
	bool bClampControlRotationPitch = true;
};
