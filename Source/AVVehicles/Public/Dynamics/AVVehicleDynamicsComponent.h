// American Vice - P02: dinamica de vehiculo (CoM dinamico, transferencia de peso, antivuelco, baches, vuelco, auto-enderezado).
// Complementa a Chaos (no lo reemplaza): lee el estado de ruedas de UChaosWheeledVehicleMovementComponent y suma fuerzas
// solo donde se simula con autoridad o prediccion (servidor y conductor local). En proxies simulados solo calcula estado.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Dynamics/AVVehicleDynamicsDefinition.h"
#include "AVVehicleDynamicsComponent.generated.h"

class UChaosWheeledVehicleMovementComponent;
class UPrimitiveComponent;
struct FBodyInstance;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleFlipped, AActor*, Vehicle);

/** Cache interna por rueda (geometria local + estado del tick anterior). No reflejada. */
struct FAVDynamicsWheelCache
{
	FVector LocalPosition = FVector::ZeroVector; // relativo al cuerpo raiz
	float TravelCm = 20.f;
	float Compression = 0.f;                     // 0 extendida .. 1 comprimida (este tick)
	float LastCompression = 0.f;                 // tick anterior
	float BumpCooldownLeft = 0.f;
	bool bFront = true;
	bool bContact = false;
	bool bLastContact = false;
};

/** Rol de simulacion de la dinamica en esta maquina. No reflejado. */
enum class EAVDynamicsTickRole : uint8
{
	None,          // sin movimiento/fisica valida
	Simulating,    // servidor o conductor local: aplica fuerzas
	ProxyOnly      // proxy simulado: solo estado
};

UCLASS(ClassGroup = (AmericanVice), meta = (BlueprintSpawnableComponent))
class AVVEHICLES_API UAVVehicleDynamicsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVVehicleDynamicsComponent();

	/** Enlaza el movimiento de Chaos y la definicion (nula = settings / defaults de codigo). Se puede llamar mas de una vez. */
	void InitializeDynamics(UChaosWheeledVehicleMovementComponent* InMovement, const UAVVehicleDynamicsDefinition* InDefinition);

	/** Offset actual del centro de masa (local, cm) aplicado por este componente (base + dinamico). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	FVector GetCurrentCenterOfMassOffset() const;

	/** Transferencia longitudinal: -1 atras (acelerando) .. 1 adelante (frenando). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	float GetLongitudinalLoadTransfer() const;

	/** Transferencia lateral: -1 izquierda .. 1 derecha. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	float GetLateralLoadTransfer() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	int32 GetNumWheelsOnGround() const;

	/** Sin ruedas en contacto un tiempo minimo y no apoyado volcado. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	bool IsAirborne() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	bool IsUpsideDown() const;

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	bool IsOnSide() const;

	/** Segundos seguidos volcado (boca abajo o de costado). 0 si esta derecho. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	float GetUpsideDownTime() const;

	/** Activa/desactiva el auto-enderezado. En cliente (conductor) se pide al servidor si los settings lo permiten. */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Dynamics")
	void SetAutoRightEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	bool IsAutoRightEnabled() const { return bAutoRightEnabled; }

	/** Fuerza un intento de enderezado ya (si esta volcado, lento y fuera de cooldown). Solo servidor. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Vehicle|Dynamics")
	void RequestAutoRight();

	/** Hay un enderezado en curso (local). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	bool IsAutoRighting() const { return bAutoRighting; }

	/** Aceleracion filtrada en ejes locales del cuerpo (cm/s^2). Solo valida donde se simula. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Dynamics")
	FVector GetFilteredLocalAcceleration() const { return FilteredLocalAccel; }

	/** Definicion activa (nunca nula despues de InitializeDynamics). */
	const UAVVehicleDynamicsDefinition* GetDynamicsDefinition() const;

	/** Pedido del conductor para cambiar el auto-enderezado. */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetAutoRightEnabled(bool bEnabled);

	/** Pedido del conductor para enderezar ya. */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestAutoRight();

	/** Se dispara en el servidor cuando el vehiculo queda volcado (FlipConfirmTime). */
	UPROPERTY(BlueprintAssignable, Category = "AV|Vehicle|Dynamics")
	FAVOnVehicleFlipped OnVehicleFlipped;

	// UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	/** Replicado del servidor: el conductor local predice con el mismo valor. */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "AV|Vehicle|Dynamics")
	bool bAutoRightEnabled = true;

