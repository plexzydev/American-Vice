// American Vice - prueba funcional: el ragdoll se activa y el personaje se levanta (P19).
// Spawnea el personaje de prueba, lo tira en ragdoll completo (IAVRagdollInterface::StartFullRagdoll) y espera
// que P07 lo levante (OnRecoveryFinished). Verifica estado final: Normal, caminando, capsula derecha y sobre el piso.

#pragma once

#include "CoreMinimal.h"
#include "Tests/AVFunctionalTestBase.h"
#include "AVCoreTypes.h"
#include "AVFT_RagdollRecovery.generated.h"

class AAVCharacter;

UCLASS(Blueprintable)
class AVTESTING_API AAVFT_RagdollRecovery : public AAVFunctionalTestBase
{
	GENERATED_BODY()

public:
	AAVFT_RagdollRecovery(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Tiempo maximo desde el ragdoll hasta terminar de levantarse (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll", meta = (ClampMin = "1.0"))
	float RecoveryTimeout = 10.f;

	/** Velocidad inicial heredada al tirar el ragdoll (cm/s, en espacio del actor de prueba). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll")
	FVector InitialVelocity = FVector(350.f, 0.f, 150.f);

	/** Tiempo maximo para que el ragdoll se active tras pedirlo (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll", meta = (ClampMin = "0.05"))
	float ActivationTimeout = 0.5f;

	/** Si P07 no empieza a levantarse solo en este tiempo, se llama RequestRecovery (s). <0 = nunca. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll")
	float ForceRecoveryAfter = 6.f;

	/** Tiempo en el piso antes de tirarlo (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll", meta = (ClampMin = "0.0"))
	float SettleTime = 0.5f;

	/** Inclinacion maxima de la capsula al terminar (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll", meta = (ClampMin = "0.0"))
	float MaxFinalTiltDeg = 5.f;

	/** Caida maxima tolerada por debajo del punto de spawn (cm): detecta atravesar el piso. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll", meta = (ClampMin = "0.0"))
	float MaxDropBelowSpawn = 150.f;

	/** Usar el pawn del jugador si es AAVCharacter (en vez de spawnear uno). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Ragdoll")
	bool bUsePlayerPawn = false;

protected:
	//~ AAVFunctionalTestBase
	virtual void OnAVTestStart() override;
	virtual void TickTest(float DeltaSeconds) override;
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) override;
	//~

	UFUNCTION()
	void HandleRecoveryFinished();

	UFUNCTION()
	void HandleRagdollStateChanged(EAVRagdollState OldState, EAVRagdollState NewState);

private:
	enum class EPhase : uint8 { Settling, WaitingActivation, WaitingRecovery, Verifying, Done };

	void VerifyFinalState();

	UPROPERTY(Transient)
	TObjectPtr<AAVCharacter> Character;

	EPhase Phase = EPhase::Settling;
	FVector SpawnLocation = FVector::ZeroVector;
	float PhaseTime = 0.f;
	float RagdollStartTime = 0.f;
	float TimeToActivate = -1.f;
	float TimeToRecoveryStart = -1.f;
	float VerifyDelay = 0.f;
	bool bRecoveryFinishedEvent = false;
	bool bRecoveryStartedSeen = false;
	bool bForcedRecovery = false;
	bool bBoundDelegates = false;
};
