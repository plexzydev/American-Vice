// American Vice - pawn base de vehiculo (P03). Junta Chaos (movimiento P04), neumaticos (P01), dinamica (P02),
// asistencias (P03), red (P04) y danio (P08), e implementa IAVVehicleInterface (asientos, puertas, telemetria, IK).
// Red: servidor con autoridad. Asientos/puertas/bloqueo por propiedades replicadas; la entrada del conductor la replica Chaos.
// Camara: delega en la camara AV del conductor (tag FAVAnimNames::CameraComponentTag); CameraBoom/Camera propios = fallback.

#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "AVCoreTypes.h"
#include "AVVehicleTypes.h"
#include "Interfaces/AVVehicleInterface.h"
#include "AVVehicleBase.generated.h"

class UAVVehicleDefinition;
class UAVVehicleMovementComponent;
class UAVTireModelComponent;
class UAVVehicleDynamicsComponent;
class UAVVehicleAssistComponent;
class UAVVehicleNetComponent;
class UAVVehicleDamageComponent;
class UAVInputConfig;
class USpringArmComponent;
class UCameraComponent;
class UInputComponent;
class APlayerController;
struct FInputActionValue;
struct FMinimalViewInfo;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAVOnVehicleSeatsChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnVehicleDoorStateChanged, int32, DoorIndex, EAVDoorState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleHornChanged, bool, bHornActive);

/** Rotacion procedural de un hueso en espacio local (puertas, volante). La consume UAVVehicleAnimInstance. */
struct FAVVehicleBoneRotation
{
	FName BoneName = NAME_None;
	FQuat LocalRotation = FQuat::Identity;
};

UCLASS(Blueprintable, BlueprintType)
class AVVEHICLES_API AAVVehicleBase : public AWheeledVehiclePawn, public IAVVehicleInterface
{
	GENERATED_BODY()

public:
	AAVVehicleBase(const FObjectInitializer& ObjectInitializer);

	// ---- Acceso a componentes ----
	/** Definicion efectiva: VehicleDefinition, o la de UAVVehicleSettings, o el default de codigo. Nunca nula. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleDefinition* GetVehicleDefinition() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleMovementComponent* GetAVMovement() const { return AVMovement; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVTireModelComponent* GetTireModel() const { return TireModel; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleDynamicsComponent* GetDynamics() const { return Dynamics; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleAssistComponent* GetAssists() const { return Assists; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleNetComponent* GetNetComponent() const { return NetComponent; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	UAVVehicleDamageComponent* GetDamageComponent() const { return DamageComponent; }

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	UCameraComponent* GetCamera() const { return Camera; }

	/** [Autoridad] Cambia la definicion en runtime (recrea el estado fisico y reinicializa los sistemas). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Vehicle")
	void SetVehicleDefinition(UAVVehicleDefinition* NewDefinition);

	// ---- Camara ----
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

	/** Delegar la vista en la camara AV del conductor (P11). Si no hay, se usa CameraBoom/Camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Camera")
	bool bUseDriverCamera = true;

	// ---- Entrada ----
	/** Entrada cruda del conductor (input local, bot, pruebas P19). Se filtra por asistencias en el tick. */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Input")
	void SetRawDriverInput(const FAVVehicleInputState& RawInput);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Input")
	FAVVehicleInputState GetRawDriverInput() const { return RawDriverInput; }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Input")
	bool IsDriverInputBlocked() const { return bDriverInputBlocked; }

	/** Config de entrada propia (nulo = UAVInputConfig::Resolve). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Vehicle|Input")
	TObjectPtr<UAVInputConfig> InputConfig;

	/** [Autoridad] Teletransporta con velocidad 0 (P18/P19). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Vehicle")
	void ResetVehicleTo(const FTransform& NewTransform);

	/** El conductor pide salir (el personaje no esta poseido, por eso el pedido pasa por el vehiculo). */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestExit();

	// ---- Bocina (cosmetico: estado replicado, el audio lo pone el BP via OnHornChanged) ----
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void SetHornActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	bool IsHornActive() const { return bHornActive; }

