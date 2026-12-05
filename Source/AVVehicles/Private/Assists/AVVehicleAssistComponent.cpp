// American Vice - asistencias de conduccion (P03).

#include "Assists/AVVehicleAssistComponent.h"

#include "AVLog.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"
#include "Tires/AVTireModelComponent.h"

namespace AVAssistPrivate
{
	// cm/s -> km/h
	constexpr float CmSToKmh = 0.036f;
	// Banda (km/h) en la que el limitador de velocidad reduce el acelerador
	constexpr float SpeedLimiterBandKmh = 6.f;
	// Velocidad minima (cm/s) para calcular deriva
	constexpr float MinSpeedForDriftCmS = 300.f;
}

UAVVehicleAssistComponent::UAVVehicleAssistComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	// Por defecto todas habilitadas hasta que InitializeAssists aplique la config.
	EnabledMask = static_cast<uint8>((1u << AVNumVehicleAssists) - 1u);
}

void UAVVehicleAssistComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UAVVehicleAssistComponent, EnabledMask);
}

void UAVVehicleAssistComponent::InitializeAssists(UChaosWheeledVehicleMovementComponent* InMovement, UAVTireModelComponent* InTires, const FAVVehicleAssistConfig& InConfig)
{
	Movement = InMovement;
	Tires = InTires;
	Config = InConfig;
	bInitialized = true;
	bWarnedMissingMovement = false;

	// La mascara inicial sale de la definicion; solo la autoridad la fija (los clientes la reciben replicada).
	const AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority())
	{
		uint8 NewMask = 0;
		NewMask |= Config.bABS ? AssistBit(EAVVehicleAssist::ABS) : 0;
		NewMask |= Config.bTractionControl ? AssistBit(EAVVehicleAssist::TractionControl) : 0;
		NewMask |= Config.bStability ? AssistBit(EAVVehicleAssist::Stability) : 0;
		NewMask |= Config.bSteeringAssist ? AssistBit(EAVVehicleAssist::SteeringAssist) : 0;
		NewMask |= Config.bAirControl ? AssistBit(EAVVehicleAssist::AirControl) : 0;
		EnabledMask = NewMask;
	}

	ResetAssistState();
	ApplyChaosWheelAssists();
}

void UAVVehicleAssistComponent::ResetAssistState()
{
	ActiveMask = 0;
	ABSPhase = 0.f;
	TCSCutAlpha = 0.f;
	SmoothedSteering = 0.f;
	AirYawInput = 0.f;
	LastDriftAngleDeg = 0.f;
}

void UAVVehicleAssistComponent::SetMaxSpeedKmh(float InMaxSpeedKmh)
{
	MaxSpeedKmh = FMath::Max(0.f, InMaxSpeedKmh);
}

bool UAVVehicleAssistComponent::IsAssistEnabled(EAVVehicleAssist Assist) const
{
	return (EnabledMask & AssistBit(Assist)) != 0;
}

bool UAVVehicleAssistComponent::IsAssistActive(EAVVehicleAssist Assist) const
{
	return (ActiveMask & AssistBit(Assist)) != 0;
}

void UAVVehicleAssistComponent::SetAssistEnabled(EAVVehicleAssist Assist, bool bEnabled)
{
	if (static_cast<int32>(Assist) >= AVNumVehicleAssists)
	{
		return;
	}

	const AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority())
	{
		SetAssistEnabledLocal(Assist, bEnabled);
		return;
	}

	// Cliente: prediccion local + pedido al servidor (solo llega si somos duenos del vehiculo).
	SetAssistEnabledLocal(Assist, bEnabled);
	if (Owner->GetLocalRole() == ROLE_AutonomousProxy)
	{
		ServerSetAssistEnabled(Assist, bEnabled);
	}
}

bool UAVVehicleAssistComponent::ServerSetAssistEnabled_Validate(EAVVehicleAssist Assist, bool bEnabled)
{
	return static_cast<int32>(Assist) < AVNumVehicleAssists;
}

void UAVVehicleAssistComponent::ServerSetAssistEnabled_Implementation(EAVVehicleAssist Assist, bool bEnabled)
{
	SetAssistEnabledLocal(Assist, bEnabled);
}

