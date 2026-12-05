// American Vice - pawn base de vehiculo (P03).

#include "Base/AVVehicleBase.h"

#include "AVAnimNames.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Assists/AVVehicleAssistComponent.h"
#include "Base/AVVehicleAnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Definition/AVVehicleDefinition.h"
#include "Definition/AVVehicleSettings.h"
#include "Dynamics/AVVehicleDynamicsComponent.h"
#include "Dynamics/AVVehicleDynamicsDefinition.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Input/AVInputConfig.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Net/UnrealNetwork.h"
#include "Network/AVVehicleMovementComponent.h"
#include "Network/AVVehicleNetComponent.h"
#include "Network/AVVehicleNetDefinition.h"
#include "Tires/AVTireDefinition.h"
#include "Tires/AVTireModelComponent.h"
#include "Tires/AVVehicleWheel.h"
#include "VehicleDamage/AVVehicleDamageComponent.h"
#include "VehicleDamage/AVVehicleDamageDefinition.h"

namespace AVVehicleBasePrivate
{
	constexpr float CmSToKmh = 0.036f;
	constexpr float DefaultCameraArmLength = 600.f;
	constexpr float DefaultPuncturedGripScale = 0.35f;
	constexpr int32 MaxTrackedWheels = 32;
	constexpr int32 MaxLockableDoors = 32;
}

AAVVehicleBase::AAVVehicleBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UAVVehicleMovementComponent>(AWheeledVehiclePawn::VehicleMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	bReplicates = true;
	SetReplicatingMovement(true);

	AVMovement = Cast<UAVVehicleMovementComponent>(GetVehicleMovementComponent());

	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		// Chaos Vehicles necesita el chasis simulando fisica.
		VehicleMesh->BodyInstance.bSimulatePhysics = true;
		// P09: los rompibles que no bloquean detectan el auto por overlap (SkeletalMeshComponent lo trae apagado).
		VehicleMesh->SetGenerateOverlapEvents(true);
		// AnimInstance nativo: ruedas + puertas + volante sin AnimBP. Un BP hijo puede poner un AnimBP derivado de UAVVehicleAnimInstance.
		VehicleMesh->AnimClass = UAVVehicleAnimInstance::StaticClass();
	}

	TireModel = CreateDefaultSubobject<UAVTireModelComponent>(TEXT("TireModel"));
	Dynamics = CreateDefaultSubobject<UAVVehicleDynamicsComponent>(TEXT("Dynamics"));
	Assists = CreateDefaultSubobject<UAVVehicleAssistComponent>(TEXT("Assists"));
	NetComponent = CreateDefaultSubobject<UAVVehicleNetComponent>(TEXT("NetComponent"));
	DamageComponent = CreateDefaultSubobject<UAVVehicleDamageComponent>(TEXT("DamageComponent"));

	// Camara propia = fallback (conductor sin camara AV, IA, bot).
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetMesh());
	CameraBoom->TargetArmLength = AVVehicleBasePrivate::DefaultCameraArmLength;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 150.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 10.f;
	// Solo tickea (traza de colision) para el jugador local que la usa: ver UpdateCameraBoomTick.
	CameraBoom->PrimaryComponentTick.bStartWithTickEnabled = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;
}

// ---------------------------------------------------------------------------------------------------
// Definicion

UAVVehicleDefinition* AAVVehicleBase::GetVehicleDefinition() const
{
	if (VehicleDefinition)
	{
		return VehicleDefinition;
	}

	if (const UAVVehicleSettings* Settings = UAVVehicleSettings::Get())
	{
		if (!Settings->DefaultVehicleDefinition.IsNull())
		{
			if (UAVVehicleDefinition* Loaded = Settings->DefaultVehicleDefinition.Get())
			{
				return Loaded;
			}
			if (UAVVehicleDefinition* Loaded = Settings->DefaultVehicleDefinition.LoadSynchronous())
			{
				return Loaded;
			}
		}
	}

	return UAVVehicleDefinition::GetCodeDefault();
}

void AAVVehicleBase::SetVehicleDefinition(UAVVehicleDefinition* NewDefinition)
{
	if (!HasAuthority() || VehicleDefinition == NewDefinition)
	{
		return;
	}
	VehicleDefinition = NewDefinition;
	OnRep_VehicleDefinition();
	ForceNetUpdate();
}

void AAVVehicleBase::OnRep_VehicleDefinition()
{
	ApplyDefinitionToVehicle();
	if (AVMovement && AVMovement->IsRegistered())
	{
		AVMovement->RecreatePhysicsState();
	}
	if (HasActorBegunPlay())
	{
		InitializeVehicleSystems();
	}
}

