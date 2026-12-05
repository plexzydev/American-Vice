// American Vice - P04 Red de vehiculos: componente de movimiento Chaos extendido.
// NO duplica la replicacion de Chaos: la entrada sigue viajando por ServerUpdateState (o por NetworkPhysicsComponent
// si Physics Prediction esta activo). P04 solo: aplica la entrada AV, limita la tasa del RPC de entrada, la valida
// en el servidor y permite bloquearla con autoridad.

#pragma once

#include "CoreMinimal.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "AVVehicleTypes.h"
#include "AVVehicleMovementComponent.generated.h"

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVVEHICLES_API UAVVehicleMovementComponent : public UChaosWheeledVehicleMovementComponent
{
	GENERATED_BODY()

public:
	UAVVehicleMovementComponent(const FObjectInitializer& ObjectInitializer);

	/**
	 * Aplica la entrada del conductor (ya filtrada por asistencias de P03) a los setters de Chaos.
	 * Llamar donde hay control local: conductor local (cliente o servidor) o IA en el servidor.
	 * Valores no finitos se tratan como 0; todo se limita a su rango.
	 */
	void ApplyVehicleInput(const FAVVehicleInputState& Input);

	/** Ultima entrada aplicada. En maquinas sin control local refleja la entrada replicada por Chaos. */
	const FAVVehicleInputState& GetAppliedInput() const { return AppliedInput; }

	/** Copia para Blueprint de GetAppliedInput(). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net", meta = (DisplayName = "Get Applied Input"))
	FAVVehicleInputState BP_GetAppliedInput() const { return AppliedInput; }

	/** True si Chaos usa Network Physics Prediction (entrada via NetworkPhysicsComponent, sin ServerUpdateState). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	bool IsUsingNetworkPhysicsPrediction() const { return bUsingNetworkPhysicsPrediction; }

	/**
	 * [Autoridad] Si true, el servidor ignora la entrada recibida del cliente (la trata como 0).
	 * Complementa el bloqueo local de P03 (SetDriverInputBlocked) contra clientes modificados.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Vehicle|Net")
	void SetServerInputBlocked(bool bBlocked);

	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	bool IsServerInputBlocked() const { return bServerInputBlocked; }

	/** Cantidad de envios de entrada al servidor omitidos por el limitador (diagnostico). */
	UFUNCTION(BlueprintPure, Category = "AV|Vehicle|Net")
	int32 GetSkippedInputRPCCount() const { return SkippedInputRPCCount; }

	// ---- RPC de entrada de Chaos (override de la implementacion generada) ----
	virtual bool ServerUpdateState_Validate(float InSteeringInput, float InThrottleInput, float InBrakeInput,
		float InHandbrakeInput, int32 InCurrentGear, float InRollInput, float InPitchInput, float InYawInput) override;

	virtual void ServerUpdateState_Implementation(float InSteeringInput, float InThrottleInput, float InBrakeInput,
		float InHandbrakeInput, int32 InCurrentGear, float InRollInput, float InPitchInput, float InYawInput) override;

	// ---- UObject: intercepta el envio del RPC para limitar su tasa ----
	virtual bool CallRemoteFunction(UFunction* Function, void* Parameters, FOutParmRec* OutParms, FFrame* Stack) override;

protected:
	virtual void UpdateState(float DeltaTime) override;

private:
	/** Decide si el envio actual de ServerUpdateState debe salir (true) o se omite (false). */
	bool ShouldSendInputRPC();

	/** Ultima entrada aplicada / observada. */
	FAVVehicleInputState AppliedInput;

	/** ApplyVehicleInput fue llamado desde el ultimo UpdateState. */
	bool bInputAppliedSinceLastUpdate = false;

	/** Estamos dentro de UpdateState (solo ahi se limita la tasa; ClearInput siempre envia). */
	bool bInsideUpdateState = false;

	/** [Servidor] Entrada remota bloqueada. */
	bool bServerInputBlocked = false;

	// Ultimos valores enviados al servidor (cliente).
	bool bHasSentInput = false;
	double LastInputSendTime = 0.0;
	float LastSentSteering = 0.f;
	float LastSentThrottle = 0.f;
	float LastSentBrake = 0.f;
	float LastSentHandbrake = 0.f;
	float LastSentPitch = 0.f;
	float LastSentRoll = 0.f;
	float LastSentYaw = 0.f;
	int32 LastSentGear = 0;

	int32 SkippedInputRPCCount = 0;
};
