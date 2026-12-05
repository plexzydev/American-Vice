// American Vice - personaje base jugable/NPC (P10). Crea los componentes de todos los sistemas de personaje
// (camara P11, ragdoll P05, reacciones/salud P06, recuperacion P07, IK P11, traversal P12, vehiculos P13),
// la entrada a pie (Enhanced Input) y el estado replicado de sprint/apuntado.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Components/SkinnedMeshComponent.h"
#include "AVCoreTypes.h"
#include "AVCharacter.generated.h"

class UInputComponent;
class APlayerController;
class AController;
class UCameraComponent;
class UPhysicalAnimationComponent;
class UMotionWarpingComponent;
class UAVCameraComponent;
class UAVActiveRagdollComponent;
class UAVRagdollRecoveryComponent;
class UAVImpactReactionComponent;
class UAVHealthComponent;
class UAVCharacterIKComponent;
class UAVTraversalComponent;
class UAVVehicleInteractionComponent;
class UAVInputConfig;
class UAVLocomotionConfig;
class UAVCharacterMovementComponent;
struct FInputActionValue;

UCLASS(Blueprintable, ClassGroup = (AV))
class AVANIMATION_API AAVCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AAVCharacter(const FObjectInitializer& ObjectInitializer);

	//~ AActor / APawn
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;
	//~

	// ---- Componentes ----

	/** Camara de P11 (sin spring arm; hace su propia colision). */
	UAVCameraComponent* GetAVCamera() const;
	/** Mismo componente que GetAVCamera (compatibilidad). */
	UCameraComponent* GetFollowCamera() const;
	UPhysicalAnimationComponent* GetPhysicalAnimationComponent() const;
	UAVActiveRagdollComponent* GetRagdollComponent() const;
	UAVRagdollRecoveryComponent* GetRecoveryComponent() const;
	UAVImpactReactionComponent* GetImpactReactionComponent() const;
	UAVHealthComponent* GetHealthComponent() const;
	UAVCharacterIKComponent* GetIKComponent() const;
	UAVTraversalComponent* GetTraversalComponent() const;
	UMotionWarpingComponent* GetMotionWarpingComponent() const;
	UAVVehicleInteractionComponent* GetVehicleInteractionComponent() const;
	UAVCharacterMovementComponent* GetAVCharacterMovement() const;

	// ---- Estado de locomocion ----

	/** Sprint efectivo: intencion replicada + condiciones (no agachado, no en vehiculo/ragdoll, no apuntando si el config lo bloquea). */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion")
	bool IsSprinting() const;

	/** Apuntado efectivo: intencion replicada + condiciones (a pie, sin ragdoll). */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion")
	bool IsAiming() const;

	UFUNCTION(BlueprintPure, Category = "AV|Locomotion")
	EAVGait GetGait() const;

	UFUNCTION(BlueprintPure, Category = "AV|Locomotion")
	EAVStance GetStance() const;

	/** De UAVHealthComponent::GetWoundedAmount() (0 sano .. 1 casi muerto). */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion")
	float GetWoundedAmount() const;

	/** Local: aplica al instante (prediccion) y pide al servidor (ServerSetSprinting). */
	UFUNCTION(BlueprintCallable, Category = "AV|Locomotion")
	void SetSprinting(bool bNewSprinting);

	/** Local: aplica al instante (prediccion) y pide al servidor (ServerSetAiming). */
	UFUNCTION(BlueprintCallable, Category = "AV|Locomotion")
	void SetAiming(bool bNewAiming);

	/** Habilita/deshabilita la entrada a pie (P13: pasajero, animaciones de entrada). Mirar, interactuar y cambiar hombro siguen activos. */
	UFUNCTION(BlueprintCallable, Category = "AV|Input")
	void SetOnFootInputEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "AV|Input")
	bool IsOnFootInputEnabled() const { return bOnFootInputEnabled; }

	/** Alterna agachado (Crouch/UnCrouch del motor, ya predicho por el CMC). */
	UFUNCTION(BlueprintCallable, Category = "AV|Locomotion")
	void ToggleCrouch();

	/** Condiciones de sprint independientes de la intencion (a pie, sin ragdoll, sin traversal). */
	bool CanSprintNow() const;

	/** Condiciones de apuntado independientes de la intencion (a pie, sin ragdoll). */
	bool CanAimNow() const;

	/** true si esta en cualquier estado de vehiculo (entrando, adentro, saliendo...). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	bool IsInAnyVehicleState() const;

	/** UAVInputConfig::Resolve(InputConfig). */
	const UAVInputConfig* GetInputConfig() const;

	/** LocomotionConfig o el default de codigo (nunca nullptr). */
	UAVLocomotionConfig* GetLocomotionConfig() const;

	/** Reaplica el config de locomocion al CMC (velocidades, giro, salto). */
	UFUNCTION(BlueprintCallable, Category = "AV|Locomotion")
	void ApplyLocomotionConfig();

	// ---- Datos ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Input")
	TObjectPtr<UAVInputConfig> InputConfig;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Locomotion")
	TObjectPtr<UAVLocomotionConfig> LocomotionConfig;

	// ---- Red / rendimiento (aplicado en PostInitializeComponents) ----

	UPROPERTY(EditDefaultsOnly, Category = "AV|Network", meta = (ClampMin = "1"))
	float CharacterNetUpdateFrequency = 30.f;

	UPROPERTY(EditDefaultsOnly, Category = "AV|Network", meta = (ClampMin = "1"))
	float CharacterMinNetUpdateFrequency = 8.f;

	/** Distancia de relevancia en red (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "AV|Network", meta = (ClampMin = "0"))
	float CharacterNetCullDistance = 20000.f;

	/** Replicar aceleracion a proxies simulados (mejora la trayectoria de Motion Matching de otros jugadores). */
	UPROPERTY(EditDefaultsOnly, Category = "AV|Network")
	bool bReplicateAccelerationToProxies = true;

	/** Maximo de cambios de sprint/apuntado por segundo aceptados por el servidor (anti spam de RPC). */
	UPROPERTY(EditDefaultsOnly, Category = "AV|Network", meta = (ClampMin = "1"))
	int32 MaxServerStateChangesPerSecond = 20;

	/** Tick de animacion en clientes cuando la malla no se ve. */
	UPROPERTY(EditDefaultsOnly, Category = "AV|Performance")
	EVisibilityBasedAnimTickOption ClientAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;

	/** Tick de animacion en servidor dedicado (huesos para hitboxes). Bajar a OnlyTickMontagesAndRefreshBonesWhenPlayingMontages para ahorrar CPU. */
	UPROPERTY(EditDefaultsOnly, Category = "AV|Performance")
	EVisibilityBasedAnimTickOption DedicatedServerAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