void AAVVehicleBase::ApplyDefinitionToVehicle()
{
	UAVVehicleDefinition* Def = GetVehicleDefinition();
	if (!VehicleDefinition && !bWarnedMissingDefinition)
	{
		bWarnedMissingDefinition = true;
		UE_LOG(LogAVVehicles, Warning, TEXT("%s sin VehicleDefinition: se usa %s."), *GetName(), *GetNameSafe(Def));
	}
	AppliedDefinition = Def;

	if (AVMovement)
	{
		UAVVehicleMovementComponent* Move = AVMovement;

		// Chasis
		Move->Mass = Def->Mass;
		Move->DragCoefficient = Def->DragCoefficient;
		Move->DownforceCoefficient = Def->DownforceCoefficient;
		Move->ChassisWidth = Def->ChassisWidth;
		Move->ChassisHeight = Def->ChassisHeight;
		Move->InertiaTensorScale = Def->InertiaTensorScale;
		Move->bReverseAsBrake = Def->bReverseAsBrake ? 1 : 0;

		// Mecanica
		Move->EngineSetup = Def->EngineSetup;
		Move->TransmissionSetup = Def->TransmissionSetup;
		Move->SteeringSetup = Def->SteeringSetup;
		Move->DifferentialSetup = Def->DifferentialSetup;

		// Ruedas
		Move->WheelSetups.Reset();
		for (const FAVWheelDefinition& WheelDef : Def->Wheels)
		{
			FChaosWheelSetup Setup;
			Setup.BoneName = WheelDef.BoneName;
			Setup.AdditionalOffset = WheelDef.AdditionalOffset;
			if (WheelDef.WheelClass)
			{
				Setup.WheelClass = WheelDef.WheelClass.Get();
			}
			else
			{
				Setup.WheelClass = WheelDef.bFront ? UAVVehicleWheelFront::StaticClass() : UAVVehicleWheelRear::StaticClass();
			}
			Move->WheelSetups.Add(Setup);
		}

		// Ayuda en el aire y "mantener erguido" via TorqueControl/TargetRotationControl de Chaos (se leen al crear la fisica).
		const FAVVehicleAssistConfig& AssistCfg = Def->Assists;
		FVehicleTorqueControlConfig& Torque = Move->TorqueControl;
		Torque.Enabled = AssistCfg.bAirControl || Def->bUprightAssist;
		Torque.PitchTorqueScaling = AssistCfg.bAirControl ? AssistCfg.AirPitchTorque : 0.f;
		Torque.RollTorqueScaling = AssistCfg.bAirControl ? AssistCfg.AirRollTorque : 0.f;
		Torque.YawTorqueScaling = AssistCfg.bAirControl ? AssistCfg.AirYawMaxAccel : 0.f;
		Torque.YawFromSteering = 0.f;
		Torque.YawFromRollTorqueScaling = 0.f;
		Torque.RollFromSteering = 0.f;
		// Sin amortiguacion global: Chaos la aplicaria tambien en el piso. La guinada en el aire se amortigua por entrada.
		Torque.RotationDamping = 0.f;

		FVehicleTargetRotationControlConfig& Upright = Move->TargetRotationControl;
		Upright.Enabled = Def->bUprightAssist;
		Upright.bRollVsSpeedEnabled = false;
		Upright.PitchControlScaling = 0.f;
		Upright.PitchMaxAngle = 0.f;
		Upright.AutoCentrePitchStrength = 0.f;
		Upright.AutoCentreYawStrength = 0.f;
		if (Def->bUprightAssist)
		{
			Upright.RollControlScaling = Def->UprightLeanFromSteering;
			Upright.RollMaxAngle = Def->UprightMaxLeanDeg;
			Upright.RotationStiffness = Def->UprightStiffness;
			Upright.RotationDamping = Def->UprightDamping;
			Upright.MaxAccel = Def->UprightMaxAccel;
			Upright.AutoCentreRollStrength = 1.f;
		}
		else
		{
			// Chaos evalua este bloque con TorqueControl activo: fuerzas en 0 para no afectar autos.
			Upright.RollControlScaling = 0.f;
			Upright.RollMaxAngle = 0.f;
			Upright.RotationStiffness = 0.f;
			Upright.MaxAccel = 0.f;
			Upright.AutoCentreRollStrength = 0.f;
		}
	}

	BaseMaxEngineTorque = Def->EngineSetup.MaxTorque;
	LastAppliedEnginePowerMultiplier = -1.f;

	SeatDefs = Def->Seats;
	DoorDefs = Def->Doors;
	EnsureRuntimeArrays();

	if (CameraBoom)
	{
		CameraBoom->TargetArmLength = Def->CameraArmLength > 0.f ? Def->CameraArmLength : AVVehicleBasePrivate::DefaultCameraArmLength;
		CameraBoom->SocketOffset = Def->CameraOffset;
	}
}

void AAVVehicleBase::EnsureRuntimeArrays()
{
	const int32 NumSeats = SeatDefs.Num();
	const int32 NumDoors = DoorDefs.Num();

	// Arrays replicados: solo los dimensiona la autoridad.
	if (HasAuthority())
	{
		if (SeatOccupants.Num() != NumSeats)
		{
			SeatOccupants.SetNum(NumSeats);
		}
		if (DoorStates.Num() > NumDoors)
		{
			DoorStates.SetNum(NumDoors);
		}
		while (DoorStates.Num() < NumDoors)
		{
			DoorStates.Add(EAVDoorState::Closed);
		}
	}

	if (SeatReservations.Num() != NumSeats)
	{
		SeatReservations.SetNum(NumSeats);
	}
	if (DoorCurrentAngles.Num() != NumDoors)
	{
		DoorCurrentAngles.SetNumZeroed(NumDoors);
	}
}

void AAVVehicleBase::InitializeVehicleSystems()
{
	UAVVehicleDefinition* Def = GetVehicleDefinition();
	UAVVehicleMovementComponent* Move = AVMovement;

	if (TireModel)
	{
		TireModel->InitializeTires(Move, Def->TireDefinition);
	}
	if (Dynamics)
	{
		Dynamics->InitializeDynamics(Move, Def->DynamicsDefinition);
	}
	if (Assists)
	{
		Assists->InitializeAssists(Move, TireModel, Def->Assists);
		Assists->SetMaxSpeedKmh(Def->MaxSpeedKmh);
	}
	if (NetComponent)
	{
		NetComponent->InitializeNet(Move, Def->NetDefinition);
	}
	if (DamageComponent)
	{
		int32 NumWheels = Def->Wheels.Num();
		if (Move)
		{
			NumWheels = Move->Wheels.Num() > 0 ? Move->Wheels.Num() : Move->WheelSetups.Num();
		}
		DamageComponent->InitializeDamage(Def->DamageDefinition, GetMesh(), NumWheels);

		if (!bDamageDelegatesBound)
		{
			DamageComponent->OnPartDetached.AddUniqueDynamic(this, &AAVVehicleBase::HandlePartDetached);
			DamageComponent->OnVehicleDestroyed.AddUniqueDynamic(this, &AAVVehicleBase::HandleVehicleDestroyed);
			bDamageDelegatesBound = true;
		}
	}

	// Forzar reaplicar potencia y pinchazos con la nueva configuracion.
	LastAppliedEnginePowerMultiplier = -1.f;
	LastPuncturedWheelsMask = 0;
	bSystemsInitialized = true;
}

// ---------------------------------------------------------------------------------------------------
// Ciclo de vida

void AAVVehicleBase::PreRegisterAllComponents()
{
	// Antes de que Chaos cree el estado fisico: copiar la definicion (solo en mundos de juego).
	const UWorld* World = GetWorld();
	if (World && World->IsGameWorld())
	{
		ApplyDefinitionToVehicle();
	}
	Super::PreRegisterAllComponents();
}

void AAVVehicleBase::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// Spawn diferido: la definicion pudo cambiar despues del registro.
	const UWorld* World = GetWorld();
	if (World && World->IsGameWorld() && AppliedDefinition != GetVehicleDefinition())
	{
		ApplyDefinitionToVehicle();
		if (AVMovement && AVMovement->IsRegistered())
		{
			AVMovement->RecreatePhysicsState();
		}
	}
}

void AAVVehicleBase::BeginPlay()
{
	Super::BeginPlay();

	if (AppliedDefinition != GetVehicleDefinition())
	{
		ApplyDefinitionToVehicle();
		if (AVMovement && AVMovement->IsRegistered())
		{
			AVMovement->RecreatePhysicsState();
		}
	}

	InitializeVehicleSystems();

	// Sin conductor el servidor aplica la entrada (freno de mano, pruebas P19): Chaos no debe exigir controller.
	if (HasAuthority() && AVMovement)
	{
		AVMovement->SetRequiresControllerForInputs(false);
	}

	UpdateCameraBoomTick();
	UpdateTickRate();
}

void AAVVehicleBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RemoveVehicleMappingContext();
	CachedCameraDriver.Reset();
	CachedDriverCamera.Reset();
	Super::EndPlay(EndPlayReason);
}

void AAVVehicleBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bSystemsInitialized)
	{
		return;
	}

	if (ShouldProcessDriverInput())
	{
		UpdateDriverInput(DeltaSeconds);
	}

	UpdateDamageEffects();
	UpdateDoors(DeltaSeconds);
	UpdateTickRate();
}

void AAVVehicleBase::UpdateTickRate()
{
	const UAVVehicleSettings* Settings = UAVVehicleSettings::Get();
	bool bFastTick = bDoorsAnimating || IsLocallyControlled();

	if (!bFastTick && HasAuthority() && GetController() == nullptr)
	{
		// Sin conductor: rapido si alguien inyecta entrada (pruebas) o si todavia se mueve.
		const bool bHasScriptedInput = !bDriverInputBlocked
			&& (RawDriverInput.Throttle > 0.f || RawDriverInput.Brake > 0.f || !FMath::IsNearlyZero(RawDriverInput.Steering) || RawDriverInput.bHandbrake);
		const float SpeedKmh = GetVelocity().Size() * AVVehicleBasePrivate::CmSToKmh;
		bFastTick = bHasScriptedInput || SpeedKmh > (Settings ? Settings->IdleSpeedThresholdKmh : 2.f);
	}

	const float DesiredInterval = bFastTick ? 0.f : (Settings ? Settings->IdleVehicleTickInterval : 0.1f);
	if (!FMath::IsNearlyEqual(GetActorTickInterval(), DesiredInterval))
	{
		SetActorTickInterval(DesiredInterval);
	}
}

// ---------------------------------------------------------------------------------------------------
// Control / entrada

void AAVVehicleBase::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// Nuevo conductor: desbloquear (salvo vehiculo destruido).
	if (!IsVehicleDestroyed())
	{
		SetDriverInputBlocked(false);
	}
	if (Assists)
	{
		Assists->ResetAssistState();
	}
}

void AAVVehicleBase::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	RemoveVehicleMappingContext();
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (PC->IsLocalController())
		{
			AddVehicleMappingContext(PC);
		}
	}

	if (!IsLocallyControlled())
	{
		RawDriverInput.Reset();
	}

	CachedCameraDriver.Reset();
	CachedDriverCamera.Reset();
	UpdateCameraBoomTick();
	UpdateTickRate();
}

void AAVVehicleBase::AddVehicleMappingContext(APlayerController* PC)
{
	if (!PC)
	{
		return;
	}
	const UAVInputConfig* Config = UAVInputConfig::Resolve(InputConfig);
	if (!Config || !Config->VehicleMappingContext)
	{
		UE_LOG(LogAVVehicles, Warning, TEXT("%s: no hay VehicleMappingContext en la config de entrada."), *GetName());
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(Config->VehicleMappingContext, Config->VehicleContextPriority);
		MappingContextController = PC;
	}
}

void AAVVehicleBase::RemoveVehicleMappingContext()
{
	APlayerController* PC = MappingContextController.Get();
	MappingContextController.Reset();
	if (!PC)
	{
		return;
	}
	const UAVInputConfig* Config = UAVInputConfig::Resolve(InputConfig);
	if (!Config || !Config->VehicleMappingContext)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		Subsystem->RemoveMappingContext(Config->VehicleMappingContext);
	}
}

void AAVVehicleBase::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!Input)
	{
		UE_LOG(LogAVVehicles, Warning, TEXT("%s: el InputComponent no es UEnhancedInputComponent; sin controles de vehiculo."), *GetName());
		return;
	}

	const UAVInputConfig* Config = UAVInputConfig::Resolve(InputConfig);
	if (!Config)
	{
		UE_LOG(LogAVVehicles, Warning, TEXT("%s: sin UAVInputConfig; sin controles de vehiculo."), *GetName());
		return;
	}

	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleThrottle))
	{
		Input->BindAction(Action, ETriggerEvent::Triggered, this, &AAVVehicleBase::HandleThrottle);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleThrottleReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleThrottleReleased);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleBrake))
	{
		Input->BindAction(Action, ETriggerEvent::Triggered, this, &AAVVehicleBase::HandleBrake);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleBrakeReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleBrakeReleased);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleSteer))
	{
		Input->BindAction(Action, ETriggerEvent::Triggered, this, &AAVVehicleBase::HandleSteer);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleSteerReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleSteerReleased);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleHandbrake))
	{
		Input->BindAction(Action, ETriggerEvent::Started, this, &AAVVehicleBase::HandleHandbrakePressed);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleHandbrakeReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleHandbrakeReleased);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleLook))
	{
		Input->BindAction(Action, ETriggerEvent::Triggered, this, &AAVVehicleBase::HandleLook);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleExit))
	{
		Input->BindAction(Action, ETriggerEvent::Started, this, &AAVVehicleBase::HandleExitPressed);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleHorn))
	{
		Input->BindAction(Action, ETriggerEvent::Started, this, &AAVVehicleBase::HandleHornPressed);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleHornReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleHornReleased);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::VehicleAirControl))
	{
		Input->BindAction(Action, ETriggerEvent::Triggered, this, &AAVVehicleBase::HandleAirControl);
		Input->BindAction(Action, ETriggerEvent::Completed, this, &AAVVehicleBase::HandleAirControlReleased);
		Input->BindAction(Action, ETriggerEvent::Canceled, this, &AAVVehicleBase::HandleAirControlReleased);
	}
}

void AAVVehicleBase::HandleThrottle(const FInputActionValue& Value)
{
	RawDriverInput.Throttle = FMath::Clamp(Value.Get<float>(), 0.f, 1.f);
}

void AAVVehicleBase::HandleThrottleReleased(const FInputActionValue& Value)
{
	RawDriverInput.Throttle = 0.f;
}

void AAVVehicleBase::HandleBrake(const FInputActionValue& Value)
{
	RawDriverInput.Brake = FMath::Clamp(Value.Get<float>(), 0.f, 1.f);
}

void AAVVehicleBase::HandleBrakeReleased(const FInputActionValue& Value)
{
	RawDriverInput.Brake = 0.f;
}

void AAVVehicleBase::HandleSteer(const FInputActionValue& Value)
{
	RawDriverInput.Steering = FMath::Clamp(Value.Get<float>(), -1.f, 1.f);
}

void AAVVehicleBase::HandleSteerReleased(const FInputActionValue& Value)
{
	RawDriverInput.Steering = 0.f;
}

