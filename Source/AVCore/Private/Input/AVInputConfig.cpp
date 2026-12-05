// American Vice - configuracion de entrada compartida. Propiedad: arquitecto.

#include "Input/AVInputConfig.h"
#include "AVCoreSettings.h"
#include "AVLog.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"
#include "UObject/Package.h"

UInputAction* UAVInputConfig::FindAction(EAVInputAction Action) const
{
	if (const TObjectPtr<UInputAction>* Found = Actions.Find(Action))
	{
		return Found->Get();
	}
	return nullptr;
}

const UAVInputConfig* UAVInputConfig::Resolve(const UAVInputConfig* Override)
{
	if (Override)
	{
		return Override;
	}

	const UAVCoreSettings* Settings = UAVCoreSettings::Get();
	if (Settings && !Settings->DefaultInputConfig.IsNull())
	{
		if (const UAVInputConfig* Loaded = Settings->DefaultInputConfig.LoadSynchronous())
		{
			return Loaded;
		}
		UE_LOG(LogAVCore, Warning, TEXT("UAVInputConfig: no se pudo cargar DefaultInputConfig '%s'."), *Settings->DefaultInputConfig.ToString());
	}

	if (!Settings || Settings->bUseCodeDefaultInputWhenMissing)
	{
		return GetCodeDefault();
	}
	return nullptr;
}

namespace AVInputConfigPrivate
{
	static UInputAction* MakeAction(UAVInputConfig* Config, EAVInputAction Id, const TCHAR* Name, EInputActionValueType ValueType)
	{
		UInputAction* Action = NewObject<UInputAction>(Config, FName(Name));
		Action->ValueType = ValueType;
		Config->Actions.Add(Id, Action);
		return Action;
	}

	static void AddNegate(FEnhancedActionKeyMapping& Mapping, UObject* Outer, bool bX, bool bY)
	{
		UInputModifierNegate* Negate = NewObject<UInputModifierNegate>(Outer);
		Negate->bX = bX;
		Negate->bY = bY;
		Negate->bZ = false;
		Mapping.Modifiers.Add(Negate);
	}

	static void AddSwizzle(FEnhancedActionKeyMapping& Mapping, UObject* Outer)
	{
		// YXZ: una tecla 1D pasa a mover el eje Y del Axis2D.
		Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Outer));
	}
}

