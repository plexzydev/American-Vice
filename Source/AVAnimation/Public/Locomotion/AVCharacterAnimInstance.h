// American Vice - AnimInstance base del personaje (P10): variables de locomocion + Motion Matching (Pose Search).
// Patron thread-safe: NativeUpdateAnimation (game thread) SOLO copia datos de componentes a una instantanea;
// NativeThreadSafeUpdateAnimation (hilo de animacion) deriva variables, elige la base de datos y genera la trayectoria.
// El AnimBP (creado en editor, hijo de esta clase) lee todo por Property Access / funciones BlueprintThreadSafe.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/TrajectoryTypes.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Locomotion/AVLocomotionTypes.h"
#include "IK/AVIKTypes.h"
#include "AVCharacterAnimInstance.generated.h"

class ACharacter;
class AAVCharacter;
class UAVLocomotionConfig;
class UPoseSearchDatabase;
class IAVVehicleInterface;

/** Instantanea copiada en game thread y consumida en el hilo de animacion (sin punteros a UObject). */
struct FAVAnimGameThreadSnapshot
{
	FVector Velocity = FVector::ZeroVector;
	FVector Acceleration = FVector::ZeroVector;
	FRotator ActorRotation = FRotator::ZeroRotator;
	FRotator AimRotation = FRotator::ZeroRotator;
	float WoundedAmount = 0.f;
	float VehicleSteering = 0.f;
	float RagdollBlendWeight = 0.f;
	float GroundDistance = 0.f;
	EAVCharacterVehicleState VehicleState = EAVCharacterVehicleState::None;
	EAVSeatRole SeatRole = EAVSeatRole::Driver;
	EAVVehicleClass VehicleClass = EAVVehicleClass::Compact;
	EAVRagdollState RagdollState = EAVRagdollState::Normal;
	EAVTraversalType TraversalType = EAVTraversalType::None;
	bool bValid = false;
	bool bIsFalling = false;
	bool bIsCrouching = false;
	bool bIsSprinting = false;
	bool bIsAiming = false;
	bool bIsInVehicle = false;
	bool bIsRecovering = false;
	bool bIsTraversing = false;
	/** La trayectoria debe generarse este frame (TrajectoryDerived valido). */
	bool bGenerateTrajectory = false;
};

UCLASS(Transient, Blueprintable)
class AVANIMATION_API UAVCharacterAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UAVCharacterAnimInstance();

	//~ UAnimInstance
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;
	//~

	/** Datos de locomocion del ultimo update (P11 capas, P19 pruebas). */
	const FAVLocomotionAnimData& GetLocomotionData() const { return LocomotionData; }

	/** Base de datos de Motion Matching para el estado actual (nodo Motion Matching del AnimBP). */
	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	UPoseSearchDatabase* GetActiveMotionMatchingDatabase() const;

	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	EAVLocomotionDatabaseKey GetActiveDatabaseKey() const { return LocomotionData.DatabaseKey; }

	/** true si la base de datos cambio este update (para forzar busqueda/mezcla en el nodo Motion Matching). */
	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	bool DidDatabaseChangeThisUpdate() const { return bDatabaseChangedThisUpdate; }

	/** true si la trayectoria es valida este update (false en vehiculo/ragdoll o sin personaje). */
	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	bool IsTrajectoryValid() const { return bTrajectoryValid; }

	/** El AnimBP debe usar Motion Matching (a pie, sin ragdoll completo, sin traversal/montaje de vehiculo). */
	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	bool ShouldUseMotionMatching() const { return bShouldUseMotionMatching; }

	/** Config de locomocion en uso (override del AnimBP o del personaje o default). */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion", meta = (BlueprintThreadSafe))
	UAVLocomotionConfig* GetActiveLocomotionConfig() const;

	// ---- Datos leidos por el AnimBP ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|Locomotion")
	FAVLocomotionAnimData LocomotionData;

	/** Copiado de UAVCharacterIKComponent::GetIKAnimData() (P11). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|IK")
	FAVIKAnimData IKData;

	/** Trayectoria (historial + prediccion) para Motion Matching y el nodo Pose History. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|MotionMatching")
	FTransformTrajectory Trajectory;

	/** Nombre del snapshot de pose de ragdoll (P07) para el nodo Pose Snapshot. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Ragdoll")
	FName RagdollPoseSnapshotName;

	/** Alpha de mezcla snapshot -> animacion al levantarse (P07). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Ragdoll")
	float RecoveryBlendAlpha = 0.f;

	/** Override opcional del config (si es nulo se usa el del personaje AAVCharacter, o el default). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AV|Locomotion")
	TObjectPtr<UAVLocomotionConfig> LocomotionConfigOverride;

protected:
	/** Game thread: copia el estado de componentes a GameThreadData. */
	void GatherGameThreadData(float DeltaSeconds);

	/** Hilo de animacion: genera la trayectoria con los datos derivados del CMC. */
	void UpdateTrajectory_AnyThread(float DeltaSeconds);

	/** Hilo de animacion: elige la clave/base de datos de Motion Matching. */
	void UpdateDatabaseSelection_AnyThread();

	UPROPERTY(Transient)
	TObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TObjectPtr<AAVCharacter> OwnerAVCharacter;

	UPROPERTY(Transient)
	TObjectPtr<UAVLocomotionConfig> ActiveConfig;

private:
	FAVAnimGameThreadSnapshot GameThreadData;

	/** Datos derivados del CMC para la prediccion (se llenan en game thread con FPoseSearchTrajectoryData::UpdateData). */
	FPoseSearchTrajectoryData::FDerived TrajectoryDerived;
	FPoseSearchTrajectoryData::FState TrajectoryState;

	/** Base activa (la mantiene viva el UPROPERTY del config). Puntero crudo: se escribe en el hilo de animacion. */
	UPoseSearchDatabase* ActiveDatabase = nullptr;

	float PreviousActorYaw = 0.f;
	bool bHasPreviousYaw = false;
	bool bTrajectoryValid = false;
	bool bShouldUseMotionMatching = true;
	bool bDatabaseChangedThisUpdate = false;
};