private:

	void ResolveDefinition(const UAVVehicleDynamicsDefinition* InDefinition, bool bWarnIfMissing);
	void RebuildWheelCache();
	void ApplySuspensionToChaosIfNeeded();
	EAVDynamicsTickRole ComputeRole() const;
	void UpdateTickInterval(EAVDynamicsTickRole Role, bool bSleeping);
	UPrimitiveComponent* GetBodyPrimitive() const;
	FBodyInstance* GetRootBodyInstance() const;

	/** Lee ruedas y orientacion; actualiza flags/timers. Devuelve false si no hay datos validos. */
	bool UpdateState(float DeltaTime, const FTransform& BodyTM, const FVector& LinearVelocity, bool bSimulating);
	void UpdateLoadTransfer(float DeltaTime, const FTransform& BodyTM, const FVector& LinearVelocity);
	void UpdateCenterOfMass(float DeltaTime, bool bForceApply, bool bDynamic);
	void ApplyWeightTransferTorque(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass);
	void ApplyAntiRoll(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass);
	void ApplyBumps(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass, float DeltaTime);
	void ApplyRolloverResistance(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass, const FVector& AngularVelocity);
	void ApplyAirborneDamping(UPrimitiveComponent* Prim, const FVector& AngularVelocity);
	void UpdateAutoRight(UPrimitiveComponent* Prim, const FTransform& BodyTM, const FVector& AngularVelocity, float SpeedKmh, float DeltaTime);
	bool CanStartAutoRight(float SpeedKmh) const;
	void StartAutoRight(UPrimitiveComponent* Prim);
	void StopAutoRight();
	void DrawDebug(const FTransform& BodyTM) const;

	UPROPERTY(Transient)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> Movement;

	/** Definicion activa (asset, la del settings o el CDO con defaults). */
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleDynamicsDefinition> Definition;

	/** Definicion cuya suspension ya se empujo a Chaos (evita llamadas repetidas a SetSuspensionParams). */
	TWeakObjectPtr<const UAVVehicleDynamicsDefinition> SuspensionAppliedFor;

	TArray<FAVDynamicsWheelCache> WheelCache;
	int32 CachedWheelCount = -1;
	// Indices de rueda izquierda/derecha por eje [0]=delantero [1]=trasero (INDEX_NONE si no hay par).
	int32 AxleLeftWheel[2] = { INDEX_NONE, INDEX_NONE };
	int32 AxleRightWheel[2] = { INDEX_NONE, INDEX_NONE };
	float HalfTrackWidth = 80.f;

	// Centro de masa
	FVector InitialCOMNudge = FVector::ZeroVector;
	bool bCapturedInitialCOMNudge = false;
	FVector CurrentDynamicCoMShift = FVector::ZeroVector; // local, interpolado
	FVector LastAppliedCOMNudge = FVector::ZeroVector;
	bool bHasAppliedCOM = false;
	float TimeSinceCOMApply = 0.f;

	// Estado
	FVector LastLinearVelocity = FVector::ZeroVector;
	bool bHasLastVelocity = false;
	FVector FilteredLocalAccel = FVector::ZeroVector;
	float LongitudinalLoadTransfer = 0.f;
	float LateralLoadTransfer = 0.f;
	int32 NumWheelsOnGround = 0;
	float NoContactTime = 0.f;
	bool bAirborne = false;
	bool bUpsideDown = false;
	bool bOnSide = false;
	float TippedTime = 0.f;
	bool bFlipEventFired = false;

	// Auto-enderezado
	bool bAutoRighting = false;
	float AutoRightElapsed = 0.f;
	float AutoRightCooldownLeft = 0.f;
	bool bAutoRightRequested = false;

	// Control
	bool bInitialized = false;
	bool bWarnedMissingMovement = false;
	EAVDynamicsTickRole LastRole = EAVDynamicsTickRole::None;
	bool bLastSleeping = false;
	float AppliedTickInterval = -1.f;
	double LastTickWorldTime = -1.0;
	bool bWheelStatePrimed = false;
};