void UAVVehicleAssistComponent::SetAssistEnabledLocal(EAVVehicleAssist Assist, bool bEnabled)
{
	const uint8 OldMask = EnabledMask;
	if (bEnabled)
	{
		EnabledMask |= AssistBit(Assist);
	}
	else
	{
		EnabledMask &= static_cast<uint8>(~AssistBit(Assist));
	}

	if (OldMask != EnabledMask)
	{
		if (!bEnabled)
		{
			ActiveMask &= static_cast<uint8>(~AssistBit(Assist));
		}
		ApplyChaosWheelAssists();
	}
}

void UAVVehicleAssistComponent::OnRep_EnabledMask()
{
	ActiveMask &= EnabledMask;
	ApplyChaosWheelAssists();
}

void UAVVehicleAssistComponent::ApplyChaosWheelAssists()
{
	UChaosWheeledVehicleMovementComponent* Move = Movement;
	if (!Move)
	{
		return;
	}

	const bool bChaosABS = Config.bUseChaosWheelABSAndTCS && IsAssistEnabled(EAVVehicleAssist::ABS);
	const bool bChaosTCS = Config.bUseChaosWheelABSAndTCS && IsAssistEnabled(EAVVehicleAssist::TractionControl);
	const int32 NumWheels = Move->Wheels.Num();
	for (int32 WheelIndex = 0; WheelIndex < NumWheels; ++WheelIndex)
	{
		if (!Move->Wheels[WheelIndex])
		{
			continue;
		}
		Move->SetABSEnabled(WheelIndex, bChaosABS);
		Move->SetTractionControlEnabled(WheelIndex, bChaosTCS);
	}
}

float UAVVehicleAssistComponent::GetMaxSlip(bool bDrivenWheelsOnly, float ForwardSpeedCmS) const
{
	if (Tires)
	{
		return FMath::Abs(Tires->GetMaxSlipRatio(bDrivenWheelsOnly));
	}

	// Estimacion sin P01: diferencia de velocidad rueda/suelo relativa a la velocidad del vehiculo.
	float MaxSlip = 0.f;
	if (const UChaosWheeledVehicleMovementComponent* Move = Movement)
	{
		const int32 NumStatus = Move->GetNumWheels();
		const float SpeedRef = FMath::Max(FMath::Abs(ForwardSpeedCmS), 200.f);
		for (int32 WheelIndex = 0; WheelIndex < NumStatus; ++WheelIndex)
		{
			if (bDrivenWheelsOnly)
			{
				const UChaosVehicleWheel* Wheel = Move->Wheels.IsValidIndex(WheelIndex) ? Move->Wheels[WheelIndex].Get() : nullptr;
				if (!Wheel || !Wheel->bAffectedByEngine)
				{
					continue;
				}
			}

			const FWheelStatus& Status = Move->GetWheelState(WheelIndex);
			if (Status.bInContact)
			{
				MaxSlip = FMath::Max(MaxSlip, FMath::Abs(Status.SlipMagnitude) / SpeedRef);
			}
		}
	}
	return MaxSlip;
}

