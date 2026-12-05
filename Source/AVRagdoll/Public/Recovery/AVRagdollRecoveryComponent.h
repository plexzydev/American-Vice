// American Vice - P07 Recuperacion: volver de ragdoll a animacion (levantarse).
//
// Flujo (servidor con autoridad):
//  1. En Falling/Unconscious el servidor (si bAutoRecover) espera tiempo minimo + reposo, o P05 llama StartRecovery() desde RequestRecovery().
//  2. StartRecovery calcula facing (boca arriba/abajo), ubicacion final (trace al piso bajo la pelvis) y yaw, y replica FAVRecoveryNetState.
//  3. Cada maquina (servidor y OnRep en clientes): guarda el snapshot de la pose del ragdoll -> StopSimulationForRecovery (P05)
//     -> recoloca capsula en FinalLocation/FinalYaw y la malla en su offset relativo, corrigiendo el root del snapshot para que no salte
//     -> montaje de levantarse en FAVAnimNames::SlotFullBody.
//  4. Al terminar: NotifyRecoveryFinished (P05) y CMC a MOVE_Walking.
//
// AnimBP (P10): Blend(A = Pose Snapshot(GetPoseSnapshotName()), B = Slot FullBody, Alpha = GetRecoveryBlendAlpha()).
// Alpha 0 = pose del ragdoll congelada, 1 = animacion. Fuera de la recuperacion siempre vale 1.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Animation/PoseSnapshot.h"
#include "Engine/TimerHandle.h"
#include "AVCoreTypes.h"
#include "Recovery/AVRecoveryTypes.h"
#include "AVRagdollRecoveryComponent.generated.h"

class UAVActiveRagdollComponent;
class UAVRagdollRecoveryDefinition;
class USkeletalMeshComponent;
class UCapsuleComponent;
class USceneComponent;
class UAnimMontage;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnRecoveryStarted, EAVRagdollFacing, Facing);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAVOnRecoveryFinished);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAVOnRecoveryAborted);

UCLASS(ClassGroup = (AmericanVice), meta = (BlueprintSpawnableComponent))
class AVRAGDOLL_API UAVRagdollRecoveryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVRagdollRecoveryComponent();

	/** Llamar en BeginPlay del personaje (P10). Si no se llama, BeginPlay intenta resolver todo solo (ACharacter). */
	void InitializeRecovery(UAVActiveRagdollComponent* InRagdoll, USkeletalMeshComponent* InMesh, UCapsuleComponent* InCapsule);

	/** Inicia la recuperacion (solo servidor). Devuelve true si empezo o ya estaba en curso. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Recovery")
	bool StartRecovery();

	/** true si se puede iniciar ahora (ragdoll completo Falling/Unconscious, no muerto, no recuperando). */
	UFUNCTION(BlueprintPure, Category = "AV|Recovery")
	bool CanRecover() const;

	UFUNCTION(BlueprintPure, Category = "AV|Recovery")
	bool IsRecovering() const;

	/** Facing de la recuperacion en curso; fuera de ella, el calculado en vivo desde los huesos. */
	UFUNCTION(BlueprintPure, Category = "AV|Recovery")
	EAVRagdollFacing GetFacing() const;

	/** 0 = snapshot del ragdoll, 1 = animacion. AnimBP (P10). */
	UFUNCTION(BlueprintPure, Category = "AV|Recovery")
	float GetRecoveryBlendAlpha() const;

	/** == FAVAnimNames::RagdollPoseSnapshot */
	UFUNCTION(BlueprintPure, Category = "AV|Recovery")
	FName GetPoseSnapshotName() const;

	/** Definicion efectiva (la asignada o los defaults de la clase). Nunca null. */
	const UAVRagdollRecoveryDefinition* GetEffectiveDefinition() const;

	const FAVRecoveryNetState& GetRecoveryNetState() const { return RecoveryNetState; }

	UPROPERTY(BlueprintAssignable, Category = "AV|Recovery")
	FAVOnRecoveryStarted OnRecoveryStarted;

	UPROPERTY(BlueprintAssignable, Category = "AV|Recovery")
	FAVOnRecoveryFinished OnRecoveryFinished;

	/** La recuperacion se corto (nuevo ragdoll o muerte mientras se levantaba). */
	UPROPERTY(BlueprintAssignable, Category = "AV|Recovery")
	FAVOnRecoveryAborted OnRecoveryAborted;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Recovery")
	TObjectPtr<UAVRagdollRecoveryDefinition> Definition;

	// UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_RecoveryState)
	FAVRecoveryNetState RecoveryNetState;

	UFUNCTION()
	void OnRep_RecoveryState();

	UFUNCTION()
	void HandleRagdollStateChanged(EAVRagdollState OldState, EAVRagdollState NewState);

private:
	/** Ejecuta la recuperacion en esta maquina. ElapsedSinceStart > 0 para clientes atrasados. */
	bool ApplyRecoveryLocal(const FAVRecoveryNetState& State, float ElapsedSinceStart);

	/** Fin normal (montaje termino o temporizador). */
	void FinishRecoveryLocal();

	/** Corte por un nuevo ragdoll/muerte. No llama NotifyRecoveryFinished. */
	void AbortRecoveryLocal();

	void HandleGetUpMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint8 RecoveryCounter);
	void HandleSafetyTimer();

	/** Calcula facing y yaw del eje pelvis->cabeza desde los huesos (en mundo). */
	bool ComputeFacingAndHeading(EAVRagdollFacing& OutFacing, float& OutHeadingYaw) const;

	/** Servidor: facing, ubicacion final de la capsula y yaw final. */
	bool ComputeRecoveryTarget(EAVRagdollFacing& OutFacing, FVector& OutLocation, float& OutYaw) const;

	/** Vuelve a pegar la malla a su padre original con el offset relativo por defecto. */
	void RestoreMeshRelativeTransform();

	void CacheMeshDefaults();
	void LoadMontages();
	UAnimMontage* GetMontageForFacing(EAVRagdollFacing Facing) const;
	void TryAutoInitialize();
	void BindRagdollEvents();
	void UpdateAutoRecoverTick();
	bool IsInFullRagdollState() const;
	EAVRagdollState GetCurrentRagdollState() const;
	void SetMovementModeForRecovery(bool bRecovering);
	float GetServerTimeSeconds() const;

	UPROPERTY(Transient)
	TObjectPtr<UAVActiveRagdollComponent> Ragdoll;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient)
	TObjectPtr<UCapsuleComponent> Capsule;

	/** Padre original de la malla (normalmente la capsula). */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> MeshDefaultParent;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> FaceUpMontage;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> FaceDownMontage;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveMontage;

	/** Snapshot de trabajo (reutilizado para no alocar en cada recuperacion). */
	FPoseSnapshot WorkingSnapshot;

	FTransform MeshDefaultRelativeTransform = FTransform::Identity;
	FName MeshDefaultSocket = NAME_None;
	FTimerHandle SafetyTimerHandle;

	double LocalBlendStartTime = 0.0;
	double RagdollStartTime = 0.0;
	float RestAccumTime = 0.f;
	uint8 LocalCounter = 0;

	bool bInitialized = false;
	bool bMeshDefaultsCached = false;
	bool bLocalRecovering = false;
	bool bHasValidSnapshot = false;
	bool bStartingRecovery = false;
	bool bTrackingRagdoll = false;
	mutable bool bWarnedMissingDefinition = false;
};
