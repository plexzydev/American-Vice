// American Vice - definicion de vehiculo (P03).

#include "Definition/AVVehicleDefinition.h"

#include "AVLog.h"
#include "Tires/AVVehicleWheel.h"
#include "UObject/Package.h"

const FPrimaryAssetType UAVVehicleDefinition::PrimaryAssetType(FName(TEXT("AVVehicle")));

namespace AVVehicleDefinitionPrivate
{
	FAVDoorDefinition MakeDoor(FName Name, EAVVehicleSide Side, float EntryX)
	{
		FAVDoorDefinition Door;
		Door.DoorName = Name;
		Door.Side = Side;
		Door.DoorBone = Name;
		Door.DetachablePartId = Name;
		const bool bLeft = (Side == EAVVehicleSide::Left);
		// Se abre hacia afuera: positivo a la izquierda, negativo a la derecha (bisagra adelante, eje Z).
		Door.OpenAngleDeg = bLeft ? 60.f : -60.f;
		// Parado al costado mirando hacia la puerta (X adelante, Y derecha).
		Door.EntryLocalTransform = FTransform(FRotator(0.f, bLeft ? 90.f : -90.f, 0.f), FVector(EntryX, bLeft ? -150.f : 150.f, 0.f));
		Door.EntrySocket = NAME_None;
		return Door;
	}

	FAVSeatDefinition MakeSeat(FName Name, EAVSeatRole Role, int32 DoorIndex)
	{
		FAVSeatDefinition Seat;
		Seat.SeatName = Name;
		Seat.Role = Role;
		Seat.DoorIndex = DoorIndex;
		Seat.SeatSocket = Name;
		Seat.SeatOffset = FTransform::Identity;
		return Seat;
	}

	FAVWheelDefinition MakeWheel(FName Bone, bool bFront)
	{
		FAVWheelDefinition Wheel;
		Wheel.BoneName = Bone;
		Wheel.bFront = bFront;
		Wheel.AdditionalOffset = FVector::ZeroVector;
		if (bFront)
		{
			Wheel.WheelClass = UAVVehicleWheelFront::StaticClass();
		}
		else
		{
			Wheel.WheelClass = UAVVehicleWheelRear::StaticClass();
		}
		return Wheel;
	}
}

UAVVehicleDefinition::UAVVehicleDefinition()
{
	DisplayName = NSLOCTEXT("AVVehicles", "DefaultVehicleName", "Compact");

	LeftHandOnWheel = FTransform(FRotator::ZeroRotator, FVector(0.f, -18.f, 0.f));
	RightHandOnWheel = FTransform(FRotator::ZeroRotator, FVector(0.f, 18.f, 0.f));

	// Base: compacto de 4 ruedas y 2 plazas (coincide con el auto de prueba de P14).
	ApplyPresetForClass(EAVVehicleClass::Compact);
}

FPrimaryAssetId UAVVehicleDefinition::GetPrimaryAssetId() const
{
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		return Super::GetPrimaryAssetId();
	}
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

UAVVehicleDefinition* UAVVehicleDefinition::GetCodeDefault()
{
	static UAVVehicleDefinition* CodeDefault = nullptr;
	if (!CodeDefault)
	{
		CodeDefault = NewObject<UAVVehicleDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
		CodeDefault->AddToRoot();
	}
	return CodeDefault;
}

void UAVVehicleDefinition::ApplyClassPreset()
{
	ApplyPresetForClass(VehicleClass);
#if WITH_EDITOR
	Modify();
#endif
}

void UAVVehicleDefinition::SetupTorqueCurve(float PeakRPM, float LowTorqueNorm, float HighTorqueNorm)
{
	FRichCurve* Curve = EngineSetup.TorqueCurve.GetRichCurve();
	if (!Curve)
	{
		return;
	}
	const float MaxRPM = FMath::Max(EngineSetup.MaxRPM, 1000.f);
	const float Peak = FMath::Clamp(PeakRPM, 500.f, MaxRPM);
	Curve->Reset();
	Curve->AddKey(0.f, LowTorqueNorm);
	Curve->AddKey(Peak * 0.5f, FMath::Lerp(LowTorqueNorm, 1.f, 0.7f));
	Curve->AddKey(Peak, 1.f);
	Curve->AddKey(MaxRPM, HighTorqueNorm);
}

