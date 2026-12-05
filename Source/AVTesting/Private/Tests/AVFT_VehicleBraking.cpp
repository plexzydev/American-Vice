// American Vice - prueba funcional de frenado (P19).

#include "Tests/AVFT_VehicleBraking.h"
#include "Tests/AVTestHelpers.h"
#include "Base/AVVehicleBase.h"
#include "Dynamics/AVVehicleDynamicsComponent.h"
#include "AVVehicleTypes.h"
#include "AVLog.h"

AAVFT_VehicleBraking::AAVFT_VehicleBraking(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Description = TEXT("Acelera en recta hasta StartSpeedKmh, frena a fondo y verifica que se detiene dentro de MaxBrakingDistanceMeters sin desviarse ni volcar.");
	TimeLimit = 60.f;
}

void AAVFT_VehicleBraking::OnAVTestStart()
{
	Phase = EPhase::Settling;
	PhaseTime = 0.f;
	MaxLateralDeviationCm = 0.f;
	BrakeStartSpeedKmh = 0.f;

	DriveDirection = GetActorForwardVector().GetSafeNormal2D();
	if (DriveDirection.IsNearlyZero())
	{
		DriveDirection = FVector::ForwardVector;
	}
	DesiredYaw = DriveDirection.Rotation().Yaw;

	const FTransform SpawnTransform(FRotator(0.f, DesiredYaw, 0.f), GetActorLocation() + FVector(0.f, 0.f, SpawnHeightOffset));
	Vehicle = SpawnTestVehicle(SpawnTransform, true);

	FString Reason;
	if (!FAVTestHelpers::HasDrivableVehicleContent(Vehicle, Reason))
	{
		SkipTest(Reason);
		return;
	}

	StartLocation = Vehicle->GetActorLocation();
	FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f);
}

void AAVFT_VehicleBraking::TickTest(float DeltaSeconds)
{
	if (!IsValid(Vehicle))
	{
		FailTest(TEXT("El vehiculo de prueba desaparecio durante la prueba."));
		return;
	}

	PhaseTime += DeltaSeconds;
	const FAVVehicleTelemetry Telemetry = Vehicle->GetTelemetry();
	const float SpeedKmh = Telemetry.SpeedKmh;
	const bool bUpsideDown = Telemetry.bIsUpsideDown || (Vehicle->GetDynamics() && Vehicle->GetDynamics()->IsUpsideDown());

	if (bUpsideDown)
	{
		FailTest(FString::Printf(TEXT("El vehiculo volco durante la fase %d (%.1f km/h)."), static_cast<int32>(Phase), SpeedKmh));
		return;
	}

	const float Steering = FAVTestHelpers::ComputeSteeringForHeading(Vehicle, DesiredYaw, HeadingCorrectionGain);

	switch (Phase)
	{
	case EPhase::Settling:
	{
		FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f);
		if (PhaseTime >= SettleTime)
		{
			StartLocation = Vehicle->GetActorLocation();
			Phase = EPhase::Accelerating;
			PhaseTime = 0.f;
		}
		break;
	}
	case EPhase::Accelerating:
	{
		FAVTestHelpers::DriveVehicle(Vehicle, 1.f, 0.f, Steering);

		const float DistanceMeters = FVector::Dist2D(Vehicle->GetActorLocation(), StartLocation) / 100.f;
		if (SpeedKmh >= StartSpeedKmh)
		{
			BrakeStartLocation = Vehicle->GetActorLocation();
			BrakeStartSpeedKmh = SpeedKmh;
			RecordMetric(TEXT("TimeToStartSpeedSeconds"), PhaseTime);
			RecordMetric(TEXT("AccelerationDistanceMeters"), DistanceMeters);
			Phase = EPhase::Braking;
			PhaseTime = 0.f;
			FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 1.f, Steering);
		}
		else if (PhaseTime > AccelerationTimeout || DistanceMeters > MaxAccelerationDistanceMeters)
		{
			FailTest(FString::Printf(TEXT("No alcanzo %.0f km/h (llego a %.1f km/h en %.1f s / %.0f m)."), StartSpeedKmh, SpeedKmh, PhaseTime, DistanceMeters));
		}
		break;
	}
	case EPhase::Braking:
	{
		// Freno a fondo, sin acelerador. Solo correccion de rumbo leve (el ABS de P03 hace el resto).
		FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 1.f, Steering);

		// Desvio lateral respecto a la linea recta de manejo.
		const FVector Offset = Vehicle->GetActorLocation() - BrakeStartLocation;
		const FVector Lateral = Offset - DriveDirection * FVector::DotProduct(Offset, DriveDirection);
		MaxLateralDeviationCm = FMath::Max(MaxLateralDeviationCm, static_cast<float>(Lateral.Size2D()));

		// Detenido (o empezando a ir en reversa: Brake con el auto quieto es reversa).
		if (SpeedKmh <= StoppedSpeedKmh || Telemetry.ForwardSpeedKmh < 0.f)
		{
			Phase = EPhase::Done;
			FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f, true);

			const float BrakingDistanceMeters = FVector::DotProduct(Vehicle->GetActorLocation() - BrakeStartLocation, DriveDirection) / 100.f;
			const float LateralMeters = MaxLateralDeviationCm / 100.f;
			RecordMetric(TEXT("BrakeStartSpeedKmh"), BrakeStartSpeedKmh);
			RecordMetric(TEXT("BrakingDistanceMeters"), BrakingDistanceMeters);
			RecordMetric(TEXT("BrakingTimeSeconds"), PhaseTime);
			RecordMetric(TEXT("MaxLateralDeviationMeters"), LateralMeters);

			AddInfo(FString::Printf(TEXT("Frenado desde %.1f km/h: %.2f m en %.2f s, desvio lateral %.2f m."),
				BrakeStartSpeedKmh, BrakingDistanceMeters, PhaseTime, LateralMeters));

			if (BrakingDistanceMeters > MaxBrakingDistanceMeters)
			{
				FailTest(FString::Printf(TEXT("Distancia de frenado %.2f m > %.2f m permitidos (desde %.1f km/h)."), BrakingDistanceMeters, MaxBrakingDistanceMeters, BrakeStartSpeedKmh));
			}
			else if (LateralMeters > MaxLateralDeviationMeters)
			{
				FailTest(FString::Printf(TEXT("Desvio lateral al frenar %.2f m > %.2f m (inestable)."), LateralMeters, MaxLateralDeviationMeters));
			}
			else
			{
				PassTest(FString::Printf(TEXT("Frenado OK: %.2f m (max %.2f m)."), BrakingDistanceMeters, MaxBrakingDistanceMeters));
			}
		}
		else if (PhaseTime > 15.f)
		{
			FailTest(FString::Printf(TEXT("No se detuvo tras 15 s de freno (%.1f km/h)."), SpeedKmh));
		}
		break;
	}
	default:
		break;
	}
}

void AAVFT_VehicleBraking::OnAVTestFinished(EFunctionalTestResult TestResult)
{
	if (IsValid(Vehicle))
	{
		FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f, true);
	}
	Vehicle = nullptr;
}