const UAVInputConfig* UAVInputConfig::GetCodeDefault()
{
	using namespace AVInputConfigPrivate;

	static TWeakObjectPtr<UAVInputConfig> Cached;
	if (Cached.IsValid())
	{
		return Cached.Get();
	}

	UAVInputConfig* Config = NewObject<UAVInputConfig>(GetTransientPackage(), TEXT("AVInputConfig_CodeDefault"));
	Config->AddToRoot();

	UInputMappingContext* OnFoot = NewObject<UInputMappingContext>(Config, TEXT("IMC_AV_OnFoot_CodeDefault"));
	UInputMappingContext* Vehicle = NewObject<UInputMappingContext>(Config, TEXT("IMC_AV_Vehicle_CodeDefault"));
	Config->OnFootMappingContext = OnFoot;
	Config->VehicleMappingContext = Vehicle;

	// ---- A pie ----
	UInputAction* Move = MakeAction(Config, EAVInputAction::Move, TEXT("IA_AV_Move"), EInputActionValueType::Axis2D);
	{
		FEnhancedActionKeyMapping& W = OnFoot->MapKey(Move, EKeys::W);
		AddSwizzle(W, OnFoot);
		FEnhancedActionKeyMapping& S = OnFoot->MapKey(Move, EKeys::S);
		AddSwizzle(S, OnFoot);
		AddNegate(S, OnFoot, true, true);
		FEnhancedActionKeyMapping& A = OnFoot->MapKey(Move, EKeys::A);
		AddNegate(A, OnFoot, true, false);
		OnFoot->MapKey(Move, EKeys::D);
		OnFoot->MapKey(Move, EKeys::Gamepad_Left2D);
	}

	UInputAction* Look = MakeAction(Config, EAVInputAction::Look, TEXT("IA_AV_Look"), EInputActionValueType::Axis2D);
	{
		FEnhancedActionKeyMapping& Mouse = OnFoot->MapKey(Look, EKeys::Mouse2D);
		AddNegate(Mouse, OnFoot, false, true);
		OnFoot->MapKey(Look, EKeys::Gamepad_Right2D);
	}

	UInputAction* Jump = MakeAction(Config, EAVInputAction::Jump, TEXT("IA_AV_Jump"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Jump, EKeys::SpaceBar);
	OnFoot->MapKey(Jump, EKeys::Gamepad_FaceButton_Bottom);

	UInputAction* Sprint = MakeAction(Config, EAVInputAction::Sprint, TEXT("IA_AV_Sprint"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Sprint, EKeys::LeftShift);
	OnFoot->MapKey(Sprint, EKeys::Gamepad_LeftThumbstick);

	UInputAction* Crouch = MakeAction(Config, EAVInputAction::Crouch, TEXT("IA_AV_Crouch"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Crouch, EKeys::C);
	OnFoot->MapKey(Crouch, EKeys::Gamepad_FaceButton_Right);

	UInputAction* Aim = MakeAction(Config, EAVInputAction::Aim, TEXT("IA_AV_Aim"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Aim, EKeys::RightMouseButton);
	OnFoot->MapKey(Aim, EKeys::Gamepad_LeftTriggerAxis);

	UInputAction* Fire = MakeAction(Config, EAVInputAction::Fire, TEXT("IA_AV_Fire"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Fire, EKeys::LeftMouseButton);
	OnFoot->MapKey(Fire, EKeys::Gamepad_RightTriggerAxis);

	UInputAction* Interact = MakeAction(Config, EAVInputAction::Interact, TEXT("IA_AV_Interact"), EInputActionValueType::Boolean);
	OnFoot->MapKey(Interact, EKeys::F);
	OnFoot->MapKey(Interact, EKeys::Gamepad_FaceButton_Top);

	// Camara (P11): cambio de hombro
	UInputAction* SwitchShoulder = MakeAction(Config, EAVInputAction::CameraSwitchShoulder, TEXT("IA_AV_CameraSwitchShoulder"), EInputActionValueType::Boolean);
	OnFoot->MapKey(SwitchShoulder, EKeys::V);
	OnFoot->MapKey(SwitchShoulder, EKeys::Gamepad_RightThumbstick);

	// ---- Vehiculo ----
	UInputAction* Throttle = MakeAction(Config, EAVInputAction::VehicleThrottle, TEXT("IA_AV_VehicleThrottle"), EInputActionValueType::Axis1D);
	Vehicle->MapKey(Throttle, EKeys::W);
	Vehicle->MapKey(Throttle, EKeys::Gamepad_RightTriggerAxis);

	UInputAction* Brake = MakeAction(Config, EAVInputAction::VehicleBrake, TEXT("IA_AV_VehicleBrake"), EInputActionValueType::Axis1D);
	Vehicle->MapKey(Brake, EKeys::S);
	Vehicle->MapKey(Brake, EKeys::Gamepad_LeftTriggerAxis);

	UInputAction* Steer = MakeAction(Config, EAVInputAction::VehicleSteer, TEXT("IA_AV_VehicleSteer"), EInputActionValueType::Axis1D);
	{
		Vehicle->MapKey(Steer, EKeys::D);
		FEnhancedActionKeyMapping& Left = Vehicle->MapKey(Steer, EKeys::A);
		AddNegate(Left, Vehicle, true, false);
		Vehicle->MapKey(Steer, EKeys::Gamepad_LeftX);
	}

	UInputAction* Handbrake = MakeAction(Config, EAVInputAction::VehicleHandbrake, TEXT("IA_AV_VehicleHandbrake"), EInputActionValueType::Boolean);
	Vehicle->MapKey(Handbrake, EKeys::SpaceBar);
	Vehicle->MapKey(Handbrake, EKeys::Gamepad_RightShoulder);

	UInputAction* VehicleLook = MakeAction(Config, EAVInputAction::VehicleLook, TEXT("IA_AV_VehicleLook"), EInputActionValueType::Axis2D);
	{
		FEnhancedActionKeyMapping& Mouse = Vehicle->MapKey(VehicleLook, EKeys::Mouse2D);
		AddNegate(Mouse, Vehicle, false, true);
		Vehicle->MapKey(VehicleLook, EKeys::Gamepad_Right2D);
	}

	UInputAction* Exit = MakeAction(Config, EAVInputAction::VehicleExit, TEXT("IA_AV_VehicleExit"), EInputActionValueType::Boolean);
	Vehicle->MapKey(Exit, EKeys::F);
	Vehicle->MapKey(Exit, EKeys::Gamepad_FaceButton_Top);

	UInputAction* Horn = MakeAction(Config, EAVInputAction::VehicleHorn, TEXT("IA_AV_VehicleHorn"), EInputActionValueType::Boolean);
	Vehicle->MapKey(Horn, EKeys::H);
	Vehicle->MapKey(Horn, EKeys::Gamepad_LeftThumbstick);

	UInputAction* AirControl = MakeAction(Config, EAVInputAction::VehicleAirControl, TEXT("IA_AV_VehicleAirControl"), EInputActionValueType::Axis2D);
	{
		FEnhancedActionKeyMapping& Up = Vehicle->MapKey(AirControl, EKeys::Up);
		AddSwizzle(Up, Vehicle);
		FEnhancedActionKeyMapping& Down = Vehicle->MapKey(AirControl, EKeys::Down);
		AddSwizzle(Down, Vehicle);
		AddNegate(Down, Vehicle, true, true);
		FEnhancedActionKeyMapping& Left = Vehicle->MapKey(AirControl, EKeys::Left);
		AddNegate(Left, Vehicle, true, false);
		Vehicle->MapKey(AirControl, EKeys::Right);
		Vehicle->MapKey(AirControl, EKeys::Gamepad_Left2D);
	}

	Cached = Config;
	UE_LOG(LogAVCore, Log, TEXT("UAVInputConfig: usando configuracion de entrada creada en codigo (sin asset)."));
	return Config;
}
