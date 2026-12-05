// American Vice - prueba funcional: la locomocion cambia con la velocidad (P19).
// Mueve al personaje en fases (quieto, caminar, trotar, correr) y verifica en AAVCharacter (GetGait/velocidad)
// y en UAVCharacterAnimInstance::GetLocomotionData (Speed2D, Gait, bIsMoving, base de datos) que el estado acompana.

#pragma once

#include "CoreMinimal.h"
#include "Tests/AVFunctionalTestBase.h"
#include "AVCoreTypes.h"
#include "AVFT_LocomotionSpeed.generated.h"

class AAVCharacter;

/** Una fase de la prueba: entrada de movimiento y paso esperado. */
USTRUCT(BlueprintType)
struct AVTESTING_API FAVLocomotionTestPhase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	FString Name;

	/** Escala de la entrada de movimiento [0..1]. 0 = quieto. <0 = calcularla para la velocidad de caminar del config. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	float InputScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	bool bSprint = false;

	/** Se espera que se mueva. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	bool bExpectMoving = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	EAVGait ExpectedGait = EAVGait::Jog;

	/** Duracion de la fase; se evalua al final (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion", meta = (ClampMin = "0.2"))
	float Duration = 2.f;
};

UCLASS(Blueprintable)
class AVTESTING_API AAVFT_LocomotionSpeed : public AAVFunctionalTestBase
{
	GENERATED_BODY()

public:
	AAVFT_LocomotionSpeed(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Fases (el constructor llena quieto/caminar/trotar/correr). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	TArray<FAVLocomotionTestPhase> Phases;

	/** Exigir datos del AnimInstance (si es false y no hay UAVCharacterAnimInstance, solo aviso). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	bool bRequireAnimInstanceData = true;

	/** Tolerancia entre velocidad del personaje y Speed2D del AnimInstance (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion", meta = (ClampMin = "0.0"))
	float AnimSpeedTolerance = 40.f;

	/** Cada fase debe ser mas rapida que la anterior en movimiento (verifica que el paso cambia con la velocidad). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	bool bRequireIncreasingSpeed = true;

	/** Usar el pawn del jugador si es AAVCharacter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Locomotion")
	bool bUsePlayerPawn = false;

protected:
	//~ AAVFunctionalTestBase
	virtual void OnAVTestStart() override;
	virtual void TickTest(float DeltaSeconds) override;
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) override;
	//~

private:
	/** Evalua la fase actual al terminar; false si fallo (ya llamo FinishTest). */
	bool EvaluatePhase(const FAVLocomotionTestPhase& PhaseDef);

	float ResolveInputScale(const FAVLocomotionTestPhase& PhaseDef) const;

	UPROPERTY(Transient)
	TObjectPtr<AAVCharacter> Character;

	FVector MoveDirection = FVector::ForwardVector;
	int32 PhaseIndex = 0;
	float PhaseTime = 0.f;
	float SettleTime = 0.5f;
	float LastMovingSpeed = 0.f;
	bool bSettled = false;
	bool bWarnedNoAnimInstance = false;
};
