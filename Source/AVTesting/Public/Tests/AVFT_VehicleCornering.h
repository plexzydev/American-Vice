// American Vice - prueba funcional: el auto no vuelca en una curva normal (P19).
// Coloca el actor en el borde del skidpad (frente = direccion de manejo). El centro del circulo queda a la
// derecha (o izquierda) a RadiusMeters. El vehiculo sigue el circulo a SpeedKmh y se mide rol, ruedas en el piso y desvio.

#pragma once

#include "CoreMinimal.h"
#include "Tests/AVFunctionalTestBase.h"
#include "AVFT_VehicleCornering.generated.h"

class AAVVehicleBase;

UCLASS(Blueprintable)
class AVTESTING_API AAVFT_VehicleCornering : public AAVFunctionalTestBase
{
	GENERATED_BODY()

public:
	AAVFT_VehicleCornering(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "5.0"))
	float RadiusMeters = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "5.0"))
	float SpeedKmh = 60.f;

	/** Rol maximo aceptado (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "1.0"))
	float MaxRollDeg = 35.f;

	/** Girar a la derecha (centro a la derecha del actor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering")
	bool bTurnRight = true;

	/** Tiempo para alcanzar la velocidad siguiendo el circulo (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "1.0"))
	float SpeedUpTimeout = 20.f;

	/** Tiempo de medicion sostenida a velocidad (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "1.0"))
	float MeasureDuration = 10.f;

	/** Tolerancia de velocidad para empezar a medir (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "0.5"))
	float SpeedToleranceKmh = 4.f;

	/** Angulo de direccion maximo usado por el controlador (grados de rueda ~ Steering=1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "5.0"))
	float MaxSteerAngleDeg = 35.f;

	/** Distancia de anticipacion sobre el circulo (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "1.0"))
	float LookAheadMeters = 10.f;

	/** Ganancia del control de velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "0.01"))
	float SpeedGain = 0.15f;

	/** Fraccion maxima del tiempo medido con menos de 3 ruedas en el piso (levantar rueda tolerado brevemente). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxWheelLiftFraction = 0.2f;

	/** Desvio radial que genera aviso (m). No falla: es calidad del controlador/agarre. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering", meta = (ClampMin = "0.0"))
	float WarnRadialDeviationMeters = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Cornering")
	float SpawnHeightOffset = 60.f;

protected:
	//~ AAVFunctionalTestBase
	virtual void OnAVTestStart() override;
	virtual void TickTest(float DeltaSeconds) override;
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) override;
	//~

private:
	enum class EPhase : uint8 { Settling, SpeedingUp, Measuring, Done };

	void DriveAlongCircle(float TargetKmh);

	UPROPERTY(Transient)
	TObjectPtr<AAVVehicleBase> Vehicle;

	EPhase Phase = EPhase::Settling;
	FVector CircleCenter = FVector::ZeroVector;
	float PhaseTime = 0.f;
	float MaxRollMeasured = 0.f;
	float MaxRadialDeviationCm = 0.f;
	float SumSpeedKmh = 0.f;
	int32 MeasuredFrames = 0;
	int32 WheelLiftFrames = 0;
};
