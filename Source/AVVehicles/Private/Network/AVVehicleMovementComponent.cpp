// American Vice - P04 Red de vehiculos: componente de movimiento Chaos extendido.

#include "Network/AVVehicleMovementComponent.h"
#include "Network/AVVehicleNetSettings.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "UObject/Class.h"

namespace AVVehicleNet
{
	// Nombre del RPC de entrada de Chaos (UChaosVehicleMovementComponent::ServerUpdateState).
	static const FName ServerUpdateStateName(TEXT("ServerUpdateState"));

	/** No finito -> 0, luego clamp. */
	static float SanitizeAxis(float Value, float MinValue, float MaxValue)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, MinValue, MaxValue) : 0.f;
	}

	static bool IsAxisAcceptable(float Value, float Tolerance)
	{
		return FMath::IsFinite(Value) && FMath::Abs(Value) <= Tolerance;
	}
}

UAVVehicleMovementComponent::UAVVehicleMovementComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// La base ya hace SetIsReplicatedByDefault(true) y crea el NetworkPhysicsComponent si hay Physics Prediction.
}

void UAVVehicleMovementComponent::ApplyVehicleInput(const FAVVehicleInputState& Input)
{
	FAVVehicleInputState Clean;
	Clean.Throttle = AVVehicleNet::SanitizeAxis(Input.Throttle, 0.f, 1.f);
	Clean.Brake = AVVehicleNet::SanitizeAxis(Input.Brake, 0.f, 1.f);
	Clean.Steering = AVVehicleNet::SanitizeAxis(Input.Steering, -1.f, 1.f);
	Clean.bHandbrake = Input.bHandbrake;
	Clean.AirPitch = AVVehicleNet::SanitizeAxis(Input.AirPitch, -1.f, 1.f);
	Clean.AirRoll = AVVehicleNet::SanitizeAxis(Input.AirRoll, -1.f, 1.f);

	// Setters de Chaos: solo escriben la entrada "cruda"; Chaos interpola, la envia al servidor y la replica.
	SetThrottleInput(Clean.Throttle);
	SetBrakeInput(Clean.Brake);
	SetSteeringInput(Clean.Steering);
	SetHandbrakeInput(Clean.bHandbrake);
	SetPitchInput(Clean.AirPitch);
	SetRollInput(Clean.AirRoll);

	AppliedInput = Clean;
	bInputAppliedSinceLastUpdate = true;
}

void UAVVehicleMovementComponent::SetServerInputBlocked(bool bBlocked)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	bServerInputBlocked = bBlocked;
	if (bBlocked)
	{
		// Corta de inmediato la entrada que el servidor tenia del cliente (mantiene la marcha actual).
		Super::ServerUpdateState_Implementation(0.f, 0.f, 0.f, 0.f, GetCurrentGear(), 0.f, 0.f, 0.f);
		AppliedInput.Reset();
	}
}

bool UAVVehicleMovementComponent::ServerUpdateState_Validate(float InSteeringInput, float InThrottleInput, float InBrakeInput,
	float InHandbrakeInput, int32 InCurrentGear, float InRollInput, float InPitchInput, float InYawInput)
{
	// Solo rechaza valores absurdos (rechazar desconecta al cliente). Los valores fuera de rango leves se recortan.
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	const float Tolerance = Settings ? FMath::Max(1.f, Settings->InputValidationTolerance) : 1.5f;
	const int32 MaxGear = Settings ? FMath::Max(1, Settings->MaxAbsGear) : 16;

	const bool bValid =
		AVVehicleNet::IsAxisAcceptable(InSteeringInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InThrottleInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InBrakeInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InHandbrakeInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InRollInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InPitchInput, Tolerance) &&
		AVVehicleNet::IsAxisAcceptable(InYawInput, Tolerance) &&
		FMath::Abs(InCurrentGear) <= MaxGear;

	if (!bValid)
	{
		UE_LOG(LogAVVehicleNet, Warning, TEXT("%s: ServerUpdateState rechazado (S=%f T=%f B=%f H=%f G=%d)."),
			*GetNameSafe(GetOwner()), InSteeringInput, InThrottleInput, InBrakeInput, InHandbrakeInput, InCurrentGear);
	}
	return bValid;
}

