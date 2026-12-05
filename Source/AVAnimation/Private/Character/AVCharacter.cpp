// American Vice - personaje base (P10).

#include "Character/AVCharacter.h"
#include "Character/AVCharacterMovementComponent.h"
#include "Locomotion/AVLocomotionConfig.h"

#include "Camera/AVCameraComponent.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "Recovery/AVRagdollRecoveryComponent.h"
#include "Reactions/AVImpactReactionComponent.h"
#include "Reactions/AVHealthComponent.h"
#include "IK/AVCharacterIKComponent.h"
#include "Traversal/AVTraversalComponent.h"
#include "VehicleInteraction/AVVehicleInteractionComponent.h"

#include "Input/AVInputConfig.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "AVLog.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "MotionWarpingComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Net/UnrealNetwork.h"
#include "Net/Core/PushModel/PushModel.h"

AAVCharacter::AAVCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UAVCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	// El actor no necesita tick propio (todo vive en componentes): ahorra CPU con cientos de personajes.
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// Capsula compatible con SK_Mannequin.
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// La camara (P11) usa la rotacion de control; el personaje gira hacia el movimiento.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		// Defaults iguales a UAVLocomotionConfig; ApplyLocomotionConfig los reemplaza con el asset.
		Movement->bOrientRotationToMovement = true;
		Movement->bUseControllerDesiredRotation = false;
		Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
		Movement->MaxWalkSpeed = 450.f;
		Movement->MaxWalkSpeedCrouched = 180.f;
		Movement->MinAnalogWalkSpeed = 20.f;
		Movement->MaxAcceleration = 1500.f;
		Movement->BrakingDecelerationWalking = 1500.f;
		Movement->BrakingDecelerationFalling = 1500.f;
		Movement->JumpZVelocity = 500.f;
		Movement->AirControl = 0.35f;
		Movement->bCanWalkOffLedgesWhenCrouching = true;
		Movement->GetNavAgentPropertiesRef().bCanCrouch = true;
	}

	if (USkeletalMeshComponent* MeshComponent = GetMesh())
	{
		// Offset estandar del SK_Mannequin dentro de la capsula. La malla y el AnimBP se asignan en el Blueprint.
		MeshComponent->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -96.f), FRotator(0.f, -90.f, 0.f));
		MeshComponent->bEnableUpdateRateOptimizations = true;
		// P05: sin esto el ragdoll completo no simula en servidor dedicado (no se puede cambiar en runtime).
		MeshComponent->bEnablePhysicsOnDedicatedServer = true;
	}

	// Camara de P11 directamente en la capsula (sin spring arm).
	AVCamera = CreateDefaultSubobject<UAVCameraComponent>(TEXT("AVCamera"));
	AVCamera->SetupAttachment(GetCapsuleComponent());

	PhysicalAnimation = CreateDefaultSubobject<UPhysicalAnimationComponent>(TEXT("PhysicalAnimation"));
	Ragdoll = CreateDefaultSubobject<UAVActiveRagdollComponent>(TEXT("ActiveRagdoll"));
	RagdollRecovery = CreateDefaultSubobject<UAVRagdollRecoveryComponent>(TEXT("RagdollRecovery"));
	ImpactReaction = CreateDefaultSubobject<UAVImpactReactionComponent>(TEXT("ImpactReaction"));
	Health = CreateDefaultSubobject<UAVHealthComponent>(TEXT("Health"));
	CharacterIK = CreateDefaultSubobject<UAVCharacterIKComponent>(TEXT("CharacterIK"));
	Traversal = CreateDefaultSubobject<UAVTraversalComponent>(TEXT("Traversal"));
	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));
	VehicleInteraction = CreateDefaultSubobject<UAVVehicleInteractionComponent>(TEXT("VehicleInteraction"));
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

void AAVCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// Red: frecuencia/relevancia del personaje (propiedades estandar para que Iris/ReplicationGraph las usen).
	SetNetUpdateFrequency(CharacterNetUpdateFrequency);
	SetMinNetUpdateFrequency(FMath::Min(CharacterMinNetUpdateFrequency, CharacterNetUpdateFrequency));
	SetNetCullDistanceSquared(FMath::Square(CharacterNetCullDistance));

	if (USkeletalMeshComponent* MeshComponent = GetMesh())
	{
		MeshComponent->VisibilityBasedAnimTickOption = (GetNetMode() == NM_DedicatedServer)
			? DedicatedServerAnimTickOption
			: ClientAnimTickOption;
	}

	ApplyLocomotionConfig();
}

void AAVCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (Ragdoll)
	{
		Ragdoll->InitializeRagdoll(GetMesh(), PhysicalAnimation.Get());
	}
	if (RagdollRecovery)
	{
		RagdollRecovery->InitializeRecovery(Ragdoll.Get(), GetMesh(), GetCapsuleComponent());
	}

	UpdateRotationMode();
}

void AAVCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// El duenio predice su propio estado; el resto lo recibe (push model: solo se envia al cambiar).
	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	Params.Condition = COND_SkipOwner;
	DOREPLIFETIME_WITH_PARAMS_FAST(AAVCharacter, bIsSprinting, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(AAVCharacter, bIsAiming, Params);
}

bool AAVCharacter::ShouldReplicateAcceleration() const
{
	return bReplicateAccelerationToProxies || Super::ShouldReplicateAcceleration();
}

// ------------------------------------------------------------------------------------------------
// Getters
// ------------------------------------------------------------------------------------------------

UAVCameraComponent* AAVCharacter::GetAVCamera() const { return AVCamera.Get(); }
UCameraComponent* AAVCharacter::GetFollowCamera() const { return AVCamera.Get(); }
UPhysicalAnimationComponent* AAVCharacter::GetPhysicalAnimationComponent() const { return PhysicalAnimation.Get(); }
UAVActiveRagdollComponent* AAVCharacter::GetRagdollComponent() const { return Ragdoll.Get(); }
UAVRagdollRecoveryComponent* AAVCharacter::GetRecoveryComponent() const { return RagdollRecovery.Get(); }
UAVImpactReactionComponent* AAVCharacter::GetImpactReactionComponent() const { return ImpactReaction.Get(); }
UAVHealthComponent* AAVCharacter::GetHealthComponent() const { return Health.Get(); }
UAVCharacterIKComponent* AAVCharacter::GetIKComponent() const { return CharacterIK.Get(); }
UAVTraversalComponent* AAVCharacter::GetTraversalComponent() const { return Traversal.Get(); }
UMotionWarpingComponent* AAVCharacter::GetMotionWarpingComponent() const { return MotionWarping.Get(); }
UAVVehicleInteractionComponent* AAVCharacter::GetVehicleInteractionComponent() const { return VehicleInteraction.Get(); }

UAVCharacterMovementComponent* AAVCharacter::GetAVCharacterMovement() const
{
	return Cast<UAVCharacterMovementComponent>(GetCharacterMovement());
}

const UAVInputConfig* AAVCharacter::GetInputConfig() const
{
	return UAVInputConfig::Resolve(InputConfig.Get());
}

UAVLocomotionConfig* AAVCharacter::GetLocomotionConfig() const
{
	if (LocomotionConfig)
	{
		return LocomotionConfig.Get();
	}
	return UAVLocomotionConfig::GetFallbackConfig();
}

// ------------------------------------------------------------------------------------------------
// Estado de locomocion
// ------------------------------------------------------------------------------------------------

bool AAVCharacter::IsInAnyVehicleState() const
{
	const IAVVehicleOccupantInterface* Occupant = Cast<IAVVehicleOccupantInterface>(VehicleInteraction.Get());
	return Occupant && Occupant->GetVehicleState() != EAVCharacterVehicleState::None;
}

namespace AVCharacterPrivate
{
	/** Estados de ragdoll que impiden la locomocion normal (HitReaction es parcial y no bloquea). */
	static bool IsRagdollBlocking(const UObject* RagdollObject)
	{
		const IAVRagdollInterface* RagdollInterface = Cast<IAVRagdollInterface>(RagdollObject);
		if (!RagdollInterface)
		{
			return false;
		}
		const EAVRagdollState State = RagdollInterface->GetRagdollState();
		return State != EAVRagdollState::Normal && State != EAVRagdollState::HitReaction;
	}
}

