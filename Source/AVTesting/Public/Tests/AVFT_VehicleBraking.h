// American Vice - prueba funcional: el auto frena dentro de X metros (P19).
// Coloca el actor al inicio de la recta (el frente del actor = direccion de manejo). Spawnea el vehiculo de prueba,
// acelera en linea recta hasta StartSpeedKmh, frena a fondo y mide la distancia hasta detenerse.

#pragma once

#include "CoreMinimal.h"
#include "Tests/AVFunctionalTestBase.h"
#include "AVFT_VehicleBraking.generated.h"

class AAVVehicleBase;

UCLASS(Blueprintable)
class AVTESTING_API AAVFT_VehicleBraking : public AAVFunctionalTestBase
{
	GENERATED_BODY()

public:
	AAVFT_VehicleBraking(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Velocidad a la que se empieza a frenar. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "10.0"))
	float StartSpeedKmh = 100.f;

	/** Distancia maxima aceptada desde StartSpeedKmh hasta detenerse (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "1.0"))
	float MaxBrakingDistanceMeters = 45.f;

	/** Velocidad considerada "detenido" (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "0.1"))
	float StoppedSpeedKmh = 1.f;

	/** Tiempo maximo para alcanzar StartSpeedKmh (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "1.0"))
	float AccelerationTimeout = 25.f;

	/** Distancia maxima de recta disponible para acelerar (m); si se supera sin llegar a la velocidad, falla. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "10.0"))
	float MaxAccelerationDistanceMeters = 900.f;

	/** Tiempo de asentamiento antes de acelerar (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "0.0"))
	float SettleTime = 1.f;

	/** Correccion de rumbo para mantener la recta (0 = sin volante). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "0.0"))
	float HeadingCorrectionGain = 0.04f;

	/** Desvio lateral maximo aceptado durante el frenado (m) (estabilidad: no debe cruzarse). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking", meta = (ClampMin = "0.0"))
	float MaxLateralDeviationMeters = 3.f;

	/** Altura de spawn sobre el actor (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Braking")
	float SpawnHeightOffset = 60.f;

protected:
	//~ AAVFunctionalTestBase
	virtual void OnAVTestStart() override;
	virtual void TickTest(float DeltaSeconds) override;
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) override;
	//~

private:
	enum class EPhase : uint8 { Settling, Accelerating, Braking, Done };

	UPROPERTY(Transient)
	TObjectPtr<AAVVehicleBase> Vehicle;

	EPhase Phase = EPhase::Settling;
	FVector StartLocation = FVector::ZeroVector;
	FVector BrakeStartLocation = FVector::ZeroVector;
	FVector DriveDirection = FVector::ForwardVector;
	float DesiredYaw = 0.f;
	float PhaseTime = 0.f;
	float BrakeStartSpeedKmh = 0.f;
	float MaxLateralDeviationCm = 0.f;
};
