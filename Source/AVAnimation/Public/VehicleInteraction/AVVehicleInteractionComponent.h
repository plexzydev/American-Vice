// American Vice - entrar y salir de vehiculos (P13).
// Componente del personaje que implementa IAVVehicleOccupantInterface. Habla con el vehiculo SOLO via IAVVehicleInterface.
// Red: el servidor decide todo y replica FAVVehicleInteractionNetState; cada maquina aplica localmente el estado
// (adjuntar al asiento, colision, modo de movimiento, montajes con motion warping). El cliente duenio predice la
// caminata hacia la puerta. El conductor no puede mandar RPCs (el PC posee el vehiculo): su salida llega por
// AAVVehicleBase::ServerRequestExit -> HandleExitRequest.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "VehicleInteraction/AVVehicleInteractionTypes.h"
#include "AVVehicleInteractionComponent.generated.h"

class AActor;
class AController;
class APawn;
class ACharacter;
class UAnimMontage;
class UMotionWarpingComponent;
class UAVVehicleEntryDefinition;
class IAVVehicleInterface;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnVehicleStateChanged, EAVCharacterVehicleState, OldState, EAVCharacterVehicleState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleEntryRejected, EAVVehicleEntryRejectReason, Reason);

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVANIMATION_API UAVVehicleInteractionComponent : public UActorComponent, public IAVVehicleOccupantInterface
{
	GENERATED_BODY()

public:
	UAVVehicleInteractionComponent(const FObjectInitializer& ObjectInitializer);

	//~ UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~

	// ---- API (contrato P13) ----

	/** Local (P10, input Interact): a pie -> entrar al mejor asiento; caminando a la puerta -> cancelar; pasajero -> salir. */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void HandleInteractInput();

	/** Busca el mejor vehiculo/asiento cercano (puerta mas cercana, prefiere conducir, robo con penalidad). */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	bool FindBestEntry(AActor*& OutVehicle, int32& OutSeatIndex) const;

	/** Pide entrar (SeatIndex = INDEX_NONE -> el servidor elige). En servidor se aplica directo; en cliente predice y llama ServerRequestEnter. */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void RequestEnterVehicle(AActor* Vehicle, int32 SeatIndex);

	/** Pide salir. Pasajero -> ServerRequestExit. Conductor en cliente: la salida va por el input del vehiculo (P03). */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void RequestExitVehicle();

	/** Cancela una entrada en curso (solo antes de empezar a subir). */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle")
	void CancelEntry();

	//~ IAVVehicleOccupantInterface
	virtual bool IsInVehicle() const override;
	virtual AActor* GetCurrentVehicle() const override;
	virtual int32 GetCurrentSeatIndex() const override;
	virtual EAVCharacterVehicleState GetVehicleState() const override;
	virtual void HandleExitRequest(AActor* Vehicle) override;
	virtual void ForceExitVehicle(bool bRagdoll, const FVector& Velocity) override;
	virtual void HandleBeingJacked(APawn* Jacker) override;
	//~

	// ---- Consultas para Blueprint / AnimBP / pruebas ----

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle", meta = (DisplayName = "Get Vehicle State"))
	EAVCharacterVehicleState BP_GetVehicleState() const { return GetVehicleState(); }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle", meta = (DisplayName = "Is In Vehicle"))
	bool BP_IsInVehicle() const { return IsInVehicle(); }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle", meta = (DisplayName = "Get Current Vehicle"))
	AActor* BP_GetCurrentVehicle() const { return GetCurrentVehicle(); }

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle", meta = (DisplayName = "Get Current Seat Index"))
	int32 BP_GetCurrentSeatIndex() const { return GetCurrentSeatIndex(); }

	/** true si el asiento actual (o el que esta tomando) es el del conductor. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	bool IsDriver() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	int32 GetCurrentDoorIndex() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle")
	FAVVehicleInteractionNetState GetNetState() const { return NetState; }

	/** Definicion efectiva (asset o CDO con defaults; nunca nullptr). */
	const UAVVehicleEntryDefinition* GetDefinition() const;

	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle")
	FAVOnVehicleStateChanged OnVehicleStateChanged;

	/** Solo en la maquina que pidio la entrada (cliente duenio o servidor). */
	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle")
	FAVOnVehicleEntryRejected OnVehicleEntryRejected;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Vehicle")
	TObjectPtr<UAVVehicleEntryDefinition> Definition;

protected:
	// ---- RPCs ----

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestEnter(AActor* Vehicle, int32 SeatIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestExit();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerCancelEntry();

	UFUNCTION(Client, Reliable)
	void ClientEntryRejected(EAVVehicleEntryRejectReason Reason);

	UFUNCTION()
	void OnRep_NetState(const FAVVehicleInteractionNetState& OldNetState);

	UFUNCTION()
	void HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

private:
	/** Tipo de salida (interno del servidor). */
	enum class EExitKind : uint8
	{
		Normal,         // montaje de salida
		JumpOut,        // salto con el vehiculo en movimiento -> ragdoll
		Jacked,         // lo sacan (victima de robo)
		ForcedRagdoll,  // expulsion con ragdoll (explosion, muerte)
		ForcedPlace     // expulsion sin ragdoll (vehiculo desaparecido, asiento perdido)
	};

	// ---- Helpers generales ----

	APawn* GetPawnOwner() const;
	ACharacter* GetCharacterOwner() const;
	bool HasOwnerAuthority() const;
	bool IsOwnerLocallyControlled() const;
	bool IsOwnerRagdollBlocking() const;
	bool CanStartEntryNow() const;
	double GetServerTime() const;
	static IAVVehicleInterface* ResolveVehicle(AActor* Vehicle);
	static float GetVehicleSpeedKmh(const IAVVehicleInterface* Vehicle);

	/** Punto (mundo) donde pararse para usar el asiento: puerta, o costado del asiento si no tiene puerta. */
	bool GetEntryWorldTransform(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, int32 DoorIndex, FTransform& OutTransform) const;
	EAVVehicleSide ResolveEntrySide(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, int32 DoorIndex) const;
	/** Transform de la raiz (pies) del personaje sentado. */
	FTransform ComputeSeatRootTransform(IAVVehicleInterface* Vehicle, int32 SeatIndex) const;
	/** Transform del actor (centro de capsula) para que la raiz quede en RootTransform. */
	FTransform ComputeActorTransformFromRoot(const FTransform& RootTransform) const;
	float GetOwnerHalfHeight() const;

	/** Puntaje del mejor asiento de un vehiculo para este personaje. false si ninguno sirve. */
	bool FindBestSeatOnVehicle(AActor* VehicleActor, int32& OutSeatIndex, float& OutScore) const;
	bool CanJackOccupant(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, APawn* Occupant, EAVSeatRole Role) const;

	UAnimMontage* ResolveMontage(EAVCharacterVehicleState State, AActor* VehicleActor, EAVVehicleSide Side) const;
	float GetStateDuration(EAVCharacterVehicleState State, UAnimMontage* Montage) const;

	// ---- Servidor ----

	EAVVehicleEntryRejectReason TryBeginEntry(AActor* VehicleActor, int32 SeatIndex);
	void SetServerState(const FAVVehicleInteractionNetState& Desired, float Duration);
	FAVVehicleInteractionNetState MakeState(EAVCharacterVehicleState NewState) const;
	FAVVehicleInteractionNetState MakeNoneState() const;
	void ServerTickStateMachine();
	void ServerOnArrivedAtDoor(IAVVehicleInterface* Vehicle);
	void ServerOnDoorOpened(IAVVehicleInterface* Vehicle);
	void ServerAfterDoorOpen(IAVVehicleInterface* Vehicle);
	void ServerBeginEntering(IAVVehicleInterface* Vehicle);
	void ServerOnEnterFinished(IAVVehicleInterface* Vehicle);
	void ServerAbortEntry(EAVVehicleEntryRejectReason Reason, bool bPlaceOutside);
	void ServerBeginExit(EExitKind Kind, const FVector& Velocity, const AActor* ExtraIgnore);
	void ServerFinishExit();
	void ServerFinishJumpOut();
	void ServerStartPendingJumpRagdoll();
	void ServerReleaseSeat(IAVVehicleInterface* Vehicle);
	bool ServerPossessVehicle();
	void ServerRepossessCharacter();
	void ServerCleanupOnOwnerRemoved();
	void ServerRejectRequest(EAVVehicleEntryRejectReason Reason);
	void ScheduleDoorClose(AActor* VehicleActor, int32 DoorIndex) const;
	bool ResolveExitLocation(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 PreferredDoor, int32 SeatIndex,
		float ExtraOutward, const AActor* ExtraIgnore, FVector& OutLocation, float& OutYaw) const;

	// ---- Local (todas las maquinas) ----

	void ApplyStateLocal(const FAVVehicleInteractionNetState& OldState, const FAVVehicleInteractionNetState& NewState, bool bNewTransition);
	void AttachOwnerToSeat(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex);
	void DetachOwnerFromVehicle();
	void SetSeatedMovement();
	void SetTransitionMovement();
	void RestoreOnFootMovement();
	void DisableCapsuleCollision();
	void RestoreCapsuleCollision();
	void TeleportOwner(const FVector& Location, float Yaw);
	bool PlayStateMontage(UAnimMontage* Montage, float ElapsedSeconds);
	void StopStateMontage();
	void SetWarpTarget(FName WarpName, const FTransform& Target);
	void ClearWarpTargets();
	UMotionWarpingComponent* GetMotionWarping() const;
	void UpdateLocalInputState();
	void UpdateTickState();
	void BroadcastStateChange(EAVCharacterVehicleState OldState, EAVCharacterVehicleState NewState);

	// ---- Local (cliente que controla) ----

	void LocalTickDriveToEntry();
	FVector ComputeWalkWaypoint(AActor* VehicleActor, const FVector& PawnLocation, const FVector& EntryLocation) const;
	void ClearPrediction(bool bBroadcast);
	void PreloadMontages();

	// ---- Estado replicado ----

	UPROPERTY(ReplicatedUsing = OnRep_NetState)
	FAVVehicleInteractionNetState NetState;

	// ---- Estado de servidor (no replicado) ----

	double ServerStateStartTime = 0.0;
	double ServerStateEndTime = 0.0;
	double NextInVehicleCheckTime = 0.0;
	double LastServerRequestTime = -1000.0;
	TWeakObjectPtr<AController> SavedController;
	FVector PendingJumpVelocity = FVector::ZeroVector;
	bool bReservedSeat = false;
	bool bOpenedDoor = false;
	bool bPossessedVehicle = false;
	bool bPendingJumpRagdoll = false;

	// ---- Estado local ----

	uint8 LastAppliedCounter = 0;
	bool bLocalAttached = false;
	bool bCapsuleCollisionSaved = false;
	bool bMovementTickDisabled = false;
	bool bMovementModeOverridden = false;
	float AppliedTickInterval = -1.f;
	TEnumAsByte<ECollisionEnabled::Type> SavedCapsuleCollision = ECollisionEnabled::QueryAndPhysics;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveStateMontage;

	mutable TWeakObjectPtr<UMotionWarpingComponent> CachedMotionWarping;

	// ---- Prediccion (cliente duenio) ----

	bool bPredictingEntry = false;
	TWeakObjectPtr<AActor> PredictedVehicle;
	int32 PredictedSeat = INDEX_NONE;
	int32 PredictedDoor = INDEX_NONE;
	double PredictionStartTime = 0.0;
	double LastLocalRequestTime = -1000.0;

	TSharedPtr<FStreamableHandle> MontagePreloadHandle;
};