	// ---- Puertas: extras ----
	/** [Autoridad] Traba/destraba una puerta (replicado; P13 lo consulta via GetDoors().bLocked). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Vehicle|Doors")
	void SetDoorLocked(int32 DoorIndex, bool bLocked);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Doors")
	bool IsDoorLocked(int32 DoorIndex) const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Doors")
	int32 GetNumDoors() const { return DoorDefs.Num(); }

	/** Angulo visual actual de la puerta (grados; local, interpolado). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Doors")
	float GetDoorCurrentAngleDeg(int32 DoorIndex) const;

	/** Rotaciones procedurales (puertas/volante) para el AnimInstance. Solo game thread. */
	void GetProceduralBoneRotations(TArray<FAVVehicleBoneRotation>& OutRotations, bool bDoors, bool bSteeringWheel) const;

	// ---- Red ----
	virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- IAVVehicleInterface ----
	virtual EAVVehicleClass GetVehicleClass() const override;
	virtual USkeletalMeshComponent* GetVehicleMesh() const override;
	virtual FAVVehicleTelemetry GetTelemetry() const override;
	virtual FVector GetVehicleVelocity() const override;
	virtual bool IsVehicleDestroyed() const override;
	virtual TArray<FAVSeatInfo> GetSeats() const override;
	virtual int32 GetNumSeats() const override;
	virtual int32 GetDriverSeatIndex() const override;
	virtual APawn* GetSeatOccupant(int32 SeatIndex) const override;
	virtual int32 FindSeatIndexForPawn(const APawn* Pawn) const override;
	virtual bool IsSeatFree(int32 SeatIndex) const override;
	virtual FTransform GetSeatWorldTransform(int32 SeatIndex) const override;
	virtual FName GetSeatAttachSocket(int32 SeatIndex) const override;
	virtual bool ReserveSeat(APawn* Pawn, int32 SeatIndex) override;
	virtual void CancelSeatReservation(APawn* Pawn) override;
	virtual bool OccupySeat(APawn* Pawn, int32 SeatIndex) override;
	virtual void VacateSeat(APawn* Pawn) override;
	virtual TArray<FAVDoorInfo> GetDoors() const override;
	virtual EAVDoorState GetDoorState(int32 DoorIndex) const override;
	virtual FTransform GetDoorEntryWorldTransform(int32 DoorIndex) const override;
	virtual bool SetDoorState(int32 DoorIndex, EAVDoorState NewState) override;
	virtual float GetSteeringNormalized() const override;
	virtual bool GetDriverHandIKTargets(FTransform& OutLeftHand, FTransform& OutRightHand) const override;
	virtual void SetDriverInputBlocked(bool bBlocked) override;

	// ---- Eventos ----
	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle")
	FAVOnVehicleSeatsChanged OnSeatsChanged;

	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle")
	FAVOnVehicleDoorStateChanged OnDoorStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle")
	FAVOnVehicleHornChanged OnHornChanged;

	/** Definicion del vehiculo (replicada para que los clientes usen la misma). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_VehicleDefinition, Category = "AV|Vehicle")
	TObjectPtr<UAVVehicleDefinition> VehicleDefinition;

protected:
	// ---- AActor / APawn ----
	virtual void PreRegisterAllComponents() override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	// ---- Definicion ----
	/** Copia la definicion a Chaos (antes de crear la fisica) y arma asientos/puertas/camara. */
	void ApplyDefinitionToVehicle();

	/** Inicializa P01/P02/P03/P04/P08 con la definicion efectiva (BeginPlay o cambio de definicion). */
	void InitializeVehicleSystems();

	UFUNCTION()
	void OnRep_VehicleDefinition();

	// ---- Entrada ----
	bool ShouldProcessDriverInput() const;
	void UpdateDriverInput(float DeltaSeconds);
	FAVVehicleInputState MakeBlockedInput() const;
	void AddVehicleMappingContext(APlayerController* PC);
	void RemoveVehicleMappingContext();

