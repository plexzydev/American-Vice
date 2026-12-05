// American Vice - AnimInstance base del personaje (P10).

#include "Locomotion/AVCharacterAnimInstance.h"
#include "Locomotion/AVLocomotionConfig.h"
#include "Character/AVCharacter.h"

#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "Recovery/AVRagdollRecoveryComponent.h"
#include "IK/AVCharacterIKComponent.h"
#include "Traversal/AVTraversalComponent.h"
#include "VehicleInteraction/AVVehicleInteractionComponent.h"

#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "AVImpactLibrary.h"
#include "AVAnimNames.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"

namespace AVAnimInstancePrivate
{
	/** Ragdoll completo: la capsula no representa la pose, no tiene sentido la trayectoria ni Motion Matching. */
	static bool IsFullRagdollState(EAVRagdollState State)
	{
		return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious || State == EAVRagdollState::Dead;
	}
}

UAVCharacterAnimInstance::UAVCharacterAnimInstance()
{
	RagdollPoseSnapshotName = FAVAnimNames::RagdollPoseSnapshot;
}

UPoseSearchDatabase* UAVCharacterAnimInstance::GetActiveMotionMatchingDatabase() const
{
	return ActiveDatabase;
}

UAVLocomotionConfig* UAVCharacterAnimInstance::GetActiveLocomotionConfig() const
{
	return ActiveConfig.Get();
}

void UAVCharacterAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	OwnerCharacter = Cast<ACharacter>(GetOwningActor());
	OwnerAVCharacter = Cast<AAVCharacter>(OwnerCharacter.Get());

	GameThreadData = FAVAnimGameThreadSnapshot();
	TrajectoryDerived = FPoseSearchTrajectoryData::FDerived();
	TrajectoryState = FPoseSearchTrajectoryData::FState();
	Trajectory.Samples.Reset();
	ActiveDatabase = nullptr;
	bHasPreviousYaw = false;
	bTrajectoryValid = false;

	if (OwnerCharacter)
	{
		// Evita un pico de velocidad de giro del controlador en el primer update.
		TrajectoryState.DesiredControllerYawLastUpdate = OwnerCharacter->GetViewRotation().Yaw;
	}
}

void UAVCharacterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	GatherGameThreadData(DeltaSeconds);
}

