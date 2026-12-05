// American Vice - modelo de neumaticos (P01). Componente del vehiculo (AAVVehicleBase de P03).
// No reescribe Chaos: cada tick calcula grip por rueda (superficie, humedad, carga, curvas Pacejka, perdida progresiva,
// freno de mano, derrape) y lo aplica con SetWheelFrictionMultiplier / SetWheelSlipGraphMultiplier.
// Red: sin replicacion propia. Aplica fisica donde se simula con autoridad o prediccion (servidor y conductor local);
// en proxies simulados solo calcula estado visual (derrape/humo) con UAVTireSettings::SimulatedProxyTickInterval.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Tires/AVTireTypes.h"
#include "AVTireModelComponent.generated.h"

class UChaosWheeledVehicleMovementComponent;
class UChaosVehicleWheel;
class UAVTireDefinition;
class UAVEnvironmentSubsystem;
class UPhysicalMaterial;
class UPrimitiveComponent;

/** Datos de runtime por rueda (no reflejados). */
struct FAVTireWheelRuntime
{
	TWeakObjectPtr<UChaosVehicleWheel> WheelObject;
	TWeakObjectPtr<UPhysicalMaterial> CachedMaterial;
	EAVSurfaceType CachedSurface = EAVSurfaceType::Default;
	float CachedMaterialFriction = 0.f;
	float DynamicGrip = 1.f;
	float LastPushedFriction = -1.f;
	float LastPushedSlipGraph = -1.f;
	float LateralStiffnessRatio = 1.f;
	float LongPeakSlip = 0.12f;
	float LongPeakValue = 1.f;
	float LatPeakSlip = 0.15f;
	float LatPeakValue = 1.f;
	bool bFront = false;
	bool bDriven = false;
	bool bHandbrake = false;
	bool bHasSlipGraph = false;
};

UCLASS(ClassGroup = (AmericanVice), meta = (BlueprintSpawnableComponent))
class AVVEHICLES_API UAVTireModelComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVTireModelComponent();

	/** Vincula el movimiento Chaos y la definicion (nula = settings / defaults). Se puede llamar varias veces. */
	void InitializeTires(UChaosWheeledVehicleMovementComponent* InMovement, const UAVTireDefinition* InDefinition);

	/** Escala externa de grip por rueda (pinchazo P08 via P03). 1 = normal. */
	UFUNCTION(BlueprintCallable, Category = "AV|Tires")
	void SetWheelGripScale(int32 WheelIndex, float Scale);

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	float GetWheelGripScale(int32 WheelIndex) const;

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	FAVTireWheelState GetTireState(int32 WheelIndex) const;

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	int32 GetNumWheels() const { return WheelStates.Num(); }

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	bool IsDrifting() const { return bDrifting; }

	/** Angulo entre la nariz y la velocidad (grados, + = la velocidad va a la derecha de la nariz). 0 bajo velocidad minima. */
	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	float GetDriftAngleDeg() const { return DriftAngleDeg; }

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	bool IsAnyWheelSkidding() const { return bAnyWheelSkidding; }

	/** Maximo |slip ratio| de las ruedas en contacto (TCS/ABS de P03). */
	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	float GetMaxSlipRatio(bool bDrivenWheelsOnly) const;

	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	int32 GetNumWheelsInContact() const { return NumWheelsInContact; }

	/** True si este equipo aplica grip/fuerzas a Chaos (servidor, conductor local o proxies si se habilito). */
	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	bool IsApplyingPhysics() const { return bApplyingPhysics; }

	/** Definicion resuelta del vehiculo (nunca nula tras InitializeTires). */
	const UAVTireDefinition* GetTireDefinition() const;

	/** Si nadie llamo InitializeTires, en el primer tick busca el movimiento Chaos del owner y usa la definicion por defecto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Tires")
	bool bAutoInitialize = true;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:

	void AutoInitialize();
	bool IsPhysicsReady() const;
	bool NeedsWheelCacheRebuild() const;
	void RebuildWheelCache();
	bool ShouldApplyPhysics() const;
	float GetSurfaceWetness();
	void UpdateDrift(const FVector& LocalVelocity, float SpeedKmh);
	void ApplyDriftAssist(UPrimitiveComponent* Body, const FTransform& BodyTransform);
	void ApplyRollingResistance(UPrimitiveComponent* Body, const FVector& WorldVelocity, float RollingCoefficient);
	void PushToChaos(int32 WheelIndex, float Friction, float SlipGraphMultiplier);
	void UpdateTickInterval(float SpeedKmh);

	UPROPERTY(Transient)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> Movement;

	/** Definicion del vehiculo (puede ser el CDO con defaults de codigo). */
	UPROPERTY(Transient)
	TObjectPtr<UAVTireDefinition> Definition;

	/** Definicion efectiva por rueda (override de UAVVehicleWheel o la del vehiculo). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAVTireDefinition>> WheelDefinitions;

	TArray<FAVTireWheelState> WheelStates;
	TArray<FAVTireWheelRuntime> WheelRuntime;
	TArray<float> WheelGripScales;

	TWeakObjectPtr<UAVEnvironmentSubsystem> EnvironmentSubsystem;

	float DriftAngleDeg = 0.f;
	float CurrentTickInterval = -1.f;
	int32 NumWheelsInContact = 0;
	bool bDrifting = false;
	bool bAnyWheelSkidding = false;
	bool bApplyingPhysics = false;
	bool bInitialized = false;
};