void AAVVehicleBase::HandleHandbrakePressed(const FInputActionValue& Value)
{
	RawDriverInput.bHandbrake = true;
}

void AAVVehicleBase::HandleHandbrakeReleased(const FInputActionValue& Value)
{
	RawDriverInput.bHandbrake = false;
}

void AAVVehicleBase::HandleLook(const FInputActionValue& Value)
{
	// La rotacion de control la usa la camara del personaje (P11) o el CameraBoom propio.
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AAVVehicleBase::HandleExitPressed(const FInputActionValue& Value)
{
	if (IsLocallyControlled())
	{
		ServerRequestExit();
	}
}

void AAVVehicleBase::HandleHornPressed(const FInputActionValue& Value)
{
	SetHornActive(true);
}

void AAVVehicleBase::HandleHornReleased(const FInputActionValue& Value)
{
	SetHornActive(false);
}

void AAVVehicleBase::HandleAirControl(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	RawDriverInput.AirRoll = FMath::Clamp(static_cast<float>(Axis.X), -1.f, 1.f);
	RawDriverInput.AirPitch = FMath::Clamp(static_cast<float>(Axis.Y), -1.f, 1.f);
}

void AAVVehicleBase::HandleAirControlReleased(const FInputActionValue& Value)
{
	RawDriverInput.AirRoll = 0.f;
	RawDriverInput.AirPitch = 0.f;
}

void AAVVehicleBase::SetRawDriverInput(const FAVVehicleInputState& RawInput)
{
	RawDriverInput = RawInput;
	RawDriverInput.Throttle = FMath::Clamp(RawDriverInput.Throttle, 0.f, 1.f);
	RawDriverInput.Brake = FMath::Clamp(RawDriverInput.Brake, 0.f, 1.f);
	RawDriverInput.Steering = FMath::Clamp(RawDriverInput.Steering, -1.f, 1.f);
	RawDriverInput.AirPitch = FMath::Clamp(RawDriverInput.AirPitch, -1.f, 1.f);
	RawDriverInput.AirRoll = FMath::Clamp(RawDriverInput.AirRoll, -1.f, 1.f);
	UpdateTickRate();
}

bool AAVVehicleBase::ShouldProcessDriverInput() const
{
	// Conductor local (cliente duenio, servidor escucha, IA) o servidor sin controller (sin conductor / pruebas).
	// Con un conductor remoto la entrada llega por la replicacion de Chaos: no se pisa.
	if (IsLocallyControlled())
	{
		return true;
	}
	return HasAuthority() && GetController() == nullptr;
}

FAVVehicleInputState AAVVehicleBase::MakeBlockedInput() const
{
	FAVVehicleInputState Blocked;
	Blocked.bHandbrake = true;

	const UAVVehicleSettings* Settings = UAVVehicleSettings::Get();
	const float Threshold = Settings ? Settings->BlockedInputBrakeAboveKmh : 3.f;
	const float ForwardKmh = AVMovement ? AVMovement->GetForwardSpeed() * AVVehicleBasePrivate::CmSToKmh : 0.f;
	if (ForwardKmh > Threshold)
	{
		Blocked.Brake = 1.f;
	}
	return Blocked;
}

void AAVVehicleBase::UpdateDriverInput(float DeltaSeconds)
{
	if (!AVMovement)
	{
		return;
	}

	const bool bBlocked = bDriverInputBlocked || IsVehicleDestroyed();
	if (bBlocked)
	{
		AVMovement->ApplyVehicleInput(MakeBlockedInput());
		AVMovement->SetYawInput(0.f);
		return;
	}

	FAVVehicleInputState Filtered = RawDriverInput;
	float YawInput = 0.f;
	if (Assists)
	{
		Filtered = Assists->ProcessInput(RawDriverInput, DeltaSeconds);
		YawInput = Assists->GetAirYawInput();
	}

	AVMovement->ApplyVehicleInput(Filtered);
	AVMovement->SetYawInput(YawInput);
}

void AAVVehicleBase::SetDriverInputBlocked(bool bBlocked)
{
	if (!HasAuthority())
	{
		return;
	}

	if (AVMovement)
	{
		AVMovement->SetServerInputBlocked(bBlocked);
	}

	if (bDriverInputBlocked == bBlocked)
	{
		return;
	}

	bDriverInputBlocked = bBlocked;
	if (bBlocked)
	{
		RawDriverInput.Reset();
		if (bHornActive)
		{
			bHornActive = false;
			OnRep_HornActive();
		}
	}
	if (Assists)
	{
		Assists->ResetAssistState();
	}
	ForceNetUpdate();
	UpdateTickRate();
}

// ---------------------------------------------------------------------------------------------------
// RPCs

bool AAVVehicleBase::ServerRequestExit_Validate()
{
	return true;
}

void AAVVehicleBase::ServerRequestExit_Implementation()
{
	const UWorld* World = GetWorld();
	const float Now = World ? World->GetTimeSeconds() : 0.f;
	const UAVVehicleSettings* Settings = UAVVehicleSettings::Get();
	const float Cooldown = Settings ? Settings->ExitRequestCooldown : 0.3f;
	if (Now - LastExitRequestTime < Cooldown)
	{
		return;
	}
	LastExitRequestTime = Now;

	APawn* Driver = GetSeatOccupant(GetDriverSeatIndex());
	if (!Driver)
	{
		UE_LOG(LogAVVehicles, Verbose, TEXT("%s: ServerRequestExit sin conductor."), *GetName());
		return;
	}

	if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Driver))
	{
		Occupant->HandleExitRequest(this);
	}
	else
	{
		UE_LOG(LogAVVehicles, Warning, TEXT("%s: el conductor %s no implementa IAVVehicleOccupantInterface; no puede salir."), *GetName(), *Driver->GetName());
	}
}

void AAVVehicleBase::SetHornActive(bool bActive)
{
	if (bHornActive == bActive)
	{
		return;
	}

	if (HasAuthority())
	{
		if (bActive && (bDriverInputBlocked || IsVehicleDestroyed()))
		{
			return;
		}
		bHornActive = bActive;
		OnRep_HornActive();
	}
	else if (IsLocallyControlled())
	{
		// Prediccion local (el estado replica con COND_SkipOwner) + pedido al servidor.
		bHornActive = bActive;
		OnRep_HornActive();
		ServerSetHornActive(bActive);
	}
}

bool AAVVehicleBase::ServerSetHornActive_Validate(bool bActive)
{
	return true;
}

