// American Vice - prueba funcional de curva (no vuelca) (P19).

#include "Tests/AVFT_VehicleCornering.h"
#include "Tests/AVTestHelpers.h"
#include "Base/AVVehicleBase.h"
#include "Dynamics/AVVehicleDynamicsComponent.h"
#include "AVVehicleTypes.h"
#include "AVLog.h"

AAVFT_VehicleCornering::AAVFT_VehicleCornering(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Description = TEXT("Sigue un circulo de RadiusMeters a SpeedKmh y verifica que el rol no supera MaxRollDeg, que no vuelca y que no levanta ruedas mas de lo tolerado.");
	TimeLimit = 60.f;
}

void AAVFT_VehicleCornering::OnAVTestStart()
{
	Phase = EPhase::Settling;
	PhaseTime = 0.f;
	MaxRollMeasured = 0.f;
	MaxRadialDeviationCm = 0.f;
	SumSpeedKmh = 0.f;
	MeasuredFrames = 0;
	WheelLiftFrames = 0;

	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
	CircleCenter = GetActorLocation() + (bTurnRight ? Right : -Right) * (RadiusMeters * 100.f);

	const FTransform SpawnTransform(FRotator(0.f, Forward.Rotation().Yaw, 0.f), GetActorLocation() + FVector(0.f, 0.f, SpawnHeightOffset));
	Vehicle = SpawnTestVehicle(SpawnTransform, true);

	FString Reason;
	if (!FAVTestHelpers::HasDrivableVehicleContent(Vehicle, Reason))
	{
		SkipTest(Reason);
		return;
	}
	FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f);
}

void AAVFT_VehicleCornering::DriveAlongCircle(float TargetKmh)
{
	const FVector Location = Vehicle->GetActorLocation();
	FVector Rel = Location - CircleCenter;
	Rel.Z = 0.f;
	const float RadiusCm = RadiusMeters * 100.f;
	if (Rel.IsNearlyZero())
	{
		Rel = FVector(RadiusCm, 0.f, 0.f);
	}

	// Sentido de giro segun hacia donde mira el auto (cruz 2D radio x frente).
	const FVector Forward = Vehicle->GetActorForwardVector();
	const float Cross = Rel.X * Forward.Y - Rel.Y * Forward.X;
	const float Direction = Cross >= 0.f ? 1.f : -1.f;

	const float Theta = FMath::Atan2(Rel.Y, Rel.X);
	const float AheadTheta = Theta + Direction * ((LookAheadMeters * 100.f) / FMath::Max(RadiusCm, 1.f));
	const FVector Target = CircleCenter + FVector(FMath::Cos(AheadTheta), FMath::Sin(AheadTheta), 0.f) * RadiusCm;

	const float Steering = FAVTestHelpers::ComputeSteeringToward(Vehicle, FVector(Target.X, Target.Y, Location.Z), MaxSteerAngleDeg);

	float Throttle = 0.f;
	float Brake = 0.f;
	FAVTestHelpers::ComputeSpeedControl(Vehicle->GetTelemetry().SpeedKmh, TargetKmh, SpeedGain, Throttle, Brake);
	FAVTestHelpers::DriveVehicle(Vehicle, Throttle, Brake, Steering);
}