void UAVVehicleDefinition::SetupGears(const TArray<float>& ForwardRatios, float ReverseRatio, float FinalRatio, float ChangeUpRPM, float ChangeDownRPM, float GearChangeTime)
{
	TransmissionSetup.bUseAutomaticGears = true;
	TransmissionSetup.bUseAutoReverse = true;
	TransmissionSetup.ForwardGearRatios = ForwardRatios;
	TransmissionSetup.ReverseGearRatios.Reset();
	TransmissionSetup.ReverseGearRatios.Add(ReverseRatio);
	TransmissionSetup.FinalRatio = FinalRatio;
	TransmissionSetup.ChangeUpRPM = ChangeUpRPM;
	TransmissionSetup.ChangeDownRPM = ChangeDownRPM;
	TransmissionSetup.GearChangeTime = GearChangeTime;
	TransmissionSetup.TransmissionEfficiency = 0.9f;
}

void UAVVehicleDefinition::SetupDefaultCarLayout(int32 NumSeats)
{
	using namespace AVVehicleDefinitionPrivate;

	Wheels.Reset();
	Wheels.Add(MakeWheel(TEXT("wheel_fl"), true));
	Wheels.Add(MakeWheel(TEXT("wheel_fr"), true));
	Wheels.Add(MakeWheel(TEXT("wheel_rl"), false));
	Wheels.Add(MakeWheel(TEXT("wheel_rr"), false));

	Doors.Reset();
	Doors.Add(MakeDoor(TEXT("door_fl"), EAVVehicleSide::Left, 20.f));
	Doors.Add(MakeDoor(TEXT("door_fr"), EAVVehicleSide::Right, 20.f));

	Seats.Reset();
	Seats.Add(MakeSeat(TEXT("seat_fl"), EAVSeatRole::Driver, 0));
	Seats.Add(MakeSeat(TEXT("seat_fr"), EAVSeatRole::Passenger, 1));

	if (NumSeats >= 4)
	{
		Doors.Add(MakeDoor(TEXT("door_rl"), EAVVehicleSide::Left, -70.f));
		Doors.Add(MakeDoor(TEXT("door_rr"), EAVVehicleSide::Right, -70.f));
		Seats.Add(MakeSeat(TEXT("seat_rl"), EAVSeatRole::Passenger, 2));
		Seats.Add(MakeSeat(TEXT("seat_rr"), EAVSeatRole::Passenger, 3));
	}

	SteeringWheelBone = TEXT("steering_wheel");
	SteeringWheelLocalAxis = FVector(1.f, 0.f, 0.f);
	bUprightAssist = false;
	UprightLeanFromSteering = 0.f;
}

void UAVVehicleDefinition::SetupDefaultMotorcycleLayout()
{
	using namespace AVVehicleDefinitionPrivate;

	Wheels.Reset();
	Wheels.Add(MakeWheel(TEXT("wheel_f"), true));
	Wheels.Add(MakeWheel(TEXT("wheel_r"), false));

	// Sin puertas: el asiento tiene DoorIndex = INDEX_NONE (P13 usa un punto de subida lateral propio).
	Doors.Reset();
	Seats.Reset();
	Seats.Add(MakeSeat(TEXT("seat_driver"), EAVSeatRole::Driver, INDEX_NONE));

	SteeringWheelBone = TEXT("handlebar");
	SteeringWheelLocalAxis = FVector(0.f, 0.f, 1.f);
	bUprightAssist = true;
	UprightStiffness = 12.f;
	UprightDamping = 2.5f;
	UprightMaxAccel = 25.f;
	UprightLeanFromSteering = 0.6f;
	UprightMaxLeanDeg = 40.f;
}

