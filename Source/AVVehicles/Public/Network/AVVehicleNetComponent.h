// American Vice - P04 Red de vehiculos: componente de red del vehiculo.
// - Servidor: frecuencia de red adaptativa (distancia al jugador mas cercano, velocidad, ocupacion), NetPriority,
//   relevancia por distancia (NetCullDistanceSquared estandar -> compatible con Replication Graph / Iris).
// - Todos: modo de replicacion fisica segun rol (servidor / conductor local / proxy simulado).
// - Clientes: medicion del error de correccion, snap duro de errores grandes y suavizado propio opcional de proxies.
// No replica nada propio (cero ancho de banda extra) y no tiene RPCs.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/ReplicatedState.h"
#include "AVVehicleNetComponent.generated.h"

class UAVVehicleMovementComponent;
class UAVVehicleNetDefinition;
class APawn;
class AController;
class UPrimitiveComponent;

/** Rol de red del vehiculo en esta maquina. */
UENUM(BlueprintType)
enum class EAVVehicleNetRole : uint8
{
	None,
	Standalone,
	Server,
	AutonomousProxy,
	SimulatedProxy
};

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVVEHICLES_API UAVVehicleNetComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVVehicleNetComponent();

	/**
	 * Configura la red del vehiculo. Acepta definicion nula (usa UAVVehicleNetSettings::DefaultNetDefinition o
	 * defaults de codigo). Se puede llamar mas de una vez. P03 lo llama en BeginPlay.
	 */
	void InitializeNet(UAVVehicleMovementComponent* InMovement, const UAVVehicleNetDefinition* InDefinition);

	/**
	 * Relevancia: P03 lo llama desde AAVVehicleBase::IsNetRelevantFor pasando el resultado de Super como bDefaultRelevant.
	 * La distancia ya la resuelve el motor con NetCullDistanceSquared (que P04 configura); aca se suman reglas propias
	 * (siempre relevante para los ocupantes).
	 */
	bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation, bool bDefaultRelevant) const;

	/** Frecuencia de red actual del actor (Hz). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	float GetCurrentNetUpdateFrequency() const;

	/** Ultimo error de correccion medido en esta maquina (cm) al recibir estado del servidor. 0 en servidor. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	float GetLastCorrectionError() const { return LastCorrectionError; }

	/** Error maximo medido desde el ultimo ResetCorrectionStats (cm). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	float GetMaxCorrectionError() const { return MaxCorrectionError; }

	/** Cantidad de snaps duros aplicados a este proxy. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	int32 GetHardSnapCount() const { return HardSnapCount; }

	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Net")
	void ResetCorrectionStats();

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	EAVVehicleNetRole GetNetRole() const { return CurrentRole; }

	/** Modo de replicacion fisica aplicado al actor en esta maquina. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	EPhysicsReplicationMode GetAppliedReplicationMode() const { return AppliedMode; }

	/** [Servidor] Distancia (cm) al jugador mas cercano en la ultima evaluacion. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	float GetNearestViewerDistance() const { return NearestViewerDistance; }

	/** [Servidor] Recalcula la frecuencia ya y fuerza un envio (usar tras teleport/reset, P03 ResetVehicleTo). */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Net")
	void RequestImmediateNetUpdate();

	/** Definicion efectiva (nunca nula despues de InitializeNet). */
	const UAVVehicleNetDefinition* GetNetDefinition() const { return NetDefinition; }

	UAVVehicleMovementComponent* GetAVMovement() const { return Movement; }

	// UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

private:
	/** Resuelve la definicion (parametro -> settings -> CDO). */
	const UAVVehicleNetDefinition* ResolveDefinition(const UAVVehicleNetDefinition* InDefinition) const;

	/** Aplica todo lo que depende de la definicion (cull distance, prioridad, settings del motor) y del rol. */
	void ApplyDefinition();

	/** Recalcula el rol; si cambio, aplica modo de replicacion y configura el tick. */
	void RefreshNetRole(bool bForce);

	EAVVehicleNetRole ComputeNetRole() const;
	EPhysicsReplicationMode ComputeReplicationModeForRole(EAVVehicleNetRole Role) const;
	EPhysicsReplicationMode ResolveModeAvailability(EPhysicsReplicationMode Mode) const;
	bool IsPhysicsPredictionEnabled() const;

	/** Crea un UNetworkPhysicsSettingsComponent con el asset de la definicion si el actor no tiene uno. */
	void EnsureEnginePhysicsNetSettings();

	// ---- Servidor ----
	void TickServer(float DeltaTime);
	void EvaluateAdaptiveFrequency(bool bForceNetUpdateIfRaised);
	float ComputeNearestViewerDistance() const;
	bool IsOccupiedByPlayer() const;

	// ---- Clientes ----
	void TickClient(float DeltaTime);
	/** Lee el estado replicado; devuelve true si llego uno nuevo desde el ultimo tick. */
	bool PollReplicatedMovement(double Now);
	void ComputeExtrapolatedTarget(float ExtrapolationTime, FVector& OutLocation, FQuat& OutRotation) const;
	void HardSnapToReplicated(UPrimitiveComponent* Root, const FVector& TargetLocation, const FQuat& TargetRotation);
	void ApplyAVProxySmoothing(UPrimitiveComponent* Root, float DeltaTime, double Now);
	float GetLocalRoundTripSeconds() const;

	UPrimitiveComponent* GetRootPrimitive() const;
	bool ShouldLog() const;

	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleMovementComponent> Movement = nullptr;

	/** Definicion efectiva (asset, default de settings o CDO). */
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleNetDefinition> NetDefinition = nullptr;

	bool bInitialized = false;
	bool bControllerDelegateBound = false;

	EAVVehicleNetRole CurrentRole = EAVVehicleNetRole::None;
	EPhysicsReplicationMode AppliedMode = EPhysicsReplicationMode::Default;

	// Servidor
	float AdaptiveTimeAccumulator = 0.f;
	float CurrentNetFrequency = 0.f;
	float NearestViewerDistance = 0.f;
	bool bWasIdle = false;

	// Clientes
	FRepMovement LastRepMovement;
	bool bHasRepMovement = false;
	double LastRepReceiveTime = 0.0;
	float LastCorrectionError = 0.f;
	float MaxCorrectionError = 0.f;
	int32 HardSnapCount = 0;
};