void UAVVehicleMovementComponent::ServerUpdateState_Implementation(float InSteeringInput, float InThrottleInput, float InBrakeInput,
	float InHandbrakeInput, int32 InCurrentGear, float InRollInput, float InPitchInput, float InYawInput)
{
	if (bServerInputBlocked)
	{
		Super::ServerUpdateState_Implementation(0.f, 0.f, 0.f, 0.f, GetCurrentGear(), 0.f, 0.f, 0.f);
		return;
	}

	// Rango que Chaos espera: throttle/brake/handbrake [0..1], ejes [-1..1].
	Super::ServerUpdateState_Implementation(
		AVVehicleNet::SanitizeAxis(InSteeringInput, -1.f, 1.f),
		AVVehicleNet::SanitizeAxis(InThrottleInput, 0.f, 1.f),
		AVVehicleNet::SanitizeAxis(InBrakeInput, 0.f, 1.f),
		AVVehicleNet::SanitizeAxis(InHandbrakeInput, 0.f, 1.f),
		InCurrentGear,
		AVVehicleNet::SanitizeAxis(InRollInput, -1.f, 1.f),
		AVVehicleNet::SanitizeAxis(InPitchInput, -1.f, 1.f),
		AVVehicleNet::SanitizeAxis(InYawInput, -1.f, 1.f));
}

void UAVVehicleMovementComponent::UpdateState(float DeltaTime)
{
	bInsideUpdateState = true;
	Super::UpdateState(DeltaTime);
	bInsideUpdateState = false;

	// Sin control local, la entrada "aplicada" es la replicada por Chaos (servidor con conductor remoto, proxies).
	if (!bInputAppliedSinceLastUpdate && !bUsingNetworkPhysicsPrediction)
	{
		const APawn* MyPawn = GetPawnOwner();
		if (!MyPawn || !MyPawn->IsLocallyControlled())
		{
			AppliedInput.Throttle = ReplicatedState.ThrottleInput;
			AppliedInput.Brake = ReplicatedState.BrakeInput;
			AppliedInput.Steering = ReplicatedState.SteeringInput;
			AppliedInput.bHandbrake = ReplicatedState.HandbrakeInput > 0.5f;
			AppliedInput.AirPitch = ReplicatedState.PitchInput;
			AppliedInput.AirRoll = ReplicatedState.RollInput;
		}
	}
	bInputAppliedSinceLastUpdate = false;
}

bool UAVVehicleMovementComponent::CallRemoteFunction(UFunction* Function, void* Parameters, FOutParmRec* OutParms, FFrame* Stack)
{
	if (Function && bInsideUpdateState && Function->GetFName() == AVVehicleNet::ServerUpdateStateName)
	{
		if (!ShouldSendInputRPC())
		{
			++SkippedInputRPCCount;
			// Consumido sin enviar: el servidor mantiene la ultima entrada recibida (retencion de orden cero).
			return true;
		}
	}

	return Super::CallRemoteFunction(Function, Parameters, OutParms, Stack);
}

bool UAVVehicleMovementComponent::ShouldSendInputRPC()
{
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	const UWorld* World = GetWorld();
	if (!Settings || !Settings->bRateLimitLegacyInputRPC || !World || World->GetNetMode() != NM_Client)
	{
		return true;
	}

	// Estos miembros son exactamente los parametros que UpdateState pasa a ServerUpdateState.
	const int32 Gear = GetCurrentGear();
	const double Now = World->GetTimeSeconds();
	const double Elapsed = Now - LastInputSendTime;
	const float Threshold = Settings->InputSendThreshold;
	const double MinInterval = 1.0 / FMath::Max(1.f, Settings->MaxInputSendRateHz);

	auto Changed = [Threshold](float Current, float Last)
	{
		// Llegar a 0 (soltar) siempre cuenta como cambio, aunque sea chico.
		return FMath::Abs(Current - Last) > Threshold || (Current == 0.f && Last != 0.f);
	};

	const bool bReleased =
		(ThrottleInput == 0.f && LastSentThrottle != 0.f) ||
		(BrakeInput == 0.f && LastSentBrake != 0.f) ||
		((HandbrakeInput > 0.5f) != (LastSentHandbrake > 0.5f));

	const bool bChanged = !bHasSentInput ||
		Gear != LastSentGear ||
		Changed(SteeringInput, LastSentSteering) ||
		Changed(ThrottleInput, LastSentThrottle) ||
		Changed(BrakeInput, LastSentBrake) ||
		Changed(HandbrakeInput, LastSentHandbrake) ||
		Changed(PitchInput, LastSentPitch) ||
		Changed(RollInput, LastSentRoll) ||
		Changed(YawInput, LastSentYaw);

	const bool bSend =
		bReleased ||
		(bChanged && Elapsed >= MinInterval) ||
		Elapsed >= Settings->InputKeepAliveInterval;

	if (bSend)
	{
		bHasSentInput = true;
		LastInputSendTime = Now;
		LastSentSteering = SteeringInput;
		LastSentThrottle = ThrottleInput;
		LastSentBrake = BrakeInput;
		LastSentHandbrake = HandbrakeInput;
		LastSentPitch = PitchInput;
		LastSentRoll = RollInput;
		LastSentYaw = YawInput;
		LastSentGear = Gear;
	}
	return bSend;
}