bool AAVCharacter::CanSprintNow() const
{
	return !IsInAnyVehicleState() && !AVCharacterPrivate::IsRagdollBlocking(Ragdoll.Get());
}

bool AAVCharacter::CanAimNow() const
{
	return !IsInAnyVehicleState() && !AVCharacterPrivate::IsRagdollBlocking(Ragdoll.Get());
}

bool AAVCharacter::IsAiming() const
{
	return bIsAiming && CanAimNow();
}

bool AAVCharacter::IsSprinting() const
{
	if (!bIsSprinting || IsCrouched() || !CanSprintNow())
	{
		return false;
	}
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	if (Config && Config->bAimingBlocksSprint && IsAiming())
	{
		return false;
	}
	return true;
}

EAVGait AAVCharacter::GetGait() const
{
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	return Config ? Config->ClassifyGait(GetVelocity().Size2D()) : EAVGait::Jog;
}

EAVStance AAVCharacter::GetStance() const
{
	return IsCrouched() ? EAVStance::Crouching : EAVStance::Standing;
}

float AAVCharacter::GetWoundedAmount() const
{
	return Health ? Health->GetWoundedAmount() : 0.f;
}

void AAVCharacter::SetSprintingInternal(bool bNewSprinting)
{
	if (bIsSprinting != bNewSprinting)
	{
		bIsSprinting = bNewSprinting;
		MARK_PROPERTY_DIRTY_FROM_NAME(AAVCharacter, bIsSprinting, this);
	}
	if (UAVCharacterMovementComponent* Movement = GetAVCharacterMovement())
	{
		Movement->SetWantsToSprint(bNewSprinting);
	}
}

void AAVCharacter::SetAimingInternal(bool bNewAiming)
{
	if (bIsAiming != bNewAiming)
	{
		bIsAiming = bNewAiming;
		MARK_PROPERTY_DIRTY_FROM_NAME(AAVCharacter, bIsAiming, this);
	}
	if (UAVCharacterMovementComponent* Movement = GetAVCharacterMovement())
	{
		Movement->SetWantsToAim(bNewAiming);
	}
	UpdateRotationMode();
}

void AAVCharacter::SetSprinting(bool bNewSprinting)
{
	// Solo el servidor o el cliente que controla pueden cambiar la intencion.
	if (!HasAuthority() && !IsLocallyControlled())
	{
		return;
	}
	if (bNewSprinting && !bOnFootInputEnabled)
	{
		bNewSprinting = false;
	}
	if (bIsSprinting == bNewSprinting)
	{
		return;
	}

	SetSprintingInternal(bNewSprinting);
	if (!HasAuthority())
	{
		ServerSetSprinting(bNewSprinting);
	}
}

void AAVCharacter::SetAiming(bool bNewAiming)
{
	if (!HasAuthority() && !IsLocallyControlled())
	{
		return;
	}
	if (bNewAiming && !bOnFootInputEnabled)
	{
		bNewAiming = false;
	}
	if (bIsAiming == bNewAiming)
	{
		return;
	}

	SetAimingInternal(bNewAiming);
	if (!HasAuthority())
	{
		ServerSetAiming(bNewAiming);
	}
}

bool AAVCharacter::ServerSetSprinting_Validate(bool bNewSprinting)
{
	// Un bool no puede ser absurdo; el spam se limita en la implementacion (sin desconectar).
	return true;
}

void AAVCharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
	if (!ConsumeServerStateChangeBudget())
	{
		return;
	}
	SetSprintingInternal(bNewSprinting);
}

bool AAVCharacter::ServerSetAiming_Validate(bool bNewAiming)
{
	return true;
}

void AAVCharacter::ServerSetAiming_Implementation(bool bNewAiming)
{
	if (!ConsumeServerStateChangeBudget())
	{
		return;
	}
	SetAimingInternal(bNewAiming);
}