protected:
	//~ ACharacter
	virtual bool ShouldReplicateAcceleration() const override;
	//~

	// ---- Red ----

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetSprinting(bool bNewSprinting);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetAiming(bool bNewAiming);

	UFUNCTION()
	void OnRep_IsAiming();

	/** Intencion de sprint (replicada a todos menos al duenio, que la predice). */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsSprinting = false;

	/** Intencion de apuntar (replicada a todos menos al duenio, que la predice). */
	UPROPERTY(ReplicatedUsing = OnRep_IsAiming, BlueprintReadOnly, Category = "AV|Locomotion")
	bool bIsAiming = false;

	/** Aplica la rotacion a pie / apuntando al CMC (servidor, duenio y OnRep). */
	void UpdateRotationMode();

	// ---- Entrada ----

	void Input_Move(const FInputActionValue& Value);
	void Input_Look(const FInputActionValue& Value);
	void Input_JumpStarted();
	void Input_JumpCompleted();
	void Input_SprintStarted();
	void Input_SprintCompleted();
	void Input_CrouchStarted();
	void Input_AimStarted();
	void Input_AimCompleted();
	void Input_InteractStarted();
	void Input_CameraSwitchShoulder();

	void AddOnFootMappingContext(APlayerController* PlayerController) const;
	void RemoveOnFootMappingContext(APlayerController* PlayerController) const;

	/** Limpia las intenciones locales (sin RPC); se usa al cambiar de controlador. */
	void ResetLocomotionIntents();

	void SetSprintingInternal(bool bNewSprinting);
	void SetAimingInternal(bool bNewAiming);

	/** Presupuesto de cambios por segundo para RPCs de estado (solo servidor). */
	bool ConsumeServerStateChangeBudget();

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVCameraComponent> AVCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPhysicalAnimationComponent> PhysicalAnimation;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVActiveRagdollComponent> Ragdoll;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVRagdollRecoveryComponent> RagdollRecovery;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVImpactReactionComponent> ImpactReaction;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVHealthComponent> Health;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVCharacterIKComponent> CharacterIK;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVTraversalComponent> Traversal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMotionWarpingComponent> MotionWarping;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVVehicleInteractionComponent> VehicleInteraction;

	/** Entrada a pie habilitada (local). */
	bool bOnFootInputEnabled = true;

	/** Ventana del limitador de RPCs (servidor). */
	double ServerStateChangeWindowStart = 0.0;
	int32 ServerStateChangeCount = 0;
};