void AAVVehicleBase::ServerSetHornActive_Implementation(bool bActive)
{
	const UWorld* World = GetWorld();
	const float Now = World ? World->GetTimeSeconds() : 0.f;
	const UAVVehicleSettings* Settings = UAVVehicleSettings::Get();
	const float Cooldown = Settings ? Settings->HornRequestCooldown : 0.05f;

	// Soltar siempre se acepta; prender respeta el cooldown anti-spam.
	if (bActive && Now - LastHornRequestTime < Cooldown)
	{
		return;
	}
	LastHornRequestTime = Now;
	SetHornActive(bActive);
}

void AAVVehicleBase::OnRep_HornActive()
{
	OnHornChanged.Broadcast(bHornActive);
}

// ---------------------------------------------------------------------------------------------------
// Danio (P08)

void AAVVehicleBase::UpdateDamageEffects()
{
	if (!DamageComponent || !AVMovement)
	{
		return;
	}

	// Potencia del motor segun salud (todas las maquinas: el estado de danio esta replicado).
	const float PowerMultiplier = FMath::Clamp(DamageComponent->GetEnginePowerMultiplier(), 0.f, 1.f);
	if (!FMath::IsNearlyEqual(PowerMultiplier, LastAppliedEnginePowerMultiplier, 0.005f))
	{
		AVMovement->SetMaxEngineTorque(BaseMaxEngineTorque * PowerMultiplier);
		LastAppliedEnginePowerMultiplier = PowerMultiplier;
	}

	// Pinchazos -> grip de P01.
	if (TireModel)
	{
		const int32 NumWheels = FMath::Min(AVMovement->Wheels.Num(), AVVehicleBasePrivate::MaxTrackedWheels);
		uint32 PuncturedMask = 0;
		for (int32 WheelIndex = 0; WheelIndex < NumWheels; ++WheelIndex)
		{
			if (DamageComponent->IsWheelPunctured(WheelIndex))
			{
				PuncturedMask |= (1u << WheelIndex);
			}
		}

		if (PuncturedMask != LastPuncturedWheelsMask)
		{
			const UAVVehicleDefinition* Def = GetVehicleDefinition();
			const float PuncturedScale = (Def && Def->TireDefinition) ? Def->TireDefinition->PuncturedGripScale : AVVehicleBasePrivate::DefaultPuncturedGripScale;
			const uint32 Changed = PuncturedMask ^ LastPuncturedWheelsMask;
			for (int32 WheelIndex = 0; WheelIndex < NumWheels; ++WheelIndex)
			{
				const uint32 Bit = (1u << WheelIndex);
				if (Changed & Bit)
				{
					TireModel->SetWheelGripScale(WheelIndex, (PuncturedMask & Bit) ? PuncturedScale : 1.f);
				}
			}
			LastPuncturedWheelsMask = PuncturedMask;
		}
	}
}

void AAVVehicleBase::HandlePartDetached(FName PartId)
{
	if (!HasAuthority() || PartId.IsNone())
	{
		return;
	}
	for (int32 DoorIndex = 0; DoorIndex < DoorDefs.Num(); ++DoorIndex)
	{
		if (DoorDefs[DoorIndex].DetachablePartId == PartId)
		{
			SetDoorState(DoorIndex, EAVDoorState::Detached);
		}
	}
}

void AAVVehicleBase::HandleVehicleDestroyed(AActor* Vehicle)
{
	if (!HasAuthority())
	{
		return;
	}

	SetDriverInputBlocked(true);

	// Copia: ForceExitVehicle/VacateSeat modifican SeatOccupants.
	TArray<APawn*, TInlineAllocator<8>> Occupants;
	for (const TObjectPtr<APawn>& Occupant : SeatOccupants)
	{
		if (IsValid(Occupant))
		{
			Occupants.Add(Occupant);
		}
	}

	const FVector Velocity = GetVelocity();
	for (APawn* Occupant : Occupants)
	{
		if (IAVVehicleOccupantInterface* OccupantInterface = UAVImpactLibrary::FindVehicleOccupant(Occupant))
		{
			OccupantInterface->ForceExitVehicle(true, Velocity);
		}
		else
		{
			VacateSeat(Occupant);
		}
	}
}

// ---------------------------------------------------------------------------------------------------
// Puertas

void AAVVehicleBase::UpdateDoors(float DeltaSeconds)
{
	const int32 NumDoors = DoorDefs.Num();
	if (DoorCurrentAngles.Num() != NumDoors)
	{
		DoorCurrentAngles.SetNumZeroed(NumDoors);
	}
	if (NumDoors == 0)
	{
		bDoorsAnimating = false;
		return;
	}

	const UAVVehicleDefinition* Def = GetVehicleDefinition();
	const float Speed = Def ? FMath::Max(Def->DoorOpenSpeedDegPerSec, 1.f) : 180.f;
	const bool bAuthority = HasAuthority();
	bool bAnyMoving = false;

	for (int32 DoorIndex = 0; DoorIndex < NumDoors; ++DoorIndex)
	{
		const EAVDoorState State = DoorStates.IsValidIndex(DoorIndex) ? DoorStates[DoorIndex] : EAVDoorState::Closed;
		const bool bWantsOpen = (State == EAVDoorState::Opening || State == EAVDoorState::Open);
		const float Target = bWantsOpen ? DoorDefs[DoorIndex].OpenAngleDeg : 0.f;

		float& Angle = DoorCurrentAngles[DoorIndex];
		if (State == EAVDoorState::Detached)
		{
			Angle = 0.f;
		}
		else if (!FMath::IsNearlyEqual(Angle, Target, 0.01f))
		{
			Angle = FMath::FInterpConstantTo(Angle, Target, DeltaSeconds, Speed);
			bAnyMoving = true;
		}

		// El servidor cierra la transicion cuando la animacion termina.
		if (bAuthority)
		{
			if (State == EAVDoorState::Opening && FMath::IsNearlyEqual(Angle, Target, 0.5f))
			{
				SetDoorState(DoorIndex, EAVDoorState::Open);
			}
			else if (State == EAVDoorState::Closing && FMath::IsNearlyZero(Angle, 0.5f))
			{
				SetDoorState(DoorIndex, EAVDoorState::Closed);
			}
		}
	}

	bDoorsAnimating = bAnyMoving;
}

void AAVVehicleBase::OnRep_DoorStates(const TArray<EAVDoorState>& OldDoorStates)
{
	for (int32 DoorIndex = 0; DoorIndex < DoorStates.Num(); ++DoorIndex)
	{
		const EAVDoorState OldState = OldDoorStates.IsValidIndex(DoorIndex) ? OldDoorStates[DoorIndex] : EAVDoorState::Closed;
		if (OldState != DoorStates[DoorIndex])
		{
			OnDoorStateChanged.Broadcast(DoorIndex, DoorStates[DoorIndex]);
		}
	}
	bDoorsAnimating = true;
	UpdateTickRate();
}