bool AAVCharacter::ConsumeServerStateChangeBudget()
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now - ServerStateChangeWindowStart >= 1.0)
	{
		ServerStateChangeWindowStart = Now;
		ServerStateChangeCount = 0;
	}
	++ServerStateChangeCount;
	if (ServerStateChangeCount > MaxServerStateChangesPerSecond)
	{
		UE_LOG(LogAVAnimation, Verbose, TEXT("%s: cambio de estado ignorado (limite de %d/s)."), *GetNameSafe(this), MaxServerStateChangesPerSecond);
		return false;
	}
	return true;
}

void AAVCharacter::OnRep_IsAiming()
{
	UpdateRotationMode();
}

void AAVCharacter::UpdateRotationMode()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Movement)
	{
		return;
	}
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	const bool bAim = IsAiming();

	// A pie: el personaje gira hacia el movimiento. Apuntando: gira hacia la camara (rotacion de control).
	Movement->bOrientRotationToMovement = !bAim;
	Movement->bUseControllerDesiredRotation = bAim;
	const float YawRate = Config ? (bAim ? Config->AimingRotationRateYaw : Config->RotationRateYaw) : 540.f;
	Movement->RotationRate = FRotator(0.f, YawRate, 0.f);
}

void AAVCharacter::ApplyLocomotionConfig()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	if (!Movement || !Config)
	{
		return;
	}

	// MaxWalkSpeed es la base; UAVCharacterMovementComponent::GetMaxSpeed aplica sprint/apuntado/herido.
	Movement->MaxWalkSpeed = Config->JogSpeed;
	Movement->MaxWalkSpeedCrouched = Config->CrouchSpeed;
	Movement->MinAnalogWalkSpeed = Config->MinAnalogWalkSpeed;
	Movement->MaxAcceleration = Config->MaxAcceleration;
	Movement->BrakingDecelerationWalking = Config->BrakingDecelerationWalking;
	Movement->BrakingDecelerationFalling = Config->BrakingDecelerationFalling;
	Movement->GroundFriction = Config->GroundFriction;
	Movement->JumpZVelocity = Config->JumpZVelocity;
	Movement->AirControl = Config->AirControl;

	UpdateRotationMode();
}

void AAVCharacter::ToggleCrouch()
{
	if (IsCrouched())
	{
		UnCrouch();
	}
	else
	{
		Crouch();
	}
}

void AAVCharacter::SetOnFootInputEnabled(bool bEnabled)
{
	if (bOnFootInputEnabled == bEnabled)
	{
		return;
	}
	bOnFootInputEnabled = bEnabled;

	if (!bEnabled)
	{
		// Cortar intenciones activas para que no queden "pegadas" al volver.
		SetSprinting(false);
		SetAiming(false);
		ConsumeMovementInputVector();
	}
}

void AAVCharacter::ResetLocomotionIntents()
{
	// Sin RPC: servidor y cliente duenio lo hacen cada uno al cambiar de controlador.
	SetSprintingInternal(false);
	SetAimingInternal(false);
}

// ------------------------------------------------------------------------------------------------
// Entrada
// ------------------------------------------------------------------------------------------------

void AAVCharacter::NotifyControllerChanged()
{
	APlayerController* OldPlayerController = Cast<APlayerController>(PreviousController.Get());
	APlayerController* NewPlayerController = Cast<APlayerController>(GetController());

	if (OldPlayerController && OldPlayerController != NewPlayerController)
	{
		RemoveOnFootMappingContext(OldPlayerController);
	}

	ResetLocomotionIntents();

	Super::NotifyControllerChanged();

	if (NewPlayerController)
	{
		AddOnFootMappingContext(NewPlayerController);
	}
}

void AAVCharacter::AddOnFootMappingContext(APlayerController* PlayerController) const
{
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}
	const UAVInputConfig* Config = GetInputConfig();
	const UInputMappingContext* Context = Config ? Config->OnFootMappingContext.Get() : nullptr;
	if (!Context)
	{
		UE_LOG(LogAVAnimation, Warning, TEXT("%s: no hay OnFootMappingContext en UAVInputConfig."), *GetNameSafe(this));
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
	{
		if (!Subsystem->HasMappingContext(Context))
		{
			Subsystem->AddMappingContext(Context, Config->OnFootContextPriority);
		}
	}
}