void UAVCharacterAnimInstance::GatherGameThreadData(float DeltaSeconds)
{
	FAVAnimGameThreadSnapshot& Snapshot = GameThreadData;
	Snapshot = FAVAnimGameThreadSnapshot();

	// El personaje puede asignarse despues de inicializar (preview del editor, cambio de malla).
	if (!OwnerCharacter)
	{
		OwnerCharacter = Cast<ACharacter>(GetOwningActor());
		OwnerAVCharacter = Cast<AAVCharacter>(OwnerCharacter.Get());
	}

	ACharacter* Character = OwnerCharacter.Get();
	if (!Character)
	{
		ActiveConfig = LocomotionConfigOverride ? LocomotionConfigOverride.Get() : nullptr;
		return;
	}

	AAVCharacter* AVCharacter = OwnerAVCharacter.Get();

	// Config: override del AnimBP > personaje > default de codigo.
	if (LocomotionConfigOverride)
	{
		ActiveConfig = LocomotionConfigOverride.Get();
	}
	else if (AVCharacter)
	{
		ActiveConfig = AVCharacter->GetLocomotionConfig();
	}
	else
	{
		ActiveConfig = UAVLocomotionConfig::GetFallbackConfig();
	}
	const UAVLocomotionConfig* Config = ActiveConfig.Get();

	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();

	Snapshot.bValid = true;
	Snapshot.Velocity = Character->GetVelocity();
	Snapshot.Acceleration = Movement ? Movement->GetCurrentAcceleration() : FVector::ZeroVector;
	Snapshot.ActorRotation = Character->GetActorRotation();
	Snapshot.AimRotation = Character->GetBaseAimRotation();
	Snapshot.bIsFalling = Movement && Movement->IsFalling();
	Snapshot.bIsCrouching = Character->IsCrouched();

	if (AVCharacter)
	{
		Snapshot.bIsSprinting = AVCharacter->IsSprinting();
		Snapshot.bIsAiming = AVCharacter->IsAiming();
		Snapshot.WoundedAmount = AVCharacter->GetWoundedAmount();

		// Vehiculo (P13 + interfaz del vehiculo de P03).
		if (const IAVVehicleOccupantInterface* Occupant = Cast<IAVVehicleOccupantInterface>(AVCharacter->GetVehicleInteractionComponent()))
		{
			Snapshot.VehicleState = Occupant->GetVehicleState();
			Snapshot.bIsInVehicle = Occupant->IsInVehicle();
			if (Snapshot.VehicleState != EAVCharacterVehicleState::None)
			{
				if (const IAVVehicleInterface* Vehicle = UAVImpactLibrary::FindVehicle(Occupant->GetCurrentVehicle()))
				{
					const int32 SeatIndex = Occupant->GetCurrentSeatIndex();
					const bool bIsDriver = SeatIndex != INDEX_NONE && SeatIndex == Vehicle->GetDriverSeatIndex();
					Snapshot.VehicleClass = Vehicle->GetVehicleClass();
					Snapshot.SeatRole = bIsDriver ? EAVSeatRole::Driver : EAVSeatRole::Passenger;
					Snapshot.VehicleSteering = (bIsDriver && Snapshot.bIsInVehicle) ? Vehicle->GetSteeringNormalized() : 0.f;
				}
			}
		}

		// Ragdoll (P05).
		if (const IAVRagdollInterface* Ragdoll = Cast<IAVRagdollInterface>(AVCharacter->GetRagdollComponent()))
		{
			Snapshot.RagdollState = Ragdoll->GetRagdollState();
			Snapshot.RagdollBlendWeight = Ragdoll->GetPhysicsBlendWeight();
		}

		// Recuperacion (P07): el AnimBP mezcla desde el snapshot con este alpha.
		if (const UAVRagdollRecoveryComponent* Recovery = AVCharacter->GetRecoveryComponent())
		{
			Snapshot.bIsRecovering = Recovery->IsRecovering();
			RecoveryBlendAlpha = Recovery->GetRecoveryBlendAlpha();
			const FName SnapshotName = Recovery->GetPoseSnapshotName();
			RagdollPoseSnapshotName = SnapshotName.IsNone() ? FAVAnimNames::RagdollPoseSnapshot : SnapshotName;
		}
		else
		{
			RecoveryBlendAlpha = 0.f;
		}

		// Traversal (P12).
		if (const UAVTraversalComponent* Traversal = AVCharacter->GetTraversalComponent())
		{
			Snapshot.bIsTraversing = Traversal->IsTraversing();
			Snapshot.TraversalType = Traversal->GetCurrentTraversalType();
		}

		// IK (P11): copia por valor; el AnimBP la lee en el hilo de animacion.
		if (const UAVCharacterIKComponent* IK = AVCharacter->GetIKComponent())
		{
			IKData = IK->GetIKAnimData();
		}
	}

	// Distancia al piso.
	if (Movement && Movement->IsMovingOnGround())
	{
		Snapshot.GroundDistance = Movement->CurrentFloor.bBlockingHit ? FMath::Max(0.f, Movement->CurrentFloor.FloorDist) : 0.f;
	}
	else if (Config)
	{
		Snapshot.GroundDistance = Config->GroundTraceDistance;

		const USkeletalMeshComponent* MeshComponent = GetOwningComponent();
		const bool bRelevantForTrace = Character->IsLocallyControlled() || (MeshComponent && MeshComponent->WasRecentlyRendered(0.2f));
		UWorld* World = Character->GetWorld();
		if (Snapshot.bIsFalling && Config->bTraceGroundDistanceInAir && bRelevantForTrace && World && Config->GroundTraceDistance > 0.f)
		{
			const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
			const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f;
			const FVector Start = Character->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
			const FVector End = Start - FVector(0.f, 0.f, Config->GroundTraceDistance);

			FCollisionQueryParams Params(SCENE_QUERY_STAT(AVAnimGroundDistance), false, Character);
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, Start, End, Config->GroundTraceChannel.GetValue(), Params))
			{
				Snapshot.GroundDistance = Hit.Distance;
			}
		}
	}

	// Trayectoria: los datos del CMC se leen aca (game thread); la simulacion corre en el hilo de animacion.
	bool bGenerateTrajectory = Config != nullptr
		&& Movement != nullptr
		&& DeltaSeconds > UE_SMALL_NUMBER
		&& !Snapshot.bIsInVehicle
		&& !AVAnimInstancePrivate::IsFullRagdollState(Snapshot.RagdollState);

	if (bGenerateTrajectory && !Character->IsLocallyControlled())
	{
		const UWorld* World = Character->GetWorld();
		const bool bDedicatedServer = World && World->GetNetMode() == NM_DedicatedServer;
		if (bDedicatedServer)
		{
			bGenerateTrajectory = Config->bGenerateTrajectoryOnDedicatedServer;
		}
		else
		{
			if (Character->GetLocalRole() == ROLE_SimulatedProxy && !Config->bGenerateTrajectoryForSimulatedProxies)
			{
				bGenerateTrajectory = false;
			}
			const USkeletalMeshComponent* MeshComponent = GetOwningComponent();
			if (bGenerateTrajectory && Config->TrajectoryRequiresRenderedWithin > 0.f && MeshComponent
				&& !MeshComponent->WasRecentlyRendered(Config->TrajectoryRequiresRenderedWithin))
			{
				bGenerateTrajectory = false;
			}
		}
	}

	Snapshot.bGenerateTrajectory = bGenerateTrajectory
		&& Config->TrajectoryData.UpdateData(DeltaSeconds, Character, TrajectoryDerived, TrajectoryState);
}

void UAVCharacterAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	const FAVAnimGameThreadSnapshot& Snapshot = GameThreadData;
	const UAVLocomotionConfig* Config = ActiveConfig.Get();
	FAVLocomotionAnimData& Data = LocomotionData;

	if (!Snapshot.bValid || !Config)
	{
		bTrajectoryValid = false;
		bShouldUseMotionMatching = false;
		bDatabaseChangedThisUpdate = false;
		return;
	}

	// ---- Movimiento ----
	Data.Velocity = Snapshot.Velocity;
	Data.Acceleration = Snapshot.Acceleration;
	Data.Speed2D = static_cast<float>(Snapshot.Velocity.Size2D());
	Data.VerticalSpeed = static_cast<float>(Snapshot.Velocity.Z);
	Data.bIsMoving = Data.Speed2D > Config->MovingSpeedThreshold;
	Data.bHasAcceleration = Snapshot.Acceleration.SizeSquared2D() > UE_KINDA_SMALL_NUMBER;
	Data.bIsInAir = Snapshot.bIsFalling;
	Data.bIsCrouching = Snapshot.bIsCrouching;
	Data.bIsSprinting = Snapshot.bIsSprinting;
	Data.bIsAiming = Snapshot.bIsAiming;
	Data.Stance = Snapshot.bIsCrouching ? EAVStance::Crouching : EAVStance::Standing;
	Data.Gait = Config->ClassifyGait(Data.Speed2D);
	Data.WoundedAmount = Snapshot.WoundedAmount;
	Data.GroundDistance = Snapshot.GroundDistance;

	const float ActorYaw = static_cast<float>(Snapshot.ActorRotation.Yaw);
	Data.Direction = Data.bIsMoving ? static_cast<float>(FRotator::NormalizeAxis(Snapshot.Velocity.Rotation().Yaw - ActorYaw)) : 0.f;

	// Velocidad de giro e inclinacion.
	if (bHasPreviousYaw && DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		Data.YawRate = static_cast<float>(FRotator::NormalizeAxis(ActorYaw - PreviousActorYaw)) / DeltaSeconds;
	}
	else
	{
		Data.YawRate = 0.f;
	}
	PreviousActorYaw = ActorYaw;
	bHasPreviousYaw = true;

	float TargetLean = 0.f;
	if (Data.bIsMoving && !Data.bIsInAir && !Snapshot.bIsInVehicle)
	{
		const float SpeedFactor = Config->JogSpeed > UE_KINDA_SMALL_NUMBER ? FMath::Clamp(Data.Speed2D / Config->JogSpeed, 0.f, 1.5f) : 1.f;
		TargetLean = FMath::Clamp(Data.YawRate * Config->LeanPerYawRate * SpeedFactor, -Config->MaxLeanAngle, Config->MaxLeanAngle);
	}
	Data.LeanAngle = FMath::FInterpTo(Data.LeanAngle, TargetLean, DeltaSeconds, Config->LeanInterpSpeed);

	// Apuntado relativo al actor.
	Data.AimYaw = static_cast<float>(FRotator::NormalizeAxis(Snapshot.AimRotation.Yaw - ActorYaw));
	Data.AimPitch = FMath::Clamp(static_cast<float>(FRotator::NormalizeAxis(Snapshot.AimRotation.Pitch)), -90.f, 90.f);

	// ---- Vehiculo / ragdoll / traversal ----
	Data.VehicleState = Snapshot.VehicleState;
	Data.bIsInVehicle = Snapshot.bIsInVehicle;
	Data.SeatRole = Snapshot.SeatRole;
	Data.VehicleClass = Snapshot.VehicleClass;
	Data.VehicleSteering = Snapshot.VehicleSteering;
	Data.RagdollState = Snapshot.RagdollState;
	Data.RagdollBlendWeight = Snapshot.RagdollBlendWeight;
	Data.bIsRecovering = Snapshot.bIsRecovering;
	Data.bIsTraversing = Snapshot.bIsTraversing;
	Data.TraversalType = Snapshot.TraversalType;

	bShouldUseMotionMatching = !Snapshot.bIsInVehicle && !AVAnimInstancePrivate::IsFullRagdollState(Snapshot.RagdollState);

	UpdateDatabaseSelection_AnyThread();
	UpdateTrajectory_AnyThread(DeltaSeconds);
}