void UAVVehicleDefinition::ApplyPresetForClass(EAVVehicleClass InClass)
{
	VehicleClass = InClass;

	// Comunes
	Assists = FAVVehicleAssistConfig();
	EngineSetup.EngineBrakeEffect = 0.05f;
	EngineSetup.EngineRevUpMOI = 5.f;
	EngineSetup.EngineRevDownRate = 600.f;
	DifferentialSetup.FrontRearSplit = 0.5f;
	InertiaTensorScale = FVector(1.f, 1.f, 1.f);
	DownforceCoefficient = 0.1f;
	bReverseAsBrake = true;
	CameraOffset = FVector(0.f, 0.f, 150.f);
	DoorOpenSpeedDegPerSec = 180.f;
	SteeringWheelMaxAngleDeg = 270.f;

	// Direccion de Chaos (X en MPH): suave, el limite fino lo da la ayuda de direccion.
	SteeringSetup.SteeringType = ESteeringType::AngleRatio;
	SteeringSetup.AngleRatio = 0.7f;
	if (FRichCurve* SteerCurve = SteeringSetup.SteeringCurve.GetRichCurve())
	{
		SteerCurve->Reset();
		SteerCurve->AddKey(0.f, 1.f);
		SteerCurve->AddKey(40.f, 0.85f);
		SteerCurve->AddKey(80.f, 0.65f);
		SteerCurve->AddKey(120.f, 0.5f);
	}

	switch (InClass)
	{
	case EAVVehicleClass::Sports:
		SetupDefaultCarLayout(2);
		Mass = 1350.f;
		DragCoefficient = 0.28f;
		DownforceCoefficient = 0.3f;
		ChassisWidth = 185.f;
		ChassisHeight = 120.f;
		MaxSpeedKmh = 260.f;
		EngineSetup.MaxTorque = 450.f;
		EngineSetup.MaxRPM = 7500.f;
		EngineSetup.EngineIdleRPM = 1000.f;
		SetupTorqueCurve(5500.f, 0.55f, 0.85f);
		SetupGears({ 3.0f, 2.1f, 1.6f, 1.25f, 1.0f, 0.82f }, 3.0f, 3.6f, 7000.f, 3500.f, 0.25f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::RearWheelDrive;
		Assists.TCSThrottleCut = 0.5f;
		Assists.CounterSteerAssist = 0.25f;
		Assists.StabilitySlipAngleDeg = 15.f;
		CameraArmLength = 600.f;
		break;

	case EAVVehicleClass::Muscle:
		SetupDefaultCarLayout(2);
		Mass = 1650.f;
		DragCoefficient = 0.36f;
		ChassisWidth = 190.f;
		ChassisHeight = 135.f;
		MaxSpeedKmh = 230.f;
		EngineSetup.MaxTorque = 600.f;
		EngineSetup.MaxRPM = 6000.f;
		EngineSetup.EngineIdleRPM = 800.f;
		SetupTorqueCurve(3500.f, 0.7f, 0.75f);
		SetupGears({ 2.7f, 1.9f, 1.35f, 1.0f }, 2.9f, 3.4f, 5500.f, 2500.f, 0.35f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::RearWheelDrive;
		Assists.TCSThrottleCut = 0.45f;
		Assists.CounterSteerAssist = 0.25f;
		Assists.StabilitySlipAngleDeg = 18.f;
		CameraArmLength = 620.f;
		break;

	case EAVVehicleClass::SUV:
		SetupDefaultCarLayout(4);
		Mass = 2100.f;
		DragCoefficient = 0.4f;
		ChassisWidth = 195.f;
		ChassisHeight = 175.f;
		MaxSpeedKmh = 185.f;
		EngineSetup.MaxTorque = 500.f;
		EngineSetup.MaxRPM = 5500.f;
		EngineSetup.EngineIdleRPM = 800.f;
		SetupTorqueCurve(3000.f, 0.7f, 0.7f);
		SetupGears({ 3.5f, 2.2f, 1.5f, 1.1f, 0.85f }, 3.4f, 3.9f, 5000.f, 2200.f, 0.4f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::AllWheelDrive;
		DifferentialSetup.FrontRearSplit = 0.5f;
		Assists.StabilityYawGain = 1.5f;
		Assists.StabilityMaxThrottleCut = 0.7f;
		CameraArmLength = 700.f;
		CameraOffset = FVector(0.f, 0.f, 180.f);
		break;

	case EAVVehicleClass::Truck:
		SetupDefaultCarLayout(2);
		Mass = 6000.f;
		DragCoefficient = 0.6f;
		DownforceCoefficient = 0.f;
		ChassisWidth = 250.f;
		ChassisHeight = 300.f;
		InertiaTensorScale = FVector(1.2f, 1.2f, 1.2f);
		MaxSpeedKmh = 120.f;
		EngineSetup.MaxTorque = 1400.f;
		EngineSetup.MaxRPM = 3200.f;
		EngineSetup.EngineIdleRPM = 700.f;
		EngineSetup.EngineRevUpMOI = 10.f;
		SetupTorqueCurve(1800.f, 0.75f, 0.7f);
		SetupGears({ 5.0f, 3.2f, 2.1f, 1.5f, 1.1f, 0.85f }, 5.0f, 4.5f, 2900.f, 1300.f, 0.6f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::RearWheelDrive;
		Assists.StabilityYawGain = 2.f;
		Assists.StabilityMaxYawRateDeg = 60.f;
		Assists.AirPitchTorque = 1.f;
		Assists.AirRollTorque = 1.f;
		DoorOpenSpeedDegPerSec = 140.f;
		SteeringWheelMaxAngleDeg = 540.f;
		CameraArmLength = 1000.f;
		CameraOffset = FVector(0.f, 0.f, 300.f);
		break;

	case EAVVehicleClass::Motorcycle:
		SetupDefaultMotorcycleLayout();
		Mass = 220.f;
		DragCoefficient = 0.5f;
		DownforceCoefficient = 0.f;
		ChassisWidth = 70.f;
		ChassisHeight = 120.f;
		MaxSpeedKmh = 220.f;
		EngineSetup.MaxTorque = 110.f;
		EngineSetup.MaxRPM = 10000.f;
		EngineSetup.EngineIdleRPM = 1300.f;
		EngineSetup.EngineRevUpMOI = 2.f;
		SetupTorqueCurve(7500.f, 0.5f, 0.8f);
		SetupGears({ 2.8f, 2.0f, 1.6f, 1.3f, 1.1f, 0.95f }, 2.8f, 3.0f, 9500.f, 4500.f, 0.2f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::RearWheelDrive;
		Assists.CounterSteerAssist = 0.f;
		Assists.StabilitySlipAngleDeg = 10.f;
		Assists.AirPitchTorque = 4.f;
		Assists.AirRollTorque = 0.f;
		SteeringWheelMaxAngleDeg = 35.f;
		CameraArmLength = 450.f;
		CameraOffset = FVector(0.f, 0.f, 120.f);
		break;

	case EAVVehicleClass::Compact:
	default:
		SetupDefaultCarLayout(2);
		Mass = 1200.f;
		DragCoefficient = 0.32f;
		ChassisWidth = 170.f;
		ChassisHeight = 145.f;
		MaxSpeedKmh = 170.f;
		EngineSetup.MaxTorque = 260.f;
		EngineSetup.MaxRPM = 6000.f;
		EngineSetup.EngineIdleRPM = 900.f;
		SetupTorqueCurve(3500.f, 0.6f, 0.75f);
		SetupGears({ 3.3f, 2.1f, 1.45f, 1.1f, 0.9f }, 3.2f, 3.9f, 5500.f, 2500.f, 0.35f);
		DifferentialSetup.DifferentialType = EVehicleDifferential::FrontWheelDrive;
		CameraArmLength = 550.f;
		break;
	}
}