void AAVCharacter::RemoveOnFootMappingContext(APlayerController* PlayerController) const
{
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}
	const UAVInputConfig* Config = GetInputConfig();
	const UInputMappingContext* Context = Config ? Config->OnFootMappingContext.Get() : nullptr;
	if (!Context)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
	{
		if (Subsystem->HasMappingContext(Context))
		{
			Subsystem->RemoveMappingContext(Context);
		}
	}
}

void AAVCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput)
	{
		UE_LOG(LogAVAnimation, Error, TEXT("%s: el InputComponent no es UEnhancedInputComponent; no hay entrada a pie."), *GetNameSafe(this));
		return;
	}

	const UAVInputConfig* Config = GetInputConfig();
	if (!Config)
	{
		UE_LOG(LogAVAnimation, Error, TEXT("%s: no hay UAVInputConfig (ni default de codigo)."), *GetNameSafe(this));
		return;
	}

	// Ejes: Triggered. Botones (sin triggers en el default): Started/Completed.
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Move))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Triggered, this, &AAVCharacter::Input_Move);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Look))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Triggered, this, &AAVCharacter::Input_Look);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Jump))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_JumpStarted);
		EnhancedInput->BindAction(Action, ETriggerEvent::Completed, this, &AAVCharacter::Input_JumpCompleted);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Sprint))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_SprintStarted);
		EnhancedInput->BindAction(Action, ETriggerEvent::Completed, this, &AAVCharacter::Input_SprintCompleted);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Crouch))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_CrouchStarted);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Aim))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_AimStarted);
		EnhancedInput->BindAction(Action, ETriggerEvent::Completed, this, &AAVCharacter::Input_AimCompleted);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::Interact))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_InteractStarted);
	}
	if (const UInputAction* Action = Config->FindAction(EAVInputAction::CameraSwitchShoulder))
	{
		EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &AAVCharacter::Input_CameraSwitchShoulder);
	}
}

void AAVCharacter::Input_Move(const FInputActionValue& Value)
{
	AController* CurrentController = GetController();
	if (!bOnFootInputEnabled || !CurrentController)
	{
		return;
	}
	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator YawRotation(0.f, CurrentController->GetControlRotation().Yaw, 0.f);
	const FRotationMatrix YawMatrix(YawRotation);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), Axis.Y);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), Axis.X);
}

void AAVCharacter::Input_Look(const FInputActionValue& Value)
{
	if (!GetController())
	{
		return;
	}
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AAVCharacter::Input_JumpStarted()
{
	if (!bOnFootInputEnabled)
	{
		return;
	}
	// Primero traversal (P12); si no hay accion, salto normal.
	if (Traversal && Traversal->TryTraversal())
	{
		return;
	}
	Jump();
}

void AAVCharacter::Input_JumpCompleted()
{
	StopJumping();
}

void AAVCharacter::Input_SprintStarted()
{
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	if (Config && Config->bSprintIsToggle)
	{
		SetSprinting(!bIsSprinting);
	}
	else
	{
		SetSprinting(true);
	}
}

void AAVCharacter::Input_SprintCompleted()
{
	const UAVLocomotionConfig* Config = GetLocomotionConfig();
	if (!Config || !Config->bSprintIsToggle)
	{
		SetSprinting(false);
	}
}

void AAVCharacter::Input_CrouchStarted()
{
	if (!bOnFootInputEnabled)
	{
		return;
	}
	ToggleCrouch();
}

void AAVCharacter::Input_AimStarted()
{
	SetAiming(true);
}

void AAVCharacter::Input_AimCompleted()
{
	SetAiming(false);
}

void AAVCharacter::Input_InteractStarted()
{
	// Siempre disponible: el pasajero usa Interact para salir (P13).
	if (VehicleInteraction)
	{
		VehicleInteraction->HandleInteractInput();
	}
}

void AAVCharacter::Input_CameraSwitchShoulder()
{
	if (AVCamera)
	{
		AVCamera->ToggleShoulder();
	}
}