	void HandleThrottle(const FInputActionValue& Value);
	void HandleThrottleReleased(const FInputActionValue& Value);
	void HandleBrake(const FInputActionValue& Value);
	void HandleBrakeReleased(const FInputActionValue& Value);
	void HandleSteer(const FInputActionValue& Value);
	void HandleSteerReleased(const FInputActionValue& Value);
	void HandleHandbrakePressed(const FInputActionValue& Value);
	void HandleHandbrakeReleased(const FInputActionValue& Value);
	void HandleLook(const FInputActionValue& Value);
	void HandleExitPressed(const FInputActionValue& Value);
	void HandleHornPressed(const FInputActionValue& Value);
	void HandleHornReleased(const FInputActionValue& Value);
	void HandleAirControl(const FInputActionValue& Value);
	void HandleAirControlReleased(const FInputActionValue& Value);

	// ---- Danio (P08) ----
	UFUNCTION()
	void HandlePartDetached(FName PartId);

	UFUNCTION()
	void HandleVehicleDestroyed(AActor* Vehicle);

	/** Aplica potencia de motor y pinchazos de P08 (solo si cambiaron). */
	void UpdateDamageEffects();

	// ---- Puertas ----
	void UpdateDoors(float DeltaSeconds);
	void EnsureRuntimeArrays();

	// ---- Tick / camara ----
	void UpdateTickRate();
	UCameraComponent* FindDriverCamera() const;
	void UpdateCameraBoomTick();

	UFUNCTION()
	void OnRep_SeatOccupants();

	UFUNCTION()
	void OnRep_DoorStates(const TArray<EAVDoorState>& OldDoorStates);

	UFUNCTION()
	void OnRep_HornActive();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetHornActive(bool bActive);

	// ---- Componentes ----
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleMovementComponent> AVMovement;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Vehicle", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVTireModelComponent> TireModel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Vehicle", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVVehicleDynamicsComponent> Dynamics;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Vehicle", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVVehicleAssistComponent> Assists;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Vehicle", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVVehicleNetComponent> NetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Vehicle", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAVVehicleDamageComponent> DamageComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> Camera;

	// ---- Estado replicado ----
	UPROPERTY(ReplicatedUsing = OnRep_SeatOccupants)
	TArray<TObjectPtr<APawn>> SeatOccupants;

	UPROPERTY(ReplicatedUsing = OnRep_DoorStates)
	TArray<EAVDoorState> DoorStates;

	/** Bit i = puerta i trabada. */
	UPROPERTY(Replicated)
	uint32 LockedDoorsMask = 0;

	UPROPERTY(Replicated)
	bool bDriverInputBlocked = false;

	UPROPERTY(ReplicatedUsing = OnRep_HornActive)
	bool bHornActive = false;

	// ---- Estado local ----
	/** Reservas de asientos (solo servidor). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<APawn>> SeatReservations;

	/** Copias de la definicion efectiva (identicas en todas las maquinas). */
	UPROPERTY(Transient)
	TArray<FAVSeatDefinition> SeatDefs;

	UPROPERTY(Transient)
	TArray<FAVDoorDefinition> DoorDefs;

	/** Definicion aplicada a Chaos la ultima vez (para detectar cambios). */
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleDefinition> AppliedDefinition;

	TArray<float> DoorCurrentAngles;

	FAVVehicleInputState RawDriverInput;

	TWeakObjectPtr<APlayerController> MappingContextController;
	mutable TWeakObjectPtr<APawn> CachedCameraDriver;
	mutable TWeakObjectPtr<UCameraComponent> CachedDriverCamera;

	float BaseMaxEngineTorque = 0.f;
	float LastAppliedEnginePowerMultiplier = -1.f;
	uint32 LastPuncturedWheelsMask = 0;
	float LastExitRequestTime = -1000.f;
	float LastHornRequestTime = -1000.f;
	bool bDoorsAnimating = false;
	bool bSystemsInitialized = false;
	bool bDamageDelegatesBound = false;
	bool bWarnedMissingDefinition = false;
};