void UAVCharacterAnimInstance::UpdateDatabaseSelection_AnyThread()
{
	const UAVLocomotionConfig* Config = ActiveConfig.Get();
	FAVLocomotionAnimData& Data = LocomotionData;

	// Prioridad: aire > agachado > apuntando > herido > sprint > de pie.
	EAVLocomotionDatabaseKey Key = EAVLocomotionDatabaseKey::Standing;
	if (Data.bIsInAir)
	{
		Key = EAVLocomotionDatabaseKey::InAir;
	}
	else if (Data.bIsCrouching)
	{
		Key = EAVLocomotionDatabaseKey::Crouching;
	}
	else if (Data.bIsAiming)
	{
		Key = EAVLocomotionDatabaseKey::Aiming;
	}
	else if (Config && Data.WoundedAmount >= Config->WoundedDatabaseThreshold && Config->WoundedDatabaseThreshold > 0.f)
	{
		Key = EAVLocomotionDatabaseKey::Wounded;
	}
	else if (Data.bIsSprinting)
	{
		Key = EAVLocomotionDatabaseKey::Sprinting;
	}

	UPoseSearchDatabase* NewDatabase = Config ? Config->FindDatabase(Key, true) : nullptr;
	bDatabaseChangedThisUpdate = (NewDatabase != ActiveDatabase);
	ActiveDatabase = NewDatabase;
	Data.DatabaseKey = Key;
}

void UAVCharacterAnimInstance::UpdateTrajectory_AnyThread(float DeltaSeconds)
{
	const UAVLocomotionConfig* Config = ActiveConfig.Get();
	if (!Config || !GameThreadData.bGenerateTrajectory || DeltaSeconds <= UE_SMALL_NUMBER)
	{
		if (bTrajectoryValid)
		{
			// Al volver (salir del vehiculo, levantarse) se reinicia el historial: evita muestras de otra posicion.
			Trajectory.Samples.Reset();
		}
		bTrajectoryValid = false;
		return;
	}

	FPoseSearchTrajectoryData::FSampling Sampling;
	Sampling.NumHistorySamples = FMath::Max(0, Config->HistoryCount);
	Sampling.SecondsPerHistorySample = Config->HistorySamplingInterval;
	Sampling.NumPredictionSamples = FMath::Max(0, Config->PredictionCount);
	Sampling.SecondsPerPredictionSample = FMath::Max(UE_KINDA_SMALL_NUMBER, Config->PredictionSamplingInterval);

	// Mismo pipeline que UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory, pero con los datos
	// del CMC ya copiados en game thread (no se toca ningun UObject del personaje desde este hilo).
	UPoseSearchTrajectoryLibrary::InitTrajectorySamples(Trajectory, TrajectoryDerived.Position, TrajectoryDerived.Facing, Sampling, DeltaSeconds);
	UPoseSearchTrajectoryLibrary::UpdateHistory_TransformHistory(Trajectory, TrajectoryDerived.Position, TrajectoryDerived.Velocity, Sampling, DeltaSeconds);
	UPoseSearchTrajectoryLibrary::UpdatePrediction_SimulateCharacterMovement(Trajectory, Config->TrajectoryData, TrajectoryDerived, Sampling, DeltaSeconds);

	bTrajectoryValid = true;
}