void AAVFT_VehicleCornering::TickTest(float DeltaSeconds)
{
	if (!IsValid(Vehicle))
	{
		FailTest(TEXT("El vehiculo de prueba desaparecio durante la prueba."));
		return;
	}

	PhaseTime += DeltaSeconds;
	const FAVVehicleTelemetry Telemetry = Vehicle->GetTelemetry();
	const bool bUpsideDown = Telemetry.bIsUpsideDown || (Vehicle->GetDynamics() && Vehicle->GetDynamics()->IsUpsideDown());
	const float RollDeg = FMath::Abs(FRotator::NormalizeAxis(Vehicle->GetActorRotation().Roll));

	if (bUpsideDown)
	{
		RecordMetric(TEXT("MaxRollDeg"), FMath::Max(MaxRollMeasured, RollDeg));
		FailTest(FString::Printf(TEXT("El vehiculo volco en la curva (radio %.0f m, %.1f km/h)."), RadiusMeters, Telemetry.SpeedKmh));
		return;
	}
	if (Phase != EPhase::Settling && RollDeg > MaxRollDeg)
	{
		RecordMetric(TEXT("MaxRollDeg"), RollDeg);
		FailTest(FString::Printf(TEXT("Rol %.1f grados > %.1f permitidos a %.1f km/h."), RollDeg, MaxRollDeg, Telemetry.SpeedKmh));
		return;
	}

	switch (Phase)
	{
	case EPhase::Settling:
	{
		FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f);
		if (PhaseTime >= 1.f)
		{
			Phase = EPhase::SpeedingUp;
			PhaseTime = 0.f;
		}
		break;
	}
	case EPhase::SpeedingUp:
	{
		DriveAlongCircle(SpeedKmh);
		MaxRollMeasured = FMath::Max(MaxRollMeasured, RollDeg);
		if (Telemetry.SpeedKmh >= SpeedKmh - SpeedToleranceKmh)
		{
			RecordMetric(TEXT("TimeToSpeedSeconds"), PhaseTime);
			Phase = EPhase::Measuring;
			PhaseTime = 0.f;
		}
		else if (PhaseTime > SpeedUpTimeout)
		{
			FailTest(FString::Printf(TEXT("No alcanzo %.0f km/h en la curva (llego a %.1f km/h en %.1f s)."), SpeedKmh, Telemetry.SpeedKmh, PhaseTime));
		}
		break;
	}
	case EPhase::Measuring:
	{
		DriveAlongCircle(SpeedKmh);

		++MeasuredFrames;
		SumSpeedKmh += Telemetry.SpeedKmh;
		MaxRollMeasured = FMath::Max(MaxRollMeasured, RollDeg);
		if (Telemetry.NumWheels > 0 && Telemetry.NumWheelsOnGround < FMath::Min(3, Telemetry.NumWheels))
		{
			++WheelLiftFrames;
		}
		const float RadialCm = FMath::Abs(FVector::Dist2D(Vehicle->GetActorLocation(), CircleCenter) - RadiusMeters * 100.f);
		MaxRadialDeviationCm = FMath::Max(MaxRadialDeviationCm, RadialCm);

		if (PhaseTime >= MeasureDuration)
		{
			Phase = EPhase::Done;
			const float AvgSpeed = MeasuredFrames > 0 ? SumSpeedKmh / MeasuredFrames : 0.f;
			const float LiftFraction = MeasuredFrames > 0 ? static_cast<float>(WheelLiftFrames) / MeasuredFrames : 0.f;
			const float RadialMeters = MaxRadialDeviationCm / 100.f;

			RecordMetric(TEXT("MaxRollDeg"), MaxRollMeasured);
			RecordMetric(TEXT("AvgSpeedKmh"), AvgSpeed);
			RecordMetric(TEXT("WheelLiftFraction"), LiftFraction);
			RecordMetric(TEXT("MaxRadialDeviationMeters"), RadialMeters);

			AddInfo(FString::Printf(TEXT("Curva radio %.0f m a %.1f km/h prom: rol max %.1f grados, ruedas levantadas %.0f%%, desvio %.2f m."),
				RadiusMeters, AvgSpeed, MaxRollMeasured, LiftFraction * 100.f, RadialMeters));

			if (RadialMeters > WarnRadialDeviationMeters)
			{
				AddWarning(FString::Printf(TEXT("Desvio radial %.2f m (> %.2f m): el auto subvira/sobrevira mucho a esta velocidad."), RadialMeters, WarnRadialDeviationMeters));
			}
			if (AvgSpeed < SpeedKmh - 2.f * SpeedToleranceKmh)
			{
				AddWarning(FString::Printf(TEXT("Velocidad promedio %.1f km/h por debajo del objetivo %.1f km/h."), AvgSpeed, SpeedKmh));
			}

			if (LiftFraction > MaxWheelLiftFraction)
			{
				FailTest(FString::Printf(TEXT("Levanto ruedas el %.0f%% del tiempo (max %.0f%%): al borde del vuelco."), LiftFraction * 100.f, MaxWheelLiftFraction * 100.f));
			}
			else
			{
				PassTest(FString::Printf(TEXT("Curva OK: rol max %.1f grados (max %.1f)."), MaxRollMeasured, MaxRollDeg));
			}
		}
		break;
	}
	default:
		break;
	}
}

void AAVFT_VehicleCornering::OnAVTestFinished(EFunctionalTestResult TestResult)
{
	if (IsValid(Vehicle))
	{
		FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 1.f, 0.f, true);
	}
	Vehicle = nullptr;
}