TArray<FAVDoorInfo> AAVVehicleBase::GetDoors() const
{
	TArray<FAVDoorInfo> Doors;
	Doors.Reserve(DoorDefs.Num());
	for (int32 DoorIndex = 0; DoorIndex < DoorDefs.Num(); ++DoorIndex)
	{
		FAVDoorInfo Info;
		Info.DoorIndex = DoorIndex;
		Info.Side = DoorDefs[DoorIndex].Side;
		Info.State = GetDoorState(DoorIndex);
		Info.bLocked = IsDoorLocked(DoorIndex);
		Info.EntryWorldTransform = GetDoorEntryWorldTransform(DoorIndex);
		Doors.Add(Info);
	}
	return Doors;
}

EAVDoorState AAVVehicleBase::GetDoorState(int32 DoorIndex) const
{
	return DoorStates.IsValidIndex(DoorIndex) ? DoorStates[DoorIndex] : EAVDoorState::Closed;
}

FTransform AAVVehicleBase::GetDoorEntryWorldTransform(int32 DoorIndex) const
{
	if (!DoorDefs.IsValidIndex(DoorIndex))
	{
		return GetActorTransform();
	}

	const FAVDoorDefinition& Door = DoorDefs[DoorIndex];
	const USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (VehicleMesh && !Door.EntrySocket.IsNone() && VehicleMesh->DoesSocketExist(Door.EntrySocket))
	{
		return VehicleMesh->GetSocketTransform(Door.EntrySocket, RTS_World);
	}
	return Door.EntryLocalTransform * GetActorTransform();
}

bool AAVVehicleBase::SetDoorState(int32 DoorIndex, EAVDoorState NewState)
{
	if (!HasAuthority() || !DoorStates.IsValidIndex(DoorIndex))
	{
		return false;
	}

	const EAVDoorState OldState = DoorStates[DoorIndex];
	if (OldState == NewState)
	{
		return true;
	}
	// Una puerta suelta no vuelve (hasta reparar: P08 RepairAll + SetDoorState(Detached->Closed) no se permite aca).
	if (OldState == EAVDoorState::Detached)
	{
		return false;
	}

	DoorStates[DoorIndex] = NewState;
	OnDoorStateChanged.Broadcast(DoorIndex, NewState);
	bDoorsAnimating = true;
	ForceNetUpdate();
	UpdateTickRate();
	return true;
}

void AAVVehicleBase::SetDoorLocked(int32 DoorIndex, bool bLocked)
{
	if (!HasAuthority() || !DoorDefs.IsValidIndex(DoorIndex) || DoorIndex >= AVVehicleBasePrivate::MaxLockableDoors)
	{
		return;
	}
	const uint32 Bit = (1u << DoorIndex);
	const uint32 NewMask = bLocked ? (LockedDoorsMask | Bit) : (LockedDoorsMask & ~Bit);
	if (NewMask != LockedDoorsMask)
	{
		LockedDoorsMask = NewMask;
		ForceNetUpdate();
	}
}

bool AAVVehicleBase::IsDoorLocked(int32 DoorIndex) const
{
	if (DoorIndex < 0 || DoorIndex >= AVVehicleBasePrivate::MaxLockableDoors)
	{
		return false;
	}
	return (LockedDoorsMask & (1u << DoorIndex)) != 0;
}

float AAVVehicleBase::GetDoorCurrentAngleDeg(int32 DoorIndex) const
{
	return DoorCurrentAngles.IsValidIndex(DoorIndex) ? DoorCurrentAngles[DoorIndex] : 0.f;
}

void AAVVehicleBase::GetProceduralBoneRotations(TArray<FAVVehicleBoneRotation>& OutRotations, bool bDoors, bool bSteeringWheel) const
{
	const UAVVehicleDefinition* Def = GetVehicleDefinition();
	if (!Def)
	{
		return;
	}

	if (bDoors)
	{
		const FVector Axis = Def->DoorHingeLocalAxis.GetSafeNormal();
		if (!Axis.IsNearlyZero())
		{
			for (int32 DoorIndex = 0; DoorIndex < DoorDefs.Num(); ++DoorIndex)
			{
				const FName Bone = DoorDefs[DoorIndex].DoorBone;
				const float Angle = GetDoorCurrentAngleDeg(DoorIndex);
				if (Bone.IsNone() || FMath::IsNearlyZero(Angle, 0.01f))
				{
					continue;
				}
				FAVVehicleBoneRotation& Rotation = OutRotations.AddDefaulted_GetRef();
				Rotation.BoneName = Bone;
				Rotation.LocalRotation = FQuat(Axis, FMath::DegreesToRadians(Angle));
			}
		}
	}

	if (bSteeringWheel && !Def->SteeringWheelBone.IsNone() && Def->SteeringWheelMaxAngleDeg > 0.f)
	{
		const FVector Axis = Def->SteeringWheelLocalAxis.GetSafeNormal();
		const float Angle = GetSteeringNormalized() * Def->SteeringWheelMaxAngleDeg;
		if (!Axis.IsNearlyZero() && !FMath::IsNearlyZero(Angle, 0.01f))
		{
			FAVVehicleBoneRotation& Rotation = OutRotations.AddDefaulted_GetRef();
			Rotation.BoneName = Def->SteeringWheelBone;
			Rotation.LocalRotation = FQuat(Axis, FMath::DegreesToRadians(Angle));
		}
	}
}

// ---------------------------------------------------------------------------------------------------
// Asientos

TArray<FAVSeatInfo> AAVVehicleBase::GetSeats() const
{
	TArray<FAVSeatInfo> Seats;
	Seats.Reserve(SeatDefs.Num());
	for (int32 SeatIndex = 0; SeatIndex < SeatDefs.Num(); ++SeatIndex)
	{
		const FAVSeatDefinition& SeatDef = SeatDefs[SeatIndex];
		FAVSeatInfo Info;
		Info.SeatIndex = SeatIndex;
		Info.Role = SeatDef.Role;
		Info.DoorIndex = SeatDef.DoorIndex;
		Info.SeatSocket = SeatDef.SeatSocket;
		Info.Occupant = GetSeatOccupant(SeatIndex);
		Info.ReservedBy = (SeatReservations.IsValidIndex(SeatIndex) && IsValid(SeatReservations[SeatIndex])) ? SeatReservations[SeatIndex].Get() : nullptr;
		Seats.Add(Info);
	}
	return Seats;
}

int32 AAVVehicleBase::GetNumSeats() const
{
	return SeatDefs.Num();
}