FAVVehicleInputState UAVVehicleAssistComponent::ProcessInput(const FAVVehicleInputState& RawInput, float DeltaSeconds)
{
	using namespace AVAssistPrivate;

	FAVVehicleInputState Out = RawInput;
	Out.Throttle = FMath::Clamp(Out.Throttle, 0.f, 1.f);
	Out.Brake = FMath::Clamp(Out.Brake, 0.f, 1.f);
	Out.Steering = FMath::Clamp(Out.Steering, -1.f, 1.f);
	Out.AirPitch = FMath::Clamp(Out.AirPitch, -1.f, 1.f);
	Out.AirRoll = FMath::Clamp(Out.AirRoll, -1.f, 1.f);

	ActiveMask = 0;
	AirYawInput = 0.f;

	UChaosWheeledVehicleMovementComponent* Move = Movement;
	const AActor* Owner = GetOwner();
	if (!Move || !Owner)
	{
		if (!bWarnedMissingMovement)
		{
			bWarnedMissingMovement = true;
			UE_LOG(LogAVVehicles, Warning, TEXT("UAVVehicleAssistComponent en %s sin movimiento: asistencias inactivas (llamar InitializeAssists)."),
				*GetNameSafe(Owner));
		}
		SmoothedSteering = Out.Steering;
		return Out;
	}

	const float Dt = FMath::Max(DeltaSeconds, 0.f);

	// ---- Estado del vehiculo ----
	const float ForwardSpeedCmS = Move->GetForwardSpeed();
	const float ForwardKmh = ForwardSpeedCmS * CmSToKmh;

	int32 NumWheels = Move->GetNumWheels();
	int32 NumInContact = 0;
	for (int32 WheelIndex = 0; WheelIndex < NumWheels; ++WheelIndex)
	{
		if (Move->GetWheelState(WheelIndex).bInContact)
		{
			++NumInContact;
		}
	}
	const bool bAirborne = NumWheels > 0 && NumInContact == 0;

	const FTransform& ActorTM = Owner->GetActorTransform();
	const FVector LocalVelocity = ActorTM.InverseTransformVectorNoScale(Owner->GetVelocity());
	const float PlanarSpeed = FVector2D(LocalVelocity.X, LocalVelocity.Y).Size();
	float DriftAngleDeg = 0.f;
	if (PlanarSpeed > MinSpeedForDriftCmS && LocalVelocity.X > 0.f)
	{
		DriftAngleDeg = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
	LastDriftAngleDeg = DriftAngleDeg;

	float YawRateDeg = 0.f;
	if (const UPrimitiveComponent* Prim = Move->UpdatedPrimitive)
	{
		YawRateDeg = FVector::DotProduct(Prim->GetPhysicsAngularVelocityInDegrees(), ActorTM.GetUnitAxis(EAxis::Z));
	}

	// ---- Ayuda de direccion ----
	float TargetSteering = Out.Steering;
	if (IsAssistEnabled(EAVVehicleAssist::SteeringAssist) && !bAirborne)
	{
		const FRichCurve* LimitCurve = Config.SteeringLimitBySpeedKmh.GetRichCurveConst();
		if (LimitCurve && LimitCurve->GetNumKeys() > 0)
		{
			const float Limit = FMath::Clamp(LimitCurve->Eval(FMath::Abs(ForwardKmh), 1.f), 0.05f, 1.f);
			if (FMath::Abs(TargetSteering) > Limit)
			{
				TargetSteering = FMath::Clamp(TargetSteering, -Limit, Limit);
				ActiveMask |= AssistBit(EAVVehicleAssist::SteeringAssist);
			}
		}

		// Contravolante: llevar las ruedas hacia la direccion de la velocidad cuando la cola se escapa.
		const bool bHandbrakeDrift = Out.bHandbrake;
		if (!bHandbrakeDrift && Config.CounterSteerAssist > 0.f && ForwardKmh > Config.CounterSteerMinSpeedKmh)
		{
			const float Excess = FMath::Abs(DriftAngleDeg) - Config.CounterSteerStartAngleDeg;
			if (Excess > 0.f)
			{
				const float Amount = FMath::Clamp(Excess / FMath::Max(Config.CounterSteerRangeDeg, 1.f), 0.f, 1.f) * Config.CounterSteerAssist;
				TargetSteering = FMath::Clamp(TargetSteering + FMath::Sign(DriftAngleDeg) * Amount, -1.f, 1.f);
				ActiveMask |= AssistBit(EAVVehicleAssist::SteeringAssist);
			}
		}

		// Retorno al centro suavizado (teclado). Al aumentar el giro se responde directo.
		const bool bReturning = FMath::Abs(TargetSteering) < FMath::Abs(SmoothedSteering) || (TargetSteering * SmoothedSteering) < 0.f;
		if (bReturning && Config.SteeringReturnSpeed > 0.f)
		{
			SmoothedSteering = FMath::FInterpConstantTo(SmoothedSteering, TargetSteering, Dt, Config.SteeringReturnSpeed);
		}
		else
		{
			SmoothedSteering = TargetSteering;
		}
		Out.Steering = FMath::Clamp(SmoothedSteering, -1.f, 1.f);
	}
	else
	{
		SmoothedSteering = Out.Steering;
	}

	// ---- Control de traccion ----
	if (IsAssistEnabled(EAVVehicleAssist::TractionControl) && !bAirborne && Out.Throttle > 0.05f
		&& !(Config.bTCSOffWithHandbrake && Out.bHandbrake))
	{
		const float Slip = GetMaxSlip(true, ForwardSpeedCmS);
		if (Slip > Config.TCSSlipThreshold)
		{
			TCSCutAlpha = FMath::FInterpConstantTo(TCSCutAlpha, 1.f, Dt, Config.TCSEngageSpeed);
		}
		else
		{
			TCSCutAlpha = FMath::FInterpConstantTo(TCSCutAlpha, 0.f, Dt, Config.TCSRecoverySpeed);
		}
	}
	else
	{
		TCSCutAlpha = FMath::FInterpConstantTo(TCSCutAlpha, 0.f, Dt, FMath::Max(Config.TCSRecoverySpeed, 0.1f) * 2.f);
	}
	if (TCSCutAlpha > KINDA_SMALL_NUMBER)
	{
		Out.Throttle *= 1.f - FMath::Clamp(Config.TCSThrottleCut, 0.f, 1.f) * TCSCutAlpha;
		if (TCSCutAlpha > 0.05f && RawInput.Throttle > 0.05f)
		{
			ActiveMask |= AssistBit(EAVVehicleAssist::TractionControl);
		}
	}

	// ---- ABS ----
	if (IsAssistEnabled(EAVVehicleAssist::ABS) && !bAirborne && Out.Brake > 0.05f && ForwardKmh > Config.ABSMinSpeedKmh)
	{
		const float Slip = GetMaxSlip(false, ForwardSpeedCmS);
		if (Slip > Config.ABSSlipThreshold)
		{
			ABSPhase += Dt * FMath::Max(Config.ABSPulseHz, 1.f);
			ABSPhase -= FMath::FloorToFloat(ABSPhase);
			if (ABSPhase < 0.5f)
			{
				Out.Brake *= FMath::Clamp(Config.ABSReleaseBrakeScale, 0.f, 1.f);
			}
			ActiveMask |= AssistBit(EAVVehicleAssist::ABS);
		}
		else
		{
			ABSPhase = 0.f;
		}
	}
	else
	{
		ABSPhase = 0.f;
	}

	// ---- Estabilidad: corte de acelerador ante sobreviraje / guinada excesiva ----
	if (IsAssistEnabled(EAVVehicleAssist::Stability) && !bAirborne && ForwardKmh > Config.StabilityMinSpeedKmh
		&& !(Config.bStabilityOffWithHandbrake && Out.bHandbrake))
	{
		const float SlipExcess = (FMath::Abs(DriftAngleDeg) - Config.StabilitySlipAngleDeg) / FMath::Max(Config.StabilitySlipRangeDeg, 1.f);
		const float YawExcess = (FMath::Abs(YawRateDeg) - Config.StabilityMaxYawRateDeg) / FMath::Max(Config.StabilityMaxYawRateDeg, 1.f);
		const float Intervention = FMath::Clamp(FMath::Max(SlipExcess, YawExcess) * Config.StabilityYawGain, 0.f, 1.f);
		if (Intervention > 0.f)
		{
			Out.Throttle *= 1.f - Intervention * FMath::Clamp(Config.StabilityMaxThrottleCut, 0.f, 1.f);
			ActiveMask |= AssistBit(EAVVehicleAssist::Stability);
		}
	}

	// ---- Ayuda en el aire (TorqueControl de Chaos; la entrada se replica) ----
	if (bAirborne && IsAssistEnabled(EAVVehicleAssist::AirControl))
	{
		Out.AirPitch *= Config.bInvertAirPitch ? -1.f : 1.f;
		Out.AirRoll *= Config.bInvertAirRoll ? -1.f : 1.f;

		const float YawRateRad = FMath::DegreesToRadians(YawRateDeg);
		AirYawInput = FMath::Clamp(-Config.AirYawDamping * YawRateRad / FMath::Max(Config.AirYawMaxAccel, 0.01f), -1.f, 1.f);

		if (!FMath::IsNearlyZero(Out.AirPitch) || !FMath::IsNearlyZero(Out.AirRoll) || FMath::Abs(AirYawInput) > 0.05f)
		{
			ActiveMask |= AssistBit(EAVVehicleAssist::AirControl);
		}
	}
	else
	{
		Out.AirPitch = 0.f;
		Out.AirRoll = 0.f;
	}

	// ---- Limitador de velocidad (siempre activo si MaxSpeedKmh > 0) ----
	if (MaxSpeedKmh > 0.f && ForwardKmh > MaxSpeedKmh - SpeedLimiterBandKmh)
	{
		const float Scale = FMath::Clamp((MaxSpeedKmh - ForwardKmh) / SpeedLimiterBandKmh, 0.f, 1.f);
		Out.Throttle *= Scale;
	}

	return Out;
}
