// American Vice - asistencias de conduccion (P03): ABS, control de traccion, estabilidad, ayuda de direccion y ayuda en el aire.
// Trabaja SOLO sobre la entrada (FAVVehicleInputState) antes de pasarla a Chaos; Chaos replica esa entrada al servidor
// (ServerUpdateState), por eso no hay fuerzas propias que puedan desincronizarse en red.
// El estado habilitado/deshabilitado se replica (mascara de bits); el dueno puede cambiarlo con prediccion local.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AVVehicleTypes.h"
#include "Assists/AVVehicleAssistTypes.h"
#include "AVVehicleAssistComponent.generated.h"

class UChaosWheeledVehicleMovementComponent;
class UAVTireModelComponent;

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVVEHICLES_API UAVVehicleAssistComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVVehicleAssistComponent();

	/** Puede llamarse varias veces (cambio de definicion). InTires puede ser nulo (se estima el slip desde Chaos). */
	void InitializeAssists(UChaosWheeledVehicleMovementComponent* InMovement, UAVTireModelComponent* InTires, const FAVVehicleAssistConfig& InConfig);

	/** Filtra la entrada cruda del conductor. Llamar una vez por tick donde se procesa la entrada (conductor local / servidor sin conductor). */
	FAVVehicleInputState ProcessInput(const FAVVehicleInputState& RawInput, float DeltaSeconds);

	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Assists")
	void SetAssistEnabled(EAVVehicleAssist Assist, bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Assists")
	bool IsAssistEnabled(EAVVehicleAssist Assist) const;

	/** La asistencia intervino en el ultimo ProcessInput. */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Assists")
	bool IsAssistActive(EAVVehicleAssist Assist) const;

	/** Limitador de velocidad (<= 0 desactiva). Lo fija AAVVehicleBase desde UAVVehicleDefinition::MaxSpeedKmh. */
	UFUNCTION(BlueprintCallable, Category = "AV|Vehicle|Assists")
	void SetMaxSpeedKmh(float InMaxSpeedKmh);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Assists")
	float GetMaxSpeedKmh() const { return MaxSpeedKmh; }

	/** Entrada de guinada [-1..1] para amortiguar el giro en el aire (el vehiculo la pasa a Chaos con SetYawInput). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Assists")
	float GetAirYawInput() const { return AirYawInput; }

	/** Ultimo angulo de deriva calculado (grados, con signo: + = la velocidad apunta a la derecha del frente). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Assists")
	float GetLastDriftAngleDeg() const { return LastDriftAngleDeg; }

	const FAVVehicleAssistConfig& GetConfig() const { return Config; }

	/** Limpia estados internos (pulso de ABS, corte de TCS, suavizado). Al teletransportar o cambiar de conductor. */
	void ResetAssistState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetAssistEnabled(EAVVehicleAssist Assist, bool bEnabled);

	UFUNCTION()
	void OnRep_EnabledMask();

	/** Aplica (o quita) ABS/TCS nativos de Chaos por rueda segun la mascara. */
	void ApplyChaosWheelAssists();

	void SetAssistEnabledLocal(EAVVehicleAssist Assist, bool bEnabled);

	/** Slip maximo (abs). Usa P01 si existe; si no, estima desde el estado de ruedas de Chaos. */
	float GetMaxSlip(bool bDrivenWheelsOnly, float ForwardSpeedCmS) const;

	static uint8 AssistBit(EAVVehicleAssist Assist) { return static_cast<uint8>(1u << static_cast<uint8>(Assist)); }

	/** Bits de EAVVehicleAssist habilitados (replicado). */
	UPROPERTY(ReplicatedUsing = OnRep_EnabledMask)
	uint8 EnabledMask = 0;

	UPROPERTY(Transient)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> Movement;

	UPROPERTY(Transient)
	TObjectPtr<UAVTireModelComponent> Tires;

	UPROPERTY(Transient)
	FAVVehicleAssistConfig Config;

	UPROPERTY(Transient)
	float MaxSpeedKmh = 0.f;

	/** Bits de asistencias que intervinieron en el ultimo tick. */
	uint8 ActiveMask = 0;

	float ABSPhase = 0.f;
	float TCSCutAlpha = 0.f;
	float SmoothedSteering = 0.f;
	float AirYawInput = 0.f;
	float LastDriftAngleDeg = 0.f;
	bool bInitialized = false;
	bool bWarnedMissingMovement = false;
};