int32 AAVVehicleBase::GetDriverSeatIndex() const
{
	for (int32 SeatIndex = 0; SeatIndex < SeatDefs.Num(); ++SeatIndex)
	{
		if (SeatDefs[SeatIndex].Role == EAVSeatRole::Driver)
		{
			return SeatIndex;
		}
	}
	return INDEX_NONE;
}

APawn* AAVVehicleBase::GetSeatOccupant(int32 SeatIndex) const
{
	if (!SeatOccupants.IsValidIndex(SeatIndex))
	{
		return nullptr;
	}
	APawn* Occupant = SeatOccupants[SeatIndex];
	return IsValid(Occupant) ? Occupant : nullptr;
}

int32 AAVVehicleBase::FindSeatIndexForPawn(const APawn* Pawn) const
{
	if (!Pawn)
	{
		return INDEX_NONE;
	}
	for (int32 SeatIndex = 0; SeatIndex < SeatOccupants.Num(); ++SeatIndex)
	{
		if (SeatOccupants[SeatIndex] == Pawn)
		{
			return SeatIndex;
		}
	}
	return INDEX_NONE;
}

bool AAVVehicleBase::IsSeatFree(int32 SeatIndex) const
{
	if (!SeatDefs.IsValidIndex(SeatIndex))
	{
		return false;
	}
	if (GetSeatOccupant(SeatIndex) != nullptr)
	{
		return false;
	}
	return !(SeatReservations.IsValidIndex(SeatIndex) && IsValid(SeatReservations[SeatIndex]));
}

FTransform AAVVehicleBase::GetSeatWorldTransform(int32 SeatIndex) const
{
	if (!SeatDefs.IsValidIndex(SeatIndex))
	{
		return GetActorTransform();
	}

	const FAVSeatDefinition& SeatDef = SeatDefs[SeatIndex];
	const USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (VehicleMesh && !SeatDef.SeatSocket.IsNone() && VehicleMesh->DoesSocketExist(SeatDef.SeatSocket))
	{
		return SeatDef.SeatOffset * VehicleMesh->GetSocketTransform(SeatDef.SeatSocket, RTS_World);
	}
	return SeatDef.SeatOffset * GetActorTransform();
}

FName AAVVehicleBase::GetSeatAttachSocket(int32 SeatIndex) const
{
	if (!SeatDefs.IsValidIndex(SeatIndex))
	{
		return NAME_None;
	}
	const FName Socket = SeatDefs[SeatIndex].SeatSocket;
	const USkeletalMeshComponent* VehicleMesh = GetMesh();
	return (VehicleMesh && !Socket.IsNone() && VehicleMesh->DoesSocketExist(Socket)) ? Socket : NAME_None;
}

bool AAVVehicleBase::ReserveSeat(APawn* Pawn, int32 SeatIndex)
{
	if (!HasAuthority() || !IsValid(Pawn) || !SeatDefs.IsValidIndex(SeatIndex) || IsVehicleDestroyed())
	{
		return false;
	}
	EnsureRuntimeArrays();

	if (GetSeatOccupant(SeatIndex) != nullptr)
	{
		return false;
	}
	APawn* CurrentReservation = IsValid(SeatReservations[SeatIndex]) ? SeatReservations[SeatIndex].Get() : nullptr;
	if (CurrentReservation && CurrentReservation != Pawn)
	{
		return false;
	}

	// Un pawn reserva un solo asiento a la vez.
	CancelSeatReservation(Pawn);
	SeatReservations[SeatIndex] = Pawn;
	return true;
}

void AAVVehicleBase::CancelSeatReservation(APawn* Pawn)
{
	if (!HasAuthority())
	{
		return;
	}
	for (TObjectPtr<APawn>& Reservation : SeatReservations)
	{
		if (Reservation == Pawn || !IsValid(Reservation))
		{
			Reservation = nullptr;
		}
	}
}

bool AAVVehicleBase::OccupySeat(APawn* Pawn, int32 SeatIndex)
{
	if (!HasAuthority() || !IsValid(Pawn) || !SeatDefs.IsValidIndex(SeatIndex) || IsVehicleDestroyed())
	{
		return false;
	}
	EnsureRuntimeArrays();

	APawn* CurrentOccupant = GetSeatOccupant(SeatIndex);
	if (CurrentOccupant == Pawn)
	{
		return true;
	}
	if (CurrentOccupant != nullptr)
	{
		return false;
	}
	APawn* CurrentReservation = IsValid(SeatReservations[SeatIndex]) ? SeatReservations[SeatIndex].Get() : nullptr;
	if (CurrentReservation && CurrentReservation != Pawn)
	{
		return false;
	}

	// Si ya ocupaba otro asiento (cambio de asiento), liberarlo.
	const int32 PreviousSeat = FindSeatIndexForPawn(Pawn);
	if (PreviousSeat != INDEX_NONE)
	{
		SeatOccupants[PreviousSeat] = nullptr;
	}

	CancelSeatReservation(Pawn);
	SeatOccupants[SeatIndex] = Pawn;
	ForceNetUpdate();
	OnRep_SeatOccupants();
	return true;
}

void AAVVehicleBase::VacateSeat(APawn* Pawn)
{
	if (!HasAuthority() || !Pawn)
	{
		return;
	}

	bool bChanged = false;
	bool bWasDriver = false;
	const int32 DriverSeat = GetDriverSeatIndex();
	for (int32 SeatIndex = 0; SeatIndex < SeatOccupants.Num(); ++SeatIndex)
	{
		if (SeatOccupants[SeatIndex] == Pawn)
		{
			SeatOccupants[SeatIndex] = nullptr;
			bChanged = true;
			bWasDriver |= (SeatIndex == DriverSeat);
		}
	}
	CancelSeatReservation(Pawn);

	if (bChanged)
	{
		if (bWasDriver)
		{
			// Sin conductor: cortar entrada y frenar (P13 tambien lo pide; es idempotente).
			SetDriverInputBlocked(true);
		}
		ForceNetUpdate();
		OnRep_SeatOccupants();
	}
}

void AAVVehicleBase::OnRep_SeatOccupants()
{
	CachedCameraDriver.Reset();
	CachedDriverCamera.Reset();
	UpdateCameraBoomTick();
	OnSeatsChanged.Broadcast();
}

// ---------------------------------------------------------------------------------------------------
// Estado / telemetria

EAVVehicleClass AAVVehicleBase::GetVehicleClass() const
{
	const UAVVehicleDefinition* Def = GetVehicleDefinition();
	return Def ? Def->VehicleClass : EAVVehicleClass::Compact;
}

USkeletalMeshComponent* AAVVehicleBase::GetVehicleMesh() const
{
	return GetMesh();
}

FVector AAVVehicleBase::GetVehicleVelocity() const
{
	return GetVelocity();
}

bool AAVVehicleBase::IsVehicleDestroyed() const
{
	return DamageComponent && DamageComponent->IsVehicleDestroyed();
}

float AAVVehicleBase::GetSteeringNormalized() const
{
	// En maquinas sin control local, P04 refleja la entrada replicada por Chaos.
	return AVMovement ? FMath::Clamp(AVMovement->GetAppliedInput().Steering, -1.f, 1.f) : 0.f;
}

bool AAVVehicleBase::GetDriverHandIKTargets(FTransform& OutLeftHand, FTransform& OutRightHand) const
{
	const UAVVehicleDefinition* Def = GetVehicleDefinition();
	const USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (!Def || !VehicleMesh || Def->SteeringWheelBone.IsNone() || VehicleMesh->GetBoneIndex(Def->SteeringWheelBone) == INDEX_NONE)
	{
		return false;
	}

	// El hueso ya incluye el giro procedural del volante (UAVVehicleAnimInstance), las manos lo siguen.
	const FTransform WheelTM = VehicleMesh->GetSocketTransform(Def->SteeringWheelBone, RTS_World);
	OutLeftHand = Def->LeftHandOnWheel * WheelTM;
	OutRightHand = Def->RightHandOnWheel * WheelTM;
	return true;
}

FAVVehicleTelemetry AAVVehicleBase::GetTelemetry() const
{
	using namespace AVVehicleBasePrivate;

	FAVVehicleTelemetry Telemetry;
	Telemetry.SpeedKmh = GetVelocity().Size() * CmSToKmh;
	Telemetry.Location = GetActorLocation();
	Telemetry.Rotation = GetActorRotation();

	if (const UAVVehicleMovementComponent* Move = AVMovement)
	{
		Telemetry.ForwardSpeedKmh = Move->GetForwardSpeed() * CmSToKmh;
		Telemetry.EngineRPM = Move->GetEngineRotationSpeed();
		Telemetry.Gear = Move->GetCurrentGear();
		Telemetry.AppliedInput = Move->GetAppliedInput();
		Telemetry.NumWheels = Move->Wheels.Num();
	}

	if (Dynamics)
	{
		Telemetry.NumWheelsOnGround = Dynamics->GetNumWheelsOnGround();
		Telemetry.bIsInAir = Dynamics->IsAirborne();
		Telemetry.bIsUpsideDown = Dynamics->IsUpsideDown();
	}
	else if (const UAVVehicleMovementComponent* Move = AVMovement)
	{
		const int32 NumStatus = Move->GetNumWheels();
		int32 OnGround = 0;
		for (int32 WheelIndex = 0; WheelIndex < NumStatus; ++WheelIndex)
		{
			OnGround += Move->GetWheelState(WheelIndex).bInContact ? 1 : 0;
		}
		Telemetry.NumWheelsOnGround = OnGround;
		Telemetry.bIsInAir = NumStatus > 0 && OnGround == 0;
		Telemetry.bIsUpsideDown = GetActorUpVector().Z < 0.f;
	}

	if (TireModel)
	{
		Telemetry.DriftAngleDeg = TireModel->GetDriftAngleDeg();
		Telemetry.bAnyWheelSkidding = TireModel->IsAnyWheelSkidding();
	}
	else if (Assists)
	{
		Telemetry.DriftAngleDeg = Assists->GetLastDriftAngleDeg();
	}

	Telemetry.HealthNormalized = DamageComponent ? DamageComponent->GetHealthNormalized() : 1.f;
	return Telemetry;
}

void AAVVehicleBase::ResetVehicleTo(const FTransform& NewTransform)
{
	if (!HasAuthority())
	{
		return;
	}

	SetActorTransform(NewTransform, false, nullptr, ETeleportType::ResetPhysics);
	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		VehicleMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
		VehicleMesh->SetAllPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
	if (AVMovement)
	{
		AVMovement->StopMovementImmediately();
	}

	RawDriverInput.Reset();
	if (Assists)
	{
		Assists->ResetAssistState();
	}
	if (NetComponent)
	{
		// P04: manda la nueva transformada de inmediato a los proxies.
		NetComponent->RequestImmediateNetUpdate();
	}
	ForceNetUpdate();
}

// ---------------------------------------------------------------------------------------------------
// Red

void AAVVehicleBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AAVVehicleBase, VehicleDefinition);
	DOREPLIFETIME(AAVVehicleBase, SeatOccupants);
	DOREPLIFETIME(AAVVehicleBase, DoorStates);
	DOREPLIFETIME(AAVVehicleBase, LockedDoorsMask);
	DOREPLIFETIME(AAVVehicleBase, bDriverInputBlocked);
	DOREPLIFETIME_CONDITION(AAVVehicleBase, bHornActive, COND_SkipOwner);
}

bool AAVVehicleBase::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
	const bool bDefaultRelevant = Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
	return NetComponent ? NetComponent->IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation, bDefaultRelevant) : bDefaultRelevant;
}

// ---------------------------------------------------------------------------------------------------
// Camara

UCameraComponent* AAVVehicleBase::FindDriverCamera() const
{
	APawn* Driver = GetSeatOccupant(GetDriverSeatIndex());
	if (!Driver)
	{
		CachedCameraDriver.Reset();
		CachedDriverCamera.Reset();
		return nullptr;
	}

	if (CachedCameraDriver.Get() != Driver || !CachedDriverCamera.IsValid())
	{
		CachedCameraDriver = Driver;
		CachedDriverCamera.Reset();

		TInlineComponentArray<UCameraComponent*> Cameras(Driver);
		for (UCameraComponent* Candidate : Cameras)
		{
			if (Candidate && Candidate->ComponentHasTag(FAVAnimNames::CameraComponentTag))
			{
				CachedDriverCamera = Candidate;
				break;
			}
		}
	}

	UCameraComponent* DriverCamera = CachedDriverCamera.Get();
	return (DriverCamera && DriverCamera->IsActive()) ? DriverCamera : nullptr;
}

void AAVVehicleBase::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	if (bUseDriverCamera)
	{
		if (UCameraComponent* DriverCamera = FindDriverCamera())
		{
			DriverCamera->GetCameraView(DeltaTime, OutResult);
			return;
		}
	}
	Super::CalcCamera(DeltaTime, OutResult);
}

void AAVVehicleBase::UpdateCameraBoomTick()
{
	if (!CameraBoom)
	{
		return;
	}
	const bool bLocalPlayer = IsLocallyControlled() && Cast<APlayerController>(GetController()) != nullptr;
	const bool bNeedsBoom = bLocalPlayer && (!bUseDriverCamera || FindDriverCamera() == nullptr);
	CameraBoom->SetComponentTickEnabled(bNeedsBoom);
}
