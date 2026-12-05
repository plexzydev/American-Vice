// American Vice - entrar y salir de vehiculos (P13).

#include "VehicleInteraction/AVVehicleInteractionComponent.h"
#include "VehicleInteraction/AVVehicleEntryDefinition.h"
#include "Character/AVCharacter.h"

#include "AVAnimNames.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "MotionWarpingComponent.h"
#include "Net/UnrealNetwork.h"
#include "Net/Core/PushModel/PushModel.h"
#include "TimerManager.h"

namespace AVVehicleInteractionPrivate
{
	/** cm/s -> km/h */
	static constexpr float CmPerSecToKmh = 0.036f;

	/** Asiento por indice (por SeatIndex; si no coincide, por posicion en el array). */
	static const FAVSeatInfo* FindSeatInfo(const TArray<FAVSeatInfo>& Seats, int32 SeatIndex)
	{
		for (const FAVSeatInfo& Seat : Seats)
		{
			if (Seat.SeatIndex == SeatIndex)
			{
				return &Seat;
			}
		}
		return Seats.IsValidIndex(SeatIndex) ? &Seats[SeatIndex] : nullptr;
	}

	/** Puerta por indice (por DoorIndex; si no coincide, por posicion en el array). */
	static const FAVDoorInfo* FindDoorInfo(const TArray<FAVDoorInfo>& Doors, int32 DoorIndex)
	{
		if (DoorIndex == INDEX_NONE)
		{
			return nullptr;
		}
		for (const FAVDoorInfo& Door : Doors)
		{
			if (Door.DoorIndex == DoorIndex)
			{
				return &Door;
			}
		}
		return Doors.IsValidIndex(DoorIndex) ? &Doors[DoorIndex] : nullptr;
	}
}

UAVVehicleInteractionComponent::UAVVehicleInteractionComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Tick solo mientras hay una interaccion activa (UpdateTickState); a pie no cuesta nada.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida / red
// ------------------------------------------------------------------------------------------------

void UAVVehicleInteractionComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APawn* Pawn = GetPawnOwner())
	{
		Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UAVVehicleInteractionComponent::HandleOwnerControllerChanged);
	}

	PreloadMontages();
	UpdateLocalInputState();
	UpdateTickState();
}

void UAVVehicleInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* Pawn = GetPawnOwner())
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UAVVehicleInteractionComponent::HandleOwnerControllerChanged);
	}

	if (MontagePreloadHandle.IsValid())
	{
		MontagePreloadHandle->ReleaseHandle();
		MontagePreloadHandle.Reset();
	}

	// Personaje destruido dentro de un vehiculo: liberar asiento/reserva y la posesion del vehiculo.
	if (HasOwnerAuthority() && NetState.State != EAVCharacterVehicleState::None
		&& (EndPlayReason == EEndPlayReason::Destroyed || EndPlayReason == EEndPlayReason::RemovedFromWorld))
	{
		ServerCleanupOnOwnerRemoved();
	}

	Super::EndPlay(EndPlayReason);
}

void UAVVehicleInteractionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(UAVVehicleInteractionComponent, NetState, Params);
}

void UAVVehicleInteractionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (HasOwnerAuthority())
	{
		ServerTickStateMachine();
	}
	if (IsOwnerLocallyControlled())
	{
		LocalTickDriveToEntry();
	}
}

void UAVVehicleInteractionComponent::OnRep_NetState(const FAVVehicleInteractionNetState& OldNetState)
{
	const bool bWasPredicting = bPredictingEntry;
	const bool bNewTransition = (NetState.Counter != LastAppliedCounter);
	LastAppliedCounter = NetState.Counter;

	// El servidor confirmo la entrada: termina la prediccion sin anunciar (el estado sigue siendo "entrando").
	if (bPredictingEntry && NetState.State != EAVCharacterVehicleState::None)
	{
		ClearPrediction(false);
	}

	ApplyStateLocal(OldNetState, NetState, bNewTransition);

	const EAVCharacterVehicleState EffectiveOld = (bWasPredicting && OldNetState.State == EAVCharacterVehicleState::None)
		? EAVCharacterVehicleState::MovingToDoor
		: OldNetState.State;
	if (EffectiveOld != NetState.State)
	{
		BroadcastStateChange(EffectiveOld, NetState.State);
	}
}

void UAVVehicleInteractionComponent::HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (bPredictingEntry && !IsOwnerLocallyControlled())
	{
		ClearPrediction(true);
	}
	UpdateLocalInputState();
	UpdateTickState();
}

// ------------------------------------------------------------------------------------------------
// API publica
// ------------------------------------------------------------------------------------------------

void UAVVehicleInteractionComponent::HandleInteractInput()
{
	switch (GetVehicleState())
	{
	case EAVCharacterVehicleState::None:
	{
		if (!CanStartEntryNow())
		{
			return;
		}
		AActor* BestVehicle = nullptr;
		int32 BestSeat = INDEX_NONE;
		if (FindBestEntry(BestVehicle, BestSeat))
		{
			RequestEnterVehicle(BestVehicle, BestSeat);
		}
		break;
	}
	case EAVCharacterVehicleState::MovingToDoor:
	case EAVCharacterVehicleState::OpeningDoor:
		CancelEntry();
		break;
	case EAVCharacterVehicleState::InVehicle:
		RequestExitVehicle();
		break;
	default:
		break;
	}
}

bool UAVVehicleInteractionComponent::FindBestEntry(AActor*& OutVehicle, int32& OutSeatIndex) const
{
	OutVehicle = nullptr;
	OutSeatIndex = INDEX_NONE;

	const APawn* Pawn = GetPawnOwner();
	const UWorld* World = GetWorld();
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	if (!Pawn || !World || Def->SearchObjectChannels.Num() == 0)
	{
		return false;
	}

	FCollisionObjectQueryParams ObjectParams;
	for (const TEnumAsByte<ECollisionChannel>& Channel : Def->SearchObjectChannels)
	{
		ObjectParams.AddObjectTypesToQuery(Channel.GetValue());
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(AVVehicleEntrySearch), false, Pawn);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Pawn->GetActorLocation(), FQuat::Identity, ObjectParams,
		FCollisionShape::MakeSphere(Def->SearchRadius), QueryParams);

	TArray<AActor*, TInlineAllocator<8>> Checked;
	float BestScore = TNumericLimits<float>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		if (!Candidate || Checked.Contains(Candidate))
		{
			continue;
		}
		Checked.Add(Candidate);

		int32 SeatIndex = INDEX_NONE;
		float Score = 0.f;
		if (FindBestSeatOnVehicle(Candidate, SeatIndex, Score) && Score < BestScore)
		{
			BestScore = Score;
			OutVehicle = Candidate;
			OutSeatIndex = SeatIndex;
		}
	}
	return OutVehicle != nullptr;
}

void UAVVehicleInteractionComponent::RequestEnterVehicle(AActor* Vehicle, int32 SeatIndex)
{
	APawn* Pawn = GetPawnOwner();
	UWorld* World = GetWorld();
	if (!Pawn || !World || !Vehicle || GetVehicleState() != EAVCharacterVehicleState::None)
	{
		return;
	}

	if (HasOwnerAuthority())
	{
		const EAVVehicleEntryRejectReason Reason = TryBeginEntry(Vehicle, SeatIndex);
		if (Reason != EAVVehicleEntryRejectReason::None)
		{
			UE_LOG(LogAVVehicleInteraction, Verbose, TEXT("%s: entrada rechazada (%d)"), *GetNameSafe(Pawn), static_cast<int32>(Reason));
			OnVehicleEntryRejected.Broadcast(Reason);
		}
		return;
	}

	if (!Pawn->IsLocallyControlled())
	{
		UE_LOG(LogAVVehicleInteraction, Warning, TEXT("%s: RequestEnterVehicle en un proxy sin control local; ignorado."), *GetNameSafe(Pawn));
		return;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	const double Now = World->GetTimeSeconds();
	if (Now - LastLocalRequestTime < Def->MinRequestInterval)
	{
		return;
	}
	LastLocalRequestTime = Now;

	// Prediccion: el cliente empieza a caminar hacia la puerta sin esperar al servidor.
	if (IAVVehicleInterface* V = ResolveVehicle(Vehicle))
	{
		int32 PredSeat = SeatIndex;
		if (PredSeat == INDEX_NONE)
		{
			float Score = 0.f;
			FindBestSeatOnVehicle(Vehicle, PredSeat, Score);
		}
		if (PredSeat != INDEX_NONE && !V->IsVehicleDestroyed())
		{
			const TArray<FAVSeatInfo> Seats = V->GetSeats();
			const TArray<FAVDoorInfo> Doors = V->GetDoors();
			const FAVSeatInfo* Info = AVVehicleInteractionPrivate::FindSeatInfo(Seats, PredSeat);
			const bool bHasDoor = Info && AVVehicleInteractionPrivate::FindDoorInfo(Doors, Info->DoorIndex) != nullptr;

			bPredictingEntry = true;
			PredictedVehicle = Vehicle;
			PredictedSeat = PredSeat;
			PredictedDoor = bHasDoor ? Info->DoorIndex : INDEX_NONE;
			PredictionStartTime = Now;

			BroadcastStateChange(EAVCharacterVehicleState::None, EAVCharacterVehicleState::MovingToDoor);
			UpdateLocalInputState();
			UpdateTickState();
		}
	}

	ServerRequestEnter(Vehicle, SeatIndex);
}

void UAVVehicleInteractionComponent::RequestExitVehicle()
{
	if (NetState.State != EAVCharacterVehicleState::InVehicle)
	{
		return;
	}

	if (HasOwnerAuthority())
	{
		HandleExitRequest(NetState.Vehicle);
		return;
	}

	if (IsOwnerLocallyControlled())
	{
		UWorld* World = GetWorld();
		const double Now = World ? World->GetTimeSeconds() : 0.0;
		if (Now - LastLocalRequestTime < GetDefinition()->MinRequestInterval)
		{
			return;
		}
		LastLocalRequestTime = Now;
		ServerRequestExit();
		return;
	}

	// Conductor en cliente: el PC posee el vehiculo; la salida va por VehicleExit -> AAVVehicleBase::ServerRequestExit (P03).
	UE_LOG(LogAVVehicleInteraction, Verbose, TEXT("%s: RequestExitVehicle sin control local (conductor): usar el input del vehiculo."),
		*GetNameSafe(GetOwner()));
}

void UAVVehicleInteractionComponent::CancelEntry()
{
	const bool bWasPredicting = bPredictingEntry;
	if (bPredictingEntry)
	{
		ClearPrediction(true);
	}

	if (HasOwnerAuthority())
	{
		ServerCancelEntry_Implementation();
	}
	else if (IsOwnerLocallyControlled()
		&& (bWasPredicting || NetState.State == EAVCharacterVehicleState::MovingToDoor || NetState.State == EAVCharacterVehicleState::OpeningDoor))
	{
		ServerCancelEntry();
	}

	UpdateLocalInputState();
	UpdateTickState();
}

// ------------------------------------------------------------------------------------------------
// IAVVehicleOccupantInterface
// ------------------------------------------------------------------------------------------------

bool UAVVehicleInteractionComponent::IsInVehicle() const
{
	return NetState.State == EAVCharacterVehicleState::InVehicle;
}

AActor* UAVVehicleInteractionComponent::GetCurrentVehicle() const
{
	if (NetState.State != EAVCharacterVehicleState::None)
	{
		return NetState.Vehicle;
	}
	return bPredictingEntry ? PredictedVehicle.Get() : nullptr;
}

int32 UAVVehicleInteractionComponent::GetCurrentSeatIndex() const
{
	if (NetState.State != EAVCharacterVehicleState::None)
	{
		return NetState.SeatIndex;
	}
	return bPredictingEntry ? PredictedSeat : INDEX_NONE;
}

EAVCharacterVehicleState UAVVehicleInteractionComponent::GetVehicleState() const
{
	if (bPredictingEntry && NetState.State == EAVCharacterVehicleState::None)
	{
		return EAVCharacterVehicleState::MovingToDoor;
	}
	return NetState.State;
}

bool UAVVehicleInteractionComponent::IsDriver() const
{
	return NetState.State != EAVCharacterVehicleState::None && NetState.bIsDriverSeat;
}

int32 UAVVehicleInteractionComponent::GetCurrentDoorIndex() const
{
	if (NetState.State != EAVCharacterVehicleState::None)
	{
		return NetState.DoorIndex;
	}
	return bPredictingEntry ? PredictedDoor : INDEX_NONE;
}

void UAVVehicleInteractionComponent::HandleExitRequest(AActor* Vehicle)
{
	if (!HasOwnerAuthority() || NetState.State != EAVCharacterVehicleState::InVehicle)
	{
		return;
	}
	if (Vehicle && Vehicle != NetState.Vehicle)
	{
		return;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	IAVVehicleInterface* V = ResolveVehicle(NetState.Vehicle);
	const float SpeedKmh = V ? V->GetTelemetry().SpeedKmh : 0.f;

	if (V && SpeedKmh >= Def->JumpOutMinSpeedKmh)
	{
		ServerBeginExit(EExitKind::JumpOut, V->GetVehicleVelocity() * Def->JumpOutInheritVelocityScale, nullptr);
	}
	else
	{
		ServerBeginExit(EExitKind::Normal, FVector::ZeroVector, nullptr);
	}
}

void UAVVehicleInteractionComponent::ForceExitVehicle(bool bRagdoll, const FVector& Velocity)
{
	if (!HasOwnerAuthority())
	{
		return;
	}

	switch (NetState.State)
	{
	case EAVCharacterVehicleState::None:
	case EAVCharacterVehicleState::JumpingOut:
		return;

	case EAVCharacterVehicleState::MovingToDoor:
	case EAVCharacterVehicleState::OpeningDoor:
	case EAVCharacterVehicleState::Jacking:
	case EAVCharacterVehicleState::Entering:
	{
		// Todavia no estaba sentado: abortar la entrada (si ya subia, ubicarlo afuera).
		ServerAbortEntry(EAVVehicleEntryRejectReason::Cancelled, NetState.State == EAVCharacterVehicleState::Entering);
		if (bRagdoll)
		{
			if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner()))
			{
				Ragdoll->StartFullRagdoll(Velocity);
			}
		}
		return;
	}

	default:
		ServerBeginExit(bRagdoll ? EExitKind::ForcedRagdoll : EExitKind::ForcedPlace, Velocity, nullptr);
		return;
	}
}

void UAVVehicleInteractionComponent::HandleBeingJacked(APawn* Jacker)
{
	if (!HasOwnerAuthority() || NetState.State != EAVCharacterVehicleState::InVehicle)
	{
		return;
	}
	ServerBeginExit(EExitKind::Jacked, FVector::ZeroVector, Jacker);
}

// ------------------------------------------------------------------------------------------------
// RPCs
// ------------------------------------------------------------------------------------------------

bool UAVVehicleInteractionComponent::ServerRequestEnter_Validate(AActor* Vehicle, int32 SeatIndex)
{
	// Solo valores absurdos desconectan; el resto se rechaza suave en TryBeginEntry.
	return SeatIndex >= INDEX_NONE && SeatIndex < 64;
}

void UAVVehicleInteractionComponent::ServerRequestEnter_Implementation(AActor* Vehicle, int32 SeatIndex)
{
	const EAVVehicleEntryRejectReason Reason = TryBeginEntry(Vehicle, SeatIndex);
	if (Reason != EAVVehicleEntryRejectReason::None)
	{
		ServerRejectRequest(Reason);
	}
}

bool UAVVehicleInteractionComponent::ServerRequestExit_Validate()
{
	return true;
}

void UAVVehicleInteractionComponent::ServerRequestExit_Implementation()
{
	UWorld* World = GetWorld();
	if (!World || NetState.State != EAVCharacterVehicleState::InVehicle)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (Now - LastServerRequestTime < GetDefinition()->MinRequestInterval)
	{
		return;
	}
	LastServerRequestTime = Now;
	HandleExitRequest(NetState.Vehicle);
}

bool UAVVehicleInteractionComponent::ServerCancelEntry_Validate()
{
	return true;
}

void UAVVehicleInteractionComponent::ServerCancelEntry_Implementation()
{
	// Solo se cancela antes de subir (abrir la puerta todavia es interrumpible).
	if (NetState.State == EAVCharacterVehicleState::MovingToDoor || NetState.State == EAVCharacterVehicleState::OpeningDoor)
	{
		ServerAbortEntry(EAVVehicleEntryRejectReason::Cancelled, false);
	}
}

void UAVVehicleInteractionComponent::ClientEntryRejected_Implementation(EAVVehicleEntryRejectReason Reason)
{
	ClearPrediction(true);
	OnVehicleEntryRejected.Broadcast(Reason);
	UpdateLocalInputState();
	UpdateTickState();
}

// ------------------------------------------------------------------------------------------------
// Helpers generales
// ------------------------------------------------------------------------------------------------

APawn* UAVVehicleInteractionComponent::GetPawnOwner() const
{
	return Cast<APawn>(GetOwner());
}

ACharacter* UAVVehicleInteractionComponent::GetCharacterOwner() const
{
	return Cast<ACharacter>(GetOwner());
}

bool UAVVehicleInteractionComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

bool UAVVehicleInteractionComponent::IsOwnerLocallyControlled() const
{
	const APawn* Pawn = GetPawnOwner();
	return Pawn && Pawn->IsLocallyControlled();
}

bool UAVVehicleInteractionComponent::IsOwnerRagdollBlocking() const
{
	const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner());
	if (!Ragdoll)
	{
		return false;
	}
	const EAVRagdollState State = Ragdoll->GetRagdollState();
	return State != EAVRagdollState::Normal && State != EAVRagdollState::HitReaction;
}

bool UAVVehicleInteractionComponent::CanStartEntryNow() const
{
	const APawn* Pawn = GetPawnOwner();
	if (!Pawn || Pawn->GetAttachParentActor() != nullptr || IsOwnerRagdollBlocking())
	{
		return false;
	}
	if (const ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		if (const UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			// Cayendo, en traversal (Flying) o sin movimiento: no.
			if (Movement->IsFalling() || Movement->MovementMode == MOVE_None || Movement->MovementMode == MOVE_Flying)
			{
				return false;
			}
		}
	}
	return true;
}

double UAVVehicleInteractionComponent::GetServerTime() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GameState = World->GetGameState())
		{
			return GameState->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}
	return 0.0;
}

IAVVehicleInterface* UAVVehicleInteractionComponent::ResolveVehicle(AActor* Vehicle)
{
	return IsValid(Vehicle) ? Cast<IAVVehicleInterface>(Vehicle) : nullptr;
}

float UAVVehicleInteractionComponent::GetVehicleSpeedKmh(const IAVVehicleInterface* Vehicle)
{
	return Vehicle ? Vehicle->GetVehicleVelocity().Size() * AVVehicleInteractionPrivate::CmPerSecToKmh : 0.f;
}

const UAVVehicleEntryDefinition* UAVVehicleInteractionComponent::GetDefinition() const
{
	if (Definition)
	{
		return Definition;
	}
	// Un solo Warning global (cientos de personajes comparten el mismo problema de datos).
	static bool bWarnedMissingDefinition = false;
	if (!bWarnedMissingDefinition)
	{
		bWarnedMissingDefinition = true;
		UE_LOG(LogAVVehicleInteraction, Warning, TEXT("%s: sin UAVVehicleEntryDefinition; se usan los defaults de codigo (sin montajes)."),
			*GetNameSafe(GetOwner()));
	}
	return GetDefault<UAVVehicleEntryDefinition>();
}

float UAVVehicleInteractionComponent::GetOwnerHalfHeight() const
{
	if (const ACharacter* Character = GetCharacterOwner())
	{
		if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
		{
			return Capsule->GetScaledCapsuleHalfHeight();
		}
	}
	return 90.f;
}

bool UAVVehicleInteractionComponent::GetEntryWorldTransform(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, int32 DoorIndex, FTransform& OutTransform) const
{
	if (!Vehicle || !VehicleActor)
	{
		return false;
	}
	if (DoorIndex != INDEX_NONE)
	{
		OutTransform = Vehicle->GetDoorEntryWorldTransform(DoorIndex);
		return true;
	}
	if (SeatIndex == INDEX_NONE)
	{
		return false;
	}

	// Sin puerta (moto): al costado del asiento, mirando hacia el vehiculo.
	const FTransform SeatTransform = Vehicle->GetSeatWorldTransform(SeatIndex);
	const FVector Right = VehicleActor->GetActorRightVector();
	const float SideSign = (((SeatTransform.GetLocation() - VehicleActor->GetActorLocation()) | Right) > 10.f) ? 1.f : -1.f;
	const FVector Location = SeatTransform.GetLocation() + Right * SideSign * GetDefinition()->NoDoorSideOffset;
	const float FacingYaw = (-Right * SideSign).Rotation().Yaw;
	OutTransform = FTransform(FRotator(0.f, FacingYaw, 0.f), Location);
	return true;
}

EAVVehicleSide UAVVehicleInteractionComponent::ResolveEntrySide(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, int32 DoorIndex) const
{
	if (!Vehicle || !VehicleActor)
	{
		return EAVVehicleSide::Left;
	}
	if (DoorIndex != INDEX_NONE)
	{
		const TArray<FAVDoorInfo> Doors = Vehicle->GetDoors();
		if (const FAVDoorInfo* Door = AVVehicleInteractionPrivate::FindDoorInfo(Doors, DoorIndex))
		{
			return Door->Side;
		}
	}
	if (SeatIndex != INDEX_NONE)
	{
		const FVector SeatLocation = Vehicle->GetSeatWorldTransform(SeatIndex).GetLocation();
		if (((SeatLocation - VehicleActor->GetActorLocation()) | VehicleActor->GetActorRightVector()) > 10.f)
		{
			return EAVVehicleSide::Right;
		}
	}
	return EAVVehicleSide::Left;
}

FTransform UAVVehicleInteractionComponent::ComputeSeatRootTransform(IAVVehicleInterface* Vehicle, int32 SeatIndex) const
{
	FTransform SeatTransform = Vehicle->GetSeatWorldTransform(SeatIndex);
	const FVector Offset = GetDefinition()->GetSeatedRootOffset(Vehicle->GetVehicleClass());
	SeatTransform.SetLocation(SeatTransform.GetLocation() + SeatTransform.GetRotation().RotateVector(Offset));
	SeatTransform.SetScale3D(FVector::OneVector);
	return SeatTransform;
}

FTransform UAVVehicleInteractionComponent::ComputeActorTransformFromRoot(const FTransform& RootTransform) const
{
	// La malla esta desplazada respecto de la capsula (SK_Mannequin: Z -HalfHeight): el actor va encima de la raiz.
	FVector MeshRelativeLocation(0.f, 0.f, -GetOwnerHalfHeight());
	if (const ACharacter* Character = GetCharacterOwner())
	{
		if (const USkeletalMeshComponent* Mesh = Character->GetMesh())
		{
			MeshRelativeLocation = Mesh->GetRelativeLocation();
		}
	}
	const FQuat Rotation = RootTransform.GetRotation();
	return FTransform(Rotation, RootTransform.GetLocation() - Rotation.RotateVector(MeshRelativeLocation));
}

bool UAVVehicleInteractionComponent::CanJackOccupant(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex, APawn* Occupant, EAVSeatRole Role) const
{
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	if (!Def->bAllowCarjack || !Occupant || Occupant == GetPawnOwner())
	{
		return false;
	}
	if (Role == EAVSeatRole::Passenger && !Def->bAllowJackingPassengers)
	{
		return false;
	}

	const IAVVehicleOccupantInterface* Victim = UAVImpactLibrary::FindVehicleOccupant(Occupant);
	if (!Victim || Victim->GetVehicleState() != EAVCharacterVehicleState::InVehicle)
	{
		return false;
	}

	if (!Def->bAllowJackingPlayers)
	{
		// El conductor no esta poseido (el PC posee el vehiculo): mirar tambien el vehiculo.
		bool bIsPlayer = Occupant->IsPlayerControlled();
		if (!bIsPlayer && Role == EAVSeatRole::Driver)
		{
			if (const APawn* VehiclePawn = Cast<APawn>(VehicleActor))
			{
				bIsPlayer = VehiclePawn->IsPlayerControlled();
			}
		}
		if (bIsPlayer)
		{
			return false;
		}
	}
	return true;
}

bool UAVVehicleInteractionComponent::FindBestSeatOnVehicle(AActor* VehicleActor, int32& OutSeatIndex, float& OutScore) const
{
	OutSeatIndex = INDEX_NONE;
	OutScore = TNumericLimits<float>::Max();

	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	const APawn* Pawn = GetPawnOwner();
	if (!V || !Pawn || V->IsVehicleDestroyed())
	{
		return false;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	if (GetVehicleSpeedKmh(V) > Def->MaxEnterVehicleSpeedKmh)
	{
		return false;
	}

	const FVector PawnLocation = Pawn->GetActorLocation();
	const TArray<FAVSeatInfo> Seats = V->GetSeats();
	const TArray<FAVDoorInfo> Doors = V->GetDoors();

	for (int32 ArrayIndex = 0; ArrayIndex < Seats.Num(); ++ArrayIndex)
	{
		const FAVSeatInfo& Seat = Seats[ArrayIndex];
		const int32 SeatIndex = (Seat.SeatIndex != INDEX_NONE) ? Seat.SeatIndex : ArrayIndex;
		APawn* Occupant = Seat.Occupant.Get();
		const APawn* ReservedBy = Seat.ReservedBy.Get();

		if (Occupant == Pawn || (ReservedBy != nullptr && ReservedBy != Pawn))
		{
			continue;
		}

		const FAVDoorInfo* Door = AVVehicleInteractionPrivate::FindDoorInfo(Doors, Seat.DoorIndex);
		if (Door && Door->bLocked)
		{
			continue;
		}

		const bool bJack = (Occupant != nullptr);
		if (bJack && !CanJackOccupant(V, VehicleActor, SeatIndex, Occupant, Seat.Role))
		{
			continue;
		}

		FTransform Entry;
		if (!GetEntryWorldTransform(V, VehicleActor, SeatIndex, Door ? Seat.DoorIndex : INDEX_NONE, Entry))
		{
			continue;
		}

		const float Distance = FVector::Dist(PawnLocation, Entry.GetLocation());
		if (Distance > Def->SearchRadius)
		{
			continue;
		}

		const float Score = Distance
			+ (Seat.Role == EAVSeatRole::Passenger ? Def->PassengerSeatPenalty : 0.f)
			+ (bJack ? Def->CarjackPenalty : 0.f);
		if (Score < OutScore)
		{
			OutScore = Score;
			OutSeatIndex = SeatIndex;
		}
	}
	return OutSeatIndex != INDEX_NONE;
}

UAnimMontage* UAVVehicleInteractionComponent::ResolveMontage(EAVCharacterVehicleState State, AActor* VehicleActor, EAVVehicleSide Side) const
{
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	const IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	const EAVVehicleClass VehicleClass = V ? V->GetVehicleClass() : EAVVehicleClass::Compact;

	const TSoftObjectPtr<UAnimMontage> Soft = Def->GetMontageForState(VehicleClass, Side, State);
	if (Soft.IsNull())
	{
		return nullptr;
	}
	if (UAnimMontage* Loaded = Soft.Get())
	{
		return Loaded;
	}
	return Def->bAllowSyncLoadFallback ? Soft.LoadSynchronous() : nullptr;
}

float UAVVehicleInteractionComponent::GetStateDuration(EAVCharacterVehicleState State, UAnimMontage* Montage) const
{
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	float Duration = 0.f;
	if (Montage)
	{
		Duration = Montage->GetPlayLength() / FMath::Max(Def->MontagePlayRate, 0.1f);
	}
	else
	{
		switch (State)
		{
		case EAVCharacterVehicleState::OpeningDoor: Duration = Def->DefaultOpenDoorDuration; break;
		case EAVCharacterVehicleState::Jacking:     Duration = Def->DefaultJackDuration; break;
		case EAVCharacterVehicleState::Entering:    Duration = Def->DefaultEnterDuration; break;
		case EAVCharacterVehicleState::Exiting:     Duration = Def->DefaultExitDuration; break;
		case EAVCharacterVehicleState::BeingJacked: Duration = Def->DefaultBeingJackedDuration; break;
		default: break;
		}
	}
	// Nunca mas que el timeout de seguridad.
	return FMath::Clamp(Duration, 0.f, Def->StateTimeout);
}

// ------------------------------------------------------------------------------------------------
// Servidor: maquina de estados
// ------------------------------------------------------------------------------------------------

EAVVehicleEntryRejectReason UAVVehicleInteractionComponent::TryBeginEntry(AActor* VehicleActor, int32 SeatIndex)
{
	APawn* Pawn = GetPawnOwner();
	UWorld* World = GetWorld();
	if (!Pawn || !World || !HasOwnerAuthority())
	{
		return EAVVehicleEntryRejectReason::NotAllowed;
	}
	if (NetState.State != EAVCharacterVehicleState::None)
	{
		return EAVVehicleEntryRejectReason::Busy;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	const double Now = World->GetTimeSeconds();
	if (Now - LastServerRequestTime < Def->MinRequestInterval)
	{
		return EAVVehicleEntryRejectReason::RateLimited;
	}
	LastServerRequestTime = Now;

	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	if (!V)
	{
		return EAVVehicleEntryRejectReason::InvalidVehicle;
	}
	if (V->IsVehicleDestroyed())
	{
		return EAVVehicleEntryRejectReason::VehicleDestroyed;
	}
	if (GetVehicleSpeedKmh(V) > Def->MaxEnterVehicleSpeedKmh)
	{
		return EAVVehicleEntryRejectReason::VehicleMoving;
	}
	if (!CanStartEntryNow())
	{
		return EAVVehicleEntryRejectReason::NotAllowed;
	}

	if (SeatIndex == INDEX_NONE)
	{
		float Score = 0.f;
		if (!FindBestSeatOnVehicle(VehicleActor, SeatIndex, Score))
		{
			return EAVVehicleEntryRejectReason::SeatUnavailable;
		}
	}
	if (SeatIndex < 0 || SeatIndex >= V->GetNumSeats())
	{
		return EAVVehicleEntryRejectReason::SeatUnavailable;
	}

	const TArray<FAVSeatInfo> Seats = V->GetSeats();
	const FAVSeatInfo* Info = AVVehicleInteractionPrivate::FindSeatInfo(Seats, SeatIndex);
	if (!Info)
	{
		return EAVVehicleEntryRejectReason::SeatUnavailable;
	}

	const TArray<FAVDoorInfo> Doors = V->GetDoors();
	const FAVDoorInfo* DoorInfo = AVVehicleInteractionPrivate::FindDoorInfo(Doors, Info->DoorIndex);
	const int32 DoorIndex = DoorInfo ? Info->DoorIndex : INDEX_NONE;
	if (DoorInfo && DoorInfo->bLocked)
	{
		return EAVVehicleEntryRejectReason::DoorLocked;
	}

	FTransform Entry;
	if (!GetEntryWorldTransform(V, VehicleActor, SeatIndex, DoorIndex, Entry))
	{
		return EAVVehicleEntryRejectReason::InvalidVehicle;
	}

	const FVector PawnLocation = Pawn->GetActorLocation();
	const float MaxDistance = Def->SearchRadius * Def->ServerDistanceTolerance;
	if (FVector::Dist(PawnLocation, Entry.GetLocation()) > MaxDistance
		&& FVector::Dist(PawnLocation, VehicleActor->GetActorLocation()) > MaxDistance)
	{
		return EAVVehicleEntryRejectReason::TooFar;
	}

	APawn* Occupant = Info->Occupant.Get();
	const APawn* ReservedBy = Info->ReservedBy.Get();
	if (Occupant == Pawn)
	{
		return EAVVehicleEntryRejectReason::Busy;
	}
	if (ReservedBy != nullptr && ReservedBy != Pawn)
	{
		return EAVVehicleEntryRejectReason::SeatUnavailable;
	}

	if (Occupant)
	{
		// Robo: no se reserva hasta sacar al ocupante.
		if (!CanJackOccupant(V, VehicleActor, SeatIndex, Occupant, Info->Role))
		{
			return EAVVehicleEntryRejectReason::SeatUnavailable;
		}
	}
	else
	{
		if (!V->ReserveSeat(Pawn, SeatIndex))
		{
			return EAVVehicleEntryRejectReason::SeatUnavailable;
		}
		bReservedSeat = true;
	}
	bOpenedDoor = false;

	FAVVehicleInteractionNetState NewState;
	NewState.State = EAVCharacterVehicleState::MovingToDoor;
	NewState.Vehicle = VehicleActor;
	NewState.SeatIndex = SeatIndex;
	NewState.DoorIndex = DoorIndex;
	NewState.bIsDriverSeat = (Info->Role == EAVSeatRole::Driver);
	NewState.EntrySide = DoorInfo ? DoorInfo->Side : ResolveEntrySide(V, VehicleActor, SeatIndex, INDEX_NONE);
	SetServerState(NewState, Def->WalkToDoorTimeout);

	UE_LOG(LogAVVehicleInteraction, Verbose, TEXT("%s: entrando a %s asiento %d puerta %d%s"), *GetNameSafe(Pawn), *GetNameSafe(VehicleActor),
		SeatIndex, DoorIndex, Occupant ? TEXT(" (robo)") : TEXT(""));
	return EAVVehicleEntryRejectReason::None;
}

FAVVehicleInteractionNetState UAVVehicleInteractionComponent::MakeState(EAVCharacterVehicleState NewState) const
{
	FAVVehicleInteractionNetState Result = NetState;
	Result.State = NewState;
	Result.bHasExitLocation = false;
	return Result;
}

FAVVehicleInteractionNetState UAVVehicleInteractionComponent::MakeNoneState() const
{
	FAVVehicleInteractionNetState Result;
	Result.Counter = NetState.Counter;
	return Result;
}

void UAVVehicleInteractionComponent::SetServerState(const FAVVehicleInteractionNetState& Desired, float Duration)
{
	UWorld* World = GetWorld();
	if (!World || !HasOwnerAuthority())
	{
		return;
	}

	const FAVVehicleInteractionNetState OldState = NetState;
	NetState = Desired;
	NetState.Counter = static_cast<uint8>(OldState.Counter + 1);
	NetState.StateStartServerTime = static_cast<float>(GetServerTime());

	const double Now = World->GetTimeSeconds();
	ServerStateStartTime = Now;
	ServerStateEndTime = Now + FMath::Max(Duration, 0.f);
	NextInVehicleCheckTime = Now + GetDefinition()->InVehicleCheckInterval;

	if (NetState.State == EAVCharacterVehicleState::None)
	{
		bReservedSeat = false;
		bOpenedDoor = false;
	}

	MARK_PROPERTY_DIRTY_FROM_NAME(UAVVehicleInteractionComponent, NetState, this);
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}

	LastAppliedCounter = NetState.Counter;
	ApplyStateLocal(OldState, NetState, true);

	if (OldState.State != NetState.State)
	{
		BroadcastStateChange(OldState.State, NetState.State);
	}
}

void UAVVehicleInteractionComponent::ServerTickStateMachine()
{
	UWorld* World = GetWorld();
	APawn* Pawn = GetPawnOwner();
	if (!World || !Pawn)
	{
		return;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	const double Now = World->GetTimeSeconds();
	AActor* VehicleActor = NetState.Vehicle;
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);

	switch (NetState.State)
	{
	case EAVCharacterVehicleState::MovingToDoor:
	{
		if (!V || V->IsVehicleDestroyed())
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::VehicleDestroyed, false);
			return;
		}
		if (IsOwnerRagdollBlocking())
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::NotAllowed, false);
			return;
		}
		if (GetVehicleSpeedKmh(V) > Def->MaxEnterVehicleSpeedKmh)
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::VehicleMoving, false);
			return;
		}
		if (Now >= ServerStateEndTime)
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::Timeout, false);
			return;
		}

		FTransform Entry;
		if (!GetEntryWorldTransform(V, VehicleActor, NetState.SeatIndex, NetState.DoorIndex, Entry))
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::InvalidVehicle, false);
			return;
		}

		const FVector PawnLocation = Pawn->GetActorLocation();
		const FVector EntryLocation = Entry.GetLocation();
		const float Distance2D = FVector::Dist2D(PawnLocation, EntryLocation);
		if (Distance2D > Def->SearchRadius * Def->ServerDistanceTolerance * 2.f)
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::TooFar, false);
			return;
		}
		if (Distance2D <= Def->DoorAcceptanceRadius + Def->ServerArrivalTolerance
			&& FMath::Abs(PawnLocation.Z - EntryLocation.Z) <= Def->ArrivalHeightTolerance)
		{
			ServerOnArrivedAtDoor(V);
		}
		break;
	}

	case EAVCharacterVehicleState::OpeningDoor:
	case EAVCharacterVehicleState::Jacking:
	case EAVCharacterVehicleState::Entering:
	{
		const bool bPlaceOutside = (NetState.State == EAVCharacterVehicleState::Entering);
		if (!V || V->IsVehicleDestroyed())
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::VehicleDestroyed, bPlaceOutside);
			return;
		}
		if (IsOwnerRagdollBlocking())
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::NotAllowed, bPlaceOutside);
			return;
		}
		if (GetVehicleSpeedKmh(V) > Def->MaxEnterVehicleSpeedKmh)
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::VehicleMoving, bPlaceOutside);
			return;
		}
		if (Now - ServerStateStartTime > Def->StateTimeout)
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::Timeout, bPlaceOutside);
			return;
		}
		if (Now >= ServerStateEndTime)
		{
			if (NetState.State == EAVCharacterVehicleState::OpeningDoor)
			{
				ServerOnDoorOpened(V);
			}
			else if (NetState.State == EAVCharacterVehicleState::Jacking)
			{
				ServerBeginEntering(V);
			}
			else
			{
				ServerOnEnterFinished(V);
			}
		}
		break;
	}

	case EAVCharacterVehicleState::InVehicle:
	{
		if (Now < NextInVehicleCheckTime)
		{
			return;
		}
		NextInVehicleCheckTime = Now + Def->InVehicleCheckInterval;

		if (!V)
		{
			// El vehiculo desaparecio (destruido/streaming): quedar donde esta.
			ServerBeginExit(EExitKind::ForcedPlace, FVector::ZeroVector, nullptr);
			return;
		}
		if (V->IsVehicleDestroyed())
		{
			// Respaldo: P03 normalmente ya llamo ForceExitVehicle al explotar.
			ServerBeginExit(EExitKind::ForcedRagdoll, V->GetVehicleVelocity(), nullptr);
			return;
		}
		if (V->FindSeatIndexForPawn(Pawn) != NetState.SeatIndex)
		{
			// Perdio el asiento por otra via (VacateSeat externo).
			ServerBeginExit(EExitKind::ForcedPlace, FVector::ZeroVector, nullptr);
			return;
		}
		if (const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Pawn))
		{
			const EAVRagdollState RagdollState = Ragdoll->GetRagdollState();
			if (RagdollState == EAVRagdollState::Dead || RagdollState == EAVRagdollState::Unconscious)
			{
				ServerBeginExit(EExitKind::ForcedRagdoll, V->GetVehicleVelocity(), nullptr);
				return;
			}
		}
		break;
	}

	case EAVCharacterVehicleState::Exiting:
	case EAVCharacterVehicleState::BeingJacked:
		if (Now >= ServerStateEndTime || Now - ServerStateStartTime > Def->StateTimeout)
		{
			ServerFinishExit();
		}
		break;

	case EAVCharacterVehicleState::JumpingOut:
		if (Now >= ServerStateEndTime)
		{
			ServerFinishJumpOut();
		}
		break;

	default:
		break;
	}
}

void UAVVehicleInteractionComponent::ServerOnArrivedAtDoor(IAVVehicleInterface* Vehicle)
{
	const int32 DoorIndex = NetState.DoorIndex;
	if (DoorIndex != INDEX_NONE)
	{
		const EAVDoorState DoorState = Vehicle->GetDoorState(DoorIndex);
		if (DoorState == EAVDoorState::Closed || DoorState == EAVDoorState::Closing)
		{
			Vehicle->SetDoorState(DoorIndex, EAVDoorState::Opening);
			bOpenedDoor = true;

			const FAVVehicleInteractionNetState NewState = MakeState(EAVCharacterVehicleState::OpeningDoor);
			UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::OpeningDoor, NetState.Vehicle, NewState.EntrySide);
			SetServerState(NewState, GetStateDuration(EAVCharacterVehicleState::OpeningDoor, Montage));
			return;
		}
	}
	// Puerta ya abierta, desprendida o sin puerta.
	ServerAfterDoorOpen(Vehicle);
}

void UAVVehicleInteractionComponent::ServerOnDoorOpened(IAVVehicleInterface* Vehicle)
{
	const int32 DoorIndex = NetState.DoorIndex;
	if (DoorIndex != INDEX_NONE && Vehicle->GetDoorState(DoorIndex) == EAVDoorState::Opening)
	{
		Vehicle->SetDoorState(DoorIndex, EAVDoorState::Open);
	}
	ServerAfterDoorOpen(Vehicle);
}

void UAVVehicleInteractionComponent::ServerAfterDoorOpen(IAVVehicleInterface* Vehicle)
{
	APawn* Pawn = GetPawnOwner();
	APawn* Occupant = Vehicle->GetSeatOccupant(NetState.SeatIndex);
	if (Occupant && Occupant != Pawn)
	{
		const EAVSeatRole Role = NetState.bIsDriverSeat ? EAVSeatRole::Driver : EAVSeatRole::Passenger;
		IAVVehicleOccupantInterface* Victim = UAVImpactLibrary::FindVehicleOccupant(Occupant);
		if (!Victim || !CanJackOccupant(Vehicle, NetState.Vehicle, NetState.SeatIndex, Occupant, Role))
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::SeatUnavailable, false);
			return;
		}

		const FAVVehicleInteractionNetState NewState = MakeState(EAVCharacterVehicleState::Jacking);
		UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::Jacking, NetState.Vehicle, NewState.EntrySide);
		SetServerState(NewState, GetStateDuration(EAVCharacterVehicleState::Jacking, Montage));

		// La victima libera el asiento en el acto y sale con su montaje.
		Victim->HandleBeingJacked(Pawn);
		return;
	}
	ServerBeginEntering(Vehicle);
}

void UAVVehicleInteractionComponent::ServerBeginEntering(IAVVehicleInterface* Vehicle)
{
	APawn* Pawn = GetPawnOwner();
	APawn* Occupant = Vehicle->GetSeatOccupant(NetState.SeatIndex);
	if (Occupant && Occupant != Pawn)
	{
		ServerAbortEntry(EAVVehicleEntryRejectReason::SeatUnavailable, false);
		return;
	}
	if (!bReservedSeat)
	{
		if (!Vehicle->ReserveSeat(Pawn, NetState.SeatIndex))
		{
			ServerAbortEntry(EAVVehicleEntryRejectReason::SeatUnavailable, false);
			return;
		}
		bReservedSeat = true;
	}

	const FAVVehicleInteractionNetState NewState = MakeState(EAVCharacterVehicleState::Entering);
	UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::Entering, NetState.Vehicle, NewState.EntrySide);
	SetServerState(NewState, GetStateDuration(EAVCharacterVehicleState::Entering, Montage));
}

void UAVVehicleInteractionComponent::ServerOnEnterFinished(IAVVehicleInterface* Vehicle)
{
	APawn* Pawn = GetPawnOwner();
	if (!Vehicle->OccupySeat(Pawn, NetState.SeatIndex))
	{
		ServerAbortEntry(EAVVehicleEntryRejectReason::SeatUnavailable, true);
		return;
	}
	bReservedSeat = false;

	AActor* VehicleActor = NetState.Vehicle;
	const int32 DoorIndex = NetState.DoorIndex;
	const bool bDriver = NetState.bIsDriverSeat;

	SetServerState(MakeState(EAVCharacterVehicleState::InVehicle), 0.f);

	if (bDriver)
	{
		Vehicle->SetDriverInputBlocked(false);
		ServerPossessVehicle();
	}

	// Cerrar la puerta detras.
	if (DoorIndex != INDEX_NONE)
	{
		const EAVDoorState DoorState = Vehicle->GetDoorState(DoorIndex);
		if (DoorState == EAVDoorState::Open || DoorState == EAVDoorState::Opening)
		{
			Vehicle->SetDoorState(DoorIndex, EAVDoorState::Closing);
			ScheduleDoorClose(VehicleActor, DoorIndex);
		}
	}
	bOpenedDoor = false;
}

void UAVVehicleInteractionComponent::ServerAbortEntry(EAVVehicleEntryRejectReason Reason, bool bPlaceOutside)
{
	APawn* Pawn = GetPawnOwner();
	AActor* VehicleActor = NetState.Vehicle;
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);

	FAVVehicleInteractionNetState NewState = MakeNoneState();
	if (bPlaceOutside && V)
	{
		FVector ExitLocation = FVector::ZeroVector;
		float ExitYaw = 0.f;
		ResolveExitLocation(V, VehicleActor, NetState.DoorIndex, NetState.SeatIndex, 0.f, nullptr, ExitLocation, ExitYaw);
		NewState.bHasExitLocation = true;
		NewState.ExitLocation = ExitLocation;
		NewState.ExitYaw = ExitYaw;
	}

	if (V && Pawn)
	{
		V->CancelSeatReservation(Pawn);
		if (bOpenedDoor && NetState.DoorIndex != INDEX_NONE)
		{
			const EAVDoorState DoorState = V->GetDoorState(NetState.DoorIndex);
			if (DoorState == EAVDoorState::Open || DoorState == EAVDoorState::Opening)
			{
				V->SetDoorState(NetState.DoorIndex, EAVDoorState::Closing);
				ScheduleDoorClose(VehicleActor, NetState.DoorIndex);
			}
		}
	}
	bReservedSeat = false;
	bOpenedDoor = false;

	SetServerState(NewState, 0.f);

	UE_LOG(LogAVVehicleInteraction, Verbose, TEXT("%s: entrada abortada (%d)"), *GetNameSafe(Pawn), static_cast<int32>(Reason));
	if (Reason != EAVVehicleEntryRejectReason::None && Reason != EAVVehicleEntryRejectReason::Cancelled)
	{
		ServerRejectRequest(Reason);
	}
}

void UAVVehicleInteractionComponent::ServerBeginExit(EExitKind Kind, const FVector& Velocity, const AActor* ExtraIgnore)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	const UAVVehicleEntryDefinition* Def = GetDefinition();
	AActor* VehicleActor = NetState.Vehicle;
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	const int32 DoorIndex = NetState.DoorIndex;

	// 1) Punto de salida (antes de liberar el asiento).
	FVector ExitLocation = Owner->GetActorLocation();
	float ExitYaw = Owner->GetActorRotation().Yaw;
	bool bHasExit = false;
	if (V)
	{
		const float ExtraOutward = (Kind == EExitKind::Jacked) ? Def->JackedVictimExitOffset : 0.f;
		ResolveExitLocation(V, VehicleActor, DoorIndex, NetState.SeatIndex, ExtraOutward, ExtraIgnore, ExitLocation, ExitYaw);
		bHasExit = true;
	}

	// 2) Liberar asiento y devolver el control al personaje.
	if (V)
	{
		ServerReleaseSeat(V);
	}
	ServerRepossessCharacter();

	// 3) Puerta.
	if (V && DoorIndex != INDEX_NONE)
	{
		const EAVDoorState DoorState = V->GetDoorState(DoorIndex);
		if (Kind == EExitKind::Normal)
		{
			if (DoorState == EAVDoorState::Closed || DoorState == EAVDoorState::Closing)
			{
				V->SetDoorState(DoorIndex, EAVDoorState::Opening);
			}
		}
		else if (Kind == EExitKind::JumpOut || Kind == EExitKind::ForcedRagdoll)
		{
			if (DoorState != EAVDoorState::Detached && DoorState != EAVDoorState::Open)
			{
				V->SetDoorState(DoorIndex, EAVDoorState::Open);
			}
		}
	}

	// 4) Nuevo estado.
	FAVVehicleInteractionNetState NewState = MakeState(EAVCharacterVehicleState::Exiting);
	NewState.bHasExitLocation = bHasExit;
	NewState.ExitLocation = ExitLocation;
	NewState.ExitYaw = ExitYaw;

	switch (Kind)
	{
	case EExitKind::Normal:
	{
		UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::Exiting, VehicleActor, NewState.EntrySide);
		SetServerState(NewState, GetStateDuration(EAVCharacterVehicleState::Exiting, Montage));
		break;
	}
	case EExitKind::Jacked:
	{
		NewState.State = EAVCharacterVehicleState::BeingJacked;
		UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::BeingJacked, VehicleActor, NewState.EntrySide);
		SetServerState(NewState, GetStateDuration(EAVCharacterVehicleState::BeingJacked, Montage));
		break;
	}
	case EExitKind::JumpOut:
	case EExitKind::ForcedRagdoll:
	{
		FVector JumpVelocity = Velocity;
		if (Kind == EExitKind::JumpOut && VehicleActor)
		{
			FVector Outward = ExitLocation - VehicleActor->GetActorLocation();
			Outward.Z = 0.f;
			JumpVelocity += Outward.GetSafeNormal() * Def->JumpOutSideSpeed + FVector::UpVector * Def->JumpOutUpSpeed;
		}

		NewState.State = EAVCharacterVehicleState::JumpingOut;
		PendingJumpVelocity = JumpVelocity;
		bPendingJumpRagdoll = true;
		SetServerState(NewState, Def->JumpOutRagdollDelay);

		if (Def->JumpOutRagdollDelay <= 0.f)
		{
			ServerStartPendingJumpRagdoll();
		}
		else if (ACharacter* Character = GetCharacterOwner())
		{
			// Mientras tanto vuela con la velocidad del salto (el ragdoll arranca fuera del auto).
			Character->LaunchCharacter(JumpVelocity, true, true);
		}
		break;
	}
	case EExitKind::ForcedPlace:
	default:
	{
		FAVVehicleInteractionNetState NoneState = MakeNoneState();
		NoneState.bHasExitLocation = bHasExit;
		NoneState.ExitLocation = ExitLocation;
		NoneState.ExitYaw = ExitYaw;
		SetServerState(NoneState, 0.f);
		break;
	}
	}

	UE_LOG(LogAVVehicleInteraction, Verbose, TEXT("%s: sale de %s (tipo %d)"), *GetNameSafe(Owner), *GetNameSafe(VehicleActor), static_cast<int32>(Kind));
}

void UAVVehicleInteractionComponent::ServerFinishExit()
{
	AActor* VehicleActor = NetState.Vehicle;
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	const int32 DoorIndex = NetState.DoorIndex;

	// Salida normal: cerrar la puerta. Robo: la deja abierta el ladron (que entra).
	if (NetState.State == EAVCharacterVehicleState::Exiting && V && DoorIndex != INDEX_NONE)
	{
		const EAVDoorState DoorState = V->GetDoorState(DoorIndex);
		if (DoorState == EAVDoorState::Open || DoorState == EAVDoorState::Opening)
		{
			V->SetDoorState(DoorIndex, EAVDoorState::Closing);
			ScheduleDoorClose(VehicleActor, DoorIndex);
		}
	}

	FAVVehicleInteractionNetState NewState = MakeNoneState();
	NewState.bHasExitLocation = NetState.bHasExitLocation;
	NewState.ExitLocation = NetState.ExitLocation;
	NewState.ExitYaw = NetState.ExitYaw;
	SetServerState(NewState, 0.f);
}

void UAVVehicleInteractionComponent::ServerFinishJumpOut()
{
	if (bPendingJumpRagdoll)
	{
		ServerStartPendingJumpRagdoll();
		if (UWorld* World = GetWorld())
		{
			ServerStateEndTime = World->GetTimeSeconds() + GetDefinition()->JumpOutStateDuration;
		}
		return;
	}
	// El ragdoll (P05/P07) sigue solo; el personaje ya no tiene relacion con el vehiculo.
	SetServerState(MakeNoneState(), 0.f);
}

void UAVVehicleInteractionComponent::ServerStartPendingJumpRagdoll()
{
	if (!bPendingJumpRagdoll)
	{
		return;
	}
	bPendingJumpRagdoll = false;

	if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner()))
	{
		Ragdoll->StartFullRagdoll(PendingJumpVelocity);
	}
	else if (ACharacter* Character = GetCharacterOwner())
	{
		// Sin ragdoll (personaje sin P05): solo un empujon.
		Character->LaunchCharacter(PendingJumpVelocity, true, true);
	}
	PendingJumpVelocity = FVector::ZeroVector;
}

void UAVVehicleInteractionComponent::ServerReleaseSeat(IAVVehicleInterface* Vehicle)
{
	APawn* Pawn = GetPawnOwner();
	if (!Vehicle || !Pawn)
	{
		return;
	}
	Vehicle->CancelSeatReservation(Pawn);
	if (Vehicle->FindSeatIndexForPawn(Pawn) != INDEX_NONE)
	{
		Vehicle->VacateSeat(Pawn);
		if (NetState.bIsDriverSeat)
		{
			// Corta la entrada y frena el vehiculo sin conductor.
			Vehicle->SetDriverInputBlocked(true);
		}
	}
	bReservedSeat = false;
}

bool UAVVehicleInteractionComponent::ServerPossessVehicle()
{
	APawn* Pawn = GetPawnOwner();
	APawn* VehiclePawn = Cast<APawn>(NetState.Vehicle);
	if (!Pawn || !VehiclePawn)
	{
		return false;
	}
	AController* Controller = Pawn->GetController();
	if (!Controller)
	{
		// NPC sin controlador o personaje vacio: queda sentado sin conducir.
		return false;
	}
	if (AController* Existing = VehiclePawn->GetController())
	{
		if (Existing != Controller)
		{
			UE_LOG(LogAVVehicleInteraction, Warning, TEXT("%s: el vehiculo %s ya esta poseido por %s; no se posee."),
				*GetNameSafe(Pawn), *GetNameSafe(VehiclePawn), *GetNameSafe(Existing));
			return false;
		}
	}

	SavedController = Controller;
	Controller->Possess(VehiclePawn);
	bPossessedVehicle = (Controller->GetPawn() == VehiclePawn);
	if (!bPossessedVehicle)
	{
		SavedController.Reset();
	}
	return bPossessedVehicle;
}

void UAVVehicleInteractionComponent::ServerRepossessCharacter()
{
	if (!bPossessedVehicle)
	{
		return;
	}
	bPossessedVehicle = false;

	APawn* Pawn = GetPawnOwner();
	APawn* VehiclePawn = Cast<APawn>(NetState.Vehicle);
	AController* Controller = SavedController.Get();
	SavedController.Reset();
	if (!Controller && VehiclePawn)
	{
		Controller = VehiclePawn->GetController();
	}
	if (!Controller || !Pawn || Pawn->IsActorBeingDestroyed())
	{
		return;
	}

	// No robar el controlador si ya poseyo otra cosa (respawn, espectador).
	APawn* CurrentPawn = Controller->GetPawn();
	if (CurrentPawn == nullptr || CurrentPawn == VehiclePawn)
	{
		Controller->Possess(Pawn);
	}
}

void UAVVehicleInteractionComponent::ServerCleanupOnOwnerRemoved()
{
	IAVVehicleInterface* V = ResolveVehicle(NetState.Vehicle);
	if (V)
	{
		ServerReleaseSeat(V);
	}

	if (bPossessedVehicle)
	{
		bPossessedVehicle = false;
		APawn* VehiclePawn = Cast<APawn>(NetState.Vehicle);
		AController* Controller = SavedController.Get();
		SavedController.Reset();
		if (!Controller && VehiclePawn)
		{
			Controller = VehiclePawn->GetController();
		}
		// El personaje desaparece: el controlador no puede quedar manejando un vehiculo sin conductor.
		if (Controller && VehiclePawn && Controller->GetPawn() == VehiclePawn)
		{
			Controller->UnPossess();
		}
	}
}

void UAVVehicleInteractionComponent::ServerRejectRequest(EAVVehicleEntryRejectReason Reason)
{
	if (IsOwnerLocallyControlled())
	{
		OnVehicleEntryRejected.Broadcast(Reason);
	}
	else
	{
		ClientEntryRejected(Reason);
	}
}

void UAVVehicleInteractionComponent::ScheduleDoorClose(AActor* VehicleActor, int32 DoorIndex) const
{
	UWorld* World = GetWorld();
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	if (!World || !V || DoorIndex == INDEX_NONE)
	{
		return;
	}

	const float Delay = GetDefinition()->DoorCloseDelay;
	if (Delay <= 0.f)
	{
		if (V->GetDoorState(DoorIndex) == EAVDoorState::Closing)
		{
			V->SetDoorState(DoorIndex, EAVDoorState::Closed);
		}
		return;
	}

	// Timer atado al vehiculo (si el vehiculo muere, no corre). No guarda handle: es de un solo disparo.
	TWeakObjectPtr<AActor> WeakVehicle(VehicleActor);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(VehicleActor, [WeakVehicle, DoorIndex]()
	{
		if (IAVVehicleInterface* Vehicle = ResolveVehicle(WeakVehicle.Get()))
		{
			if (Vehicle->GetDoorState(DoorIndex) == EAVDoorState::Closing)
			{
				Vehicle->SetDoorState(DoorIndex, EAVDoorState::Closed);
			}
		}
	}), Delay, false);
}

bool UAVVehicleInteractionComponent::ResolveExitLocation(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 PreferredDoor, int32 SeatIndex,
	float ExtraOutward, const AActor* ExtraIgnore, FVector& OutLocation, float& OutYaw) const
{
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!Vehicle || !VehicleActor || !Owner)
	{
		return false;
	}

	const float HalfHeight = GetOwnerHalfHeight();
	const FVector VehicleLocation = VehicleActor->GetActorLocation();
	OutYaw = VehicleActor->GetActorRotation().Yaw;

	// Candidatos: puerta preferida, otras puertas, techo.
	TArray<FVector, TInlineAllocator<8>> Candidates;
	auto AddCandidate = [&Candidates, &VehicleLocation, ExtraOutward](const FVector& EntryLocation)
	{
		FVector Outward = EntryLocation - VehicleLocation;
		Outward.Z = 0.f;
		Candidates.Add(EntryLocation + Outward.GetSafeNormal() * ExtraOutward);
	};

	FTransform PreferredEntry;
	if (GetEntryWorldTransform(Vehicle, VehicleActor, SeatIndex, PreferredDoor, PreferredEntry))
	{
		AddCandidate(PreferredEntry.GetLocation());
	}
	const TArray<FAVDoorInfo> Doors = Vehicle->GetDoors();
	for (const FAVDoorInfo& Door : Doors)
	{
		if (Door.DoorIndex != INDEX_NONE && Door.DoorIndex != PreferredDoor)
		{
			AddCandidate(Vehicle->GetDoorEntryWorldTransform(Door.DoorIndex).GetLocation());
		}
	}
	const int32 NumSideCandidates = Candidates.Num();
	Candidates.Add(VehicleLocation + FVector::UpVector * Def->RoofExitHeight);

	if (!World)
	{
		OutLocation = Candidates[0];
		return false;
	}

	// Piso: los laterales ignoran el vehiculo (puertas abiertas); el techo no (se para sobre el).
	FCollisionQueryParams SideGroundParams(SCENE_QUERY_STAT(AVVehicleExitGround), false, Owner);
	SideGroundParams.AddIgnoredActor(VehicleActor);
	FCollisionQueryParams RoofGroundParams(SCENE_QUERY_STAT(AVVehicleExitRoof), false, Owner);
	FCollisionQueryParams ClearanceParams(SCENE_QUERY_STAT(AVVehicleExitClearance), false, Owner);
	ClearanceParams.AddIgnoredActor(VehicleActor);
	if (ExtraIgnore)
	{
		SideGroundParams.AddIgnoredActor(ExtraIgnore);
		RoofGroundParams.AddIgnoredActor(ExtraIgnore);
		ClearanceParams.AddIgnoredActor(ExtraIgnore);
	}

	const float ClearanceHalfHeight = FMath::Max(HalfHeight - 5.f, Def->ExitClearanceRadius);
	const FCollisionShape ClearanceShape = FCollisionShape::MakeCapsule(Def->ExitClearanceRadius, ClearanceHalfHeight);

	FVector Fallback = Candidates[0];
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		FVector Point = Candidates[Index];
		const bool bRoof = (Index >= NumSideCandidates);

		FHitResult Hit;
		const FVector Start = Point + FVector(0.f, 0.f, bRoof ? 0.f : Def->ExitGroundTraceUp);
		const FVector End = Point - FVector(0.f, 0.f, bRoof ? Def->RoofExitHeight + Def->ExitGroundTraceDown : Def->ExitGroundTraceDown);
		const bool bGround = World->LineTraceSingleByChannel(Hit, Start, End, Def->ExitGroundTraceChannel,
			bRoof ? RoofGroundParams : SideGroundParams);
		if (bGround)
		{
			Point.Z = Hit.ImpactPoint.Z + HalfHeight + 2.f;
		}
		if (Index == 0)
		{
			Fallback = Point;
		}
		if (!bGround)
		{
			continue;
		}

		if (!World->OverlapBlockingTestByChannel(Point, FQuat::Identity, Def->ExitClearanceChannel, ClearanceShape, ClearanceParams))
		{
			OutLocation = Point;
			return true;
		}
	}

	// Nada libre: la puerta preferida igual (el CMC despenetra).
	OutLocation = Fallback;
	return false;
}

// ------------------------------------------------------------------------------------------------
// Local: aplicar estado (todas las maquinas)
// ------------------------------------------------------------------------------------------------

void UAVVehicleInteractionComponent::ApplyStateLocal(const FAVVehicleInteractionNetState& OldState, const FAVVehicleInteractionNetState& NewState, bool bNewTransition)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	AActor* VehicleActor = NewState.Vehicle;
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	// Sincroniza montajes con el servidor (en el servidor es ~0; en clientes que llegan tarde, salta adelante).
	const float Elapsed = HasOwnerAuthority() ? 0.f : FMath::Max(0.f, static_cast<float>(GetServerTime() - NewState.StateStartServerTime));

	switch (NewState.State)
	{
	case EAVCharacterVehicleState::None:
	{
		if (bNewTransition)
		{
			StopStateMontage();
			ClearWarpTargets();
		}
		RestoreOnFootMovement();
		if (bNewTransition && NewState.bHasExitLocation)
		{
			TeleportOwner(NewState.ExitLocation, NewState.ExitYaw);
		}
		break;
	}

	case EAVCharacterVehicleState::MovingToDoor:
		RestoreOnFootMovement();
		break;

	case EAVCharacterVehicleState::OpeningDoor:
	case EAVCharacterVehicleState::Jacking:
	{
		if (bNewTransition && V)
		{
			FTransform Entry;
			if (GetEntryWorldTransform(V, VehicleActor, NewState.SeatIndex, NewState.DoorIndex, Entry))
			{
				const float EntryYaw = Entry.Rotator().Yaw;
				FVector Feet = Entry.GetLocation();
				Feet.Z = Owner->GetActorLocation().Z - GetOwnerHalfHeight();
				SetWarpTarget(FAVAnimNames::WarpVehicleDoor, FTransform(FRotator(0.f, EntryYaw, 0.f), Feet));

				UAnimMontage* Montage = ResolveMontage(NewState.State, VehicleActor, NewState.EntrySide);
				if (!PlayStateMontage(Montage, Elapsed))
				{
					// Sin animacion: al menos mirar a la puerta.
					Owner->SetActorRotation(FRotator(0.f, EntryYaw, 0.f), ETeleportType::TeleportPhysics);
				}
			}
		}
		break;
	}

	case EAVCharacterVehicleState::Entering:
	{
		if (bNewTransition && V)
		{
			SetWarpTarget(FAVAnimNames::WarpVehicleSeat, ComputeSeatRootTransform(V, NewState.SeatIndex));
			UAnimMontage* Montage = ResolveMontage(EAVCharacterVehicleState::Entering, VehicleActor, NewState.EntrySide);
			if (PlayStateMontage(Montage, Elapsed))
			{
				SetTransitionMovement();
			}
			else
			{
				// Sin animacion: directo al asiento (InVehicle llega al terminar la duracion por defecto).
				AttachOwnerToSeat(V, VehicleActor, NewState.SeatIndex);
				SetSeatedMovement();
			}
		}
		break;
	}

	case EAVCharacterVehicleState::InVehicle:
	{
		if (bNewTransition)
		{
			StopStateMontage();
			ClearWarpTargets();
		}
		if (V)
		{
			AttachOwnerToSeat(V, VehicleActor, NewState.SeatIndex);
		}
		SetSeatedMovement();
		break;
	}

	case EAVCharacterVehicleState::Exiting:
	case EAVCharacterVehicleState::BeingJacked:
	{
		if (bNewTransition)
		{
			DetachOwnerFromVehicle();
			if (NewState.bHasExitLocation)
			{
				const FVector Feet = FVector(NewState.ExitLocation) - FVector(0.f, 0.f, GetOwnerHalfHeight());
				SetWarpTarget(FAVAnimNames::WarpVehicleDoor, FTransform(FRotator(0.f, NewState.ExitYaw, 0.f), Feet));
			}

			UAnimMontage* Montage = ResolveMontage(NewState.State, VehicleActor, NewState.EntrySide);
			if (PlayStateMontage(Montage, Elapsed))
			{
				SetTransitionMovement();
			}
			else
			{
				// Sin animacion: aparecer afuera al instante.
				RestoreOnFootMovement();
				if (NewState.bHasExitLocation)
				{
					TeleportOwner(NewState.ExitLocation, NewState.ExitYaw);
				}
			}
		}
		else
		{
			DetachOwnerFromVehicle();
		}
		break;
	}

	case EAVCharacterVehicleState::JumpingOut:
	{
		if (bNewTransition)
		{
			StopStateMontage();
			ClearWarpTargets();
			RestoreOnFootMovement();
			if (NewState.bHasExitLocation)
			{
				TeleportOwner(NewState.ExitLocation, NewState.ExitYaw);
			}
			PlayStateMontage(ResolveMontage(EAVCharacterVehicleState::JumpingOut, VehicleActor, NewState.EntrySide), Elapsed);
		}
		else
		{
			DetachOwnerFromVehicle();
		}
		break;
	}

	default:
		break;
	}

	UpdateLocalInputState();
	UpdateTickState();
}

void UAVVehicleInteractionComponent::AttachOwnerToSeat(IAVVehicleInterface* Vehicle, AActor* VehicleActor, int32 SeatIndex)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Vehicle || !VehicleActor || SeatIndex == INDEX_NONE)
	{
		return;
	}
	if (bLocalAttached && Owner->GetAttachParentActor() == VehicleActor)
	{
		return;
	}

	USceneComponent* Parent = Vehicle->GetVehicleMesh();
	if (!Parent)
	{
		Parent = VehicleActor->GetRootComponent();
	}
	if (!Parent)
	{
		return;
	}

	FName Socket = Vehicle->GetSeatAttachSocket(SeatIndex);
	if (Socket != NAME_None && !Parent->DoesSocketExist(Socket))
	{
		Socket = NAME_None;
	}

	// Ubicar primero en el asiento (raiz en el asiento) y adjuntar conservando el mundo: el offset relativo
	// queda calculado contra la pose actual del vehiculo en esta maquina.
	const FTransform ActorTransform = ComputeActorTransformFromRoot(ComputeSeatRootTransform(Vehicle, SeatIndex));
	Owner->SetActorLocationAndRotation(ActorTransform.GetLocation(), ActorTransform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	Owner->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, Socket);
	bLocalAttached = true;
}

void UAVVehicleInteractionComponent::DetachOwnerFromVehicle()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	AActor* Parent = Owner->GetAttachParentActor();
	// Solo desadjuntar si lo adjuntamos nosotros o si el padre es un vehiculo (adjunte replicado por el motor).
	if (Parent && (bLocalAttached || ResolveVehicle(Parent) != nullptr))
	{
		Owner->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		const FRotator Rotation = Owner->GetActorRotation();
		Owner->SetActorRotation(FRotator(0.f, Rotation.Yaw, 0.f), ETeleportType::TeleportPhysics);
	}
	bLocalAttached = false;
}

void UAVVehicleInteractionComponent::SetSeatedMovement()
{
	DisableCapsuleCollision();

	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	Movement->StopMovementImmediately();
	if (Movement->MovementMode != MOVE_None)
	{
		Movement->SetMovementMode(MOVE_None);
	}
	bMovementModeOverridden = true;
	// Sentado el CMC no hace nada: sin tick (cientos de pasajeros no cuestan CPU ni ServerMove).
	if (Movement->IsComponentTickEnabled())
	{
		Movement->SetComponentTickEnabled(false);
		bMovementTickDisabled = true;
	}
}

void UAVVehicleInteractionComponent::SetTransitionMovement()
{
	DisableCapsuleCollision();

	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	if (bMovementTickDisabled)
	{
		Movement->SetComponentTickEnabled(true);
		bMovementTickDisabled = false;
	}
	// Flying sin colision: el root motion del montaje (con warp) lleva la capsula dentro/fuera del vehiculo.
	Movement->StopMovementImmediately();
	if (Movement->MovementMode != MOVE_Flying)
	{
		Movement->SetMovementMode(MOVE_Flying);
	}
	bMovementModeOverridden = true;
}

void UAVVehicleInteractionComponent::RestoreOnFootMovement()
{
	DetachOwnerFromVehicle();
	RestoreCapsuleCollision();

	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	if (bMovementTickDisabled)
	{
		Movement->SetComponentTickEnabled(true);
		bMovementTickDisabled = false;
	}
	if (bMovementModeOverridden)
	{
		bMovementModeOverridden = false;
		// Si el ragdoll (P05) ya tomo el control (MOVE_None propio), no pisarlo.
		if (!IsOwnerRagdollBlocking() && (Movement->MovementMode == MOVE_None || Movement->MovementMode == MOVE_Flying))
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
	}
}

void UAVVehicleInteractionComponent::DisableCapsuleCollision()
{
	ACharacter* Character = GetCharacterOwner();
	UPrimitiveComponent* Capsule = Character ? Character->GetCapsuleComponent() : Cast<UPrimitiveComponent>(GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
	if (!Capsule)
	{
		return;
	}
	if (!bCapsuleCollisionSaved)
	{
		SavedCapsuleCollision = Capsule->GetCollisionEnabled();
		bCapsuleCollisionSaved = true;
	}
	if (Capsule->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void UAVVehicleInteractionComponent::RestoreCapsuleCollision()
{
	if (!bCapsuleCollisionSaved)
	{
		return;
	}
	bCapsuleCollisionSaved = false;

	ACharacter* Character = GetCharacterOwner();
	UPrimitiveComponent* Capsule = Character ? Character->GetCapsuleComponent() : Cast<UPrimitiveComponent>(GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
	if (Capsule)
	{
		Capsule->SetCollisionEnabled(SavedCapsuleCollision.GetValue());
	}
}

void UAVVehicleInteractionComponent::TeleportOwner(const FVector& Location, float Yaw)
{
	if (AActor* Owner = GetOwner())
	{
		Owner->SetActorLocationAndRotation(Location, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	}
}

bool UAVVehicleInteractionComponent::PlayStateMontage(UAnimMontage* Montage, float ElapsedSeconds)
{
	if (!Montage)
	{
		return false;
	}
	ACharacter* Character = GetCharacterOwner();
	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}

	const float PlayRate = FMath::Max(GetDefinition()->MontagePlayRate, 0.1f);
	const float Length = Montage->GetPlayLength();
	const float StartAt = FMath::Clamp(ElapsedSeconds * PlayRate, 0.f, Length);
	if (Length - StartAt < 0.05f)
	{
		// Llegamos tarde (relevancia / join): el montaje ya termino en el servidor.
		return false;
	}

	const float Played = AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, StartAt, true);
	if (Played > 0.f)
	{
		ActiveStateMontage = Montage;
		return true;
	}
	return false;
}

void UAVVehicleInteractionComponent::StopStateMontage()
{
	if (!ActiveStateMontage)
	{
		return;
	}
	ACharacter* Character = GetCharacterOwner();
	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	if (UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr)
	{
		if (AnimInstance->Montage_IsPlaying(ActiveStateMontage))
		{
			AnimInstance->Montage_Stop(GetDefinition()->MontageBlendOutTime, ActiveStateMontage);
		}
	}
	ActiveStateMontage = nullptr;
}

UMotionWarpingComponent* UAVVehicleInteractionComponent::GetMotionWarping() const
{
	if (!CachedMotionWarping.IsValid())
	{
		if (const AActor* Owner = GetOwner())
		{
			CachedMotionWarping = Owner->FindComponentByClass<UMotionWarpingComponent>();
		}
	}
	return CachedMotionWarping.Get();
}

void UAVVehicleInteractionComponent::SetWarpTarget(FName WarpName, const FTransform& Target)
{
	if (UMotionWarpingComponent* MotionWarping = GetMotionWarping())
	{
		MotionWarping->AddOrUpdateWarpTargetFromTransform(WarpName, Target);
	}
}

void UAVVehicleInteractionComponent::ClearWarpTargets()
{
	if (UMotionWarpingComponent* MotionWarping = GetMotionWarping())
	{
		MotionWarping->RemoveWarpTarget(FAVAnimNames::WarpVehicleDoor);
		MotionWarping->RemoveWarpTarget(FAVAnimNames::WarpVehicleSeat);
	}
}

void UAVVehicleInteractionComponent::UpdateLocalInputState()
{
	AAVCharacter* AVCharacter = Cast<AAVCharacter>(GetOwner());
	if (!AVCharacter)
	{
		return;
	}

	if (GetVehicleState() == EAVCharacterVehicleState::None)
	{
		// Habilitar no manda RPCs: seguro en cualquier maquina.
		if (!AVCharacter->IsOnFootInputEnabled())
		{
			AVCharacter->SetOnFootInputEnabled(true);
		}
	}
	else if (AVCharacter->IsLocallyControlled() && AVCharacter->IsOnFootInputEnabled())
	{
		AVCharacter->SetOnFootInputEnabled(false);
	}
}

void UAVVehicleInteractionComponent::UpdateTickState()
{
	const EAVCharacterVehicleState State = NetState.State;
	bool bNeedTick = false;
	float Interval = 0.f;

	if (HasOwnerAuthority() && State != EAVCharacterVehicleState::None)
	{
		bNeedTick = true;
		Interval = (State == EAVCharacterVehicleState::InVehicle) ? GetDefinition()->InVehicleCheckInterval : 0.f;
	}
	if (IsOwnerLocallyControlled() && (State == EAVCharacterVehicleState::MovingToDoor || bPredictingEntry))
	{
		bNeedTick = true;
		Interval = 0.f;
	}

	if (!FMath::IsNearlyEqual(AppliedTickInterval, Interval))
	{
		AppliedTickInterval = Interval;
		SetComponentTickInterval(Interval);
	}
	if (IsComponentTickEnabled() != bNeedTick)
	{
		SetComponentTickEnabled(bNeedTick);
	}
}

void UAVVehicleInteractionComponent::BroadcastStateChange(EAVCharacterVehicleState OldState, EAVCharacterVehicleState NewState)
{
	UE_LOG(LogAVVehicleInteraction, VeryVerbose, TEXT("%s: estado %d -> %d"), *GetNameSafe(GetOwner()),
		static_cast<int32>(OldState), static_cast<int32>(NewState));
	OnVehicleStateChanged.Broadcast(OldState, NewState);
}

// ------------------------------------------------------------------------------------------------
// Local: caminar a la puerta (cliente que controla; tambien IA en servidor)
// ------------------------------------------------------------------------------------------------

void UAVVehicleInteractionComponent::LocalTickDriveToEntry()
{
	UWorld* World = GetWorld();
	APawn* Pawn = GetPawnOwner();
	if (!World || !Pawn)
	{
		return;
	}
	const UAVVehicleEntryDefinition* Def = GetDefinition();

	if (bPredictingEntry)
	{
		if (NetState.State != EAVCharacterVehicleState::None)
		{
			ClearPrediction(false);
		}
		else if (World->GetTimeSeconds() - PredictionStartTime > Def->PredictionTimeout)
		{
			// El servidor no confirmo a tiempo (perdida/latencia): volver a pie.
			ClearPrediction(true);
			UpdateLocalInputState();
			UpdateTickState();
			return;
		}
	}

	AActor* VehicleActor = nullptr;
	int32 SeatIndex = INDEX_NONE;
	int32 DoorIndex = INDEX_NONE;
	if (NetState.State == EAVCharacterVehicleState::MovingToDoor)
	{
		VehicleActor = NetState.Vehicle;
		SeatIndex = NetState.SeatIndex;
		DoorIndex = NetState.DoorIndex;
	}
	else if (bPredictingEntry)
	{
		VehicleActor = PredictedVehicle.Get();
		SeatIndex = PredictedSeat;
		DoorIndex = PredictedDoor;
	}
	else
	{
		return;
	}

	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	FTransform Entry;
	if (!V || !GetEntryWorldTransform(V, VehicleActor, SeatIndex, DoorIndex, Entry))
	{
		return;
	}

	const FVector PawnLocation = Pawn->GetActorLocation();
	const FVector EntryLocation = Entry.GetLocation();
	// Frenar antes del radio del servidor para no pasarse.
	if (FVector::Dist2D(PawnLocation, EntryLocation) <= Def->DoorAcceptanceRadius * 0.5f)
	{
		return;
	}

	const FVector Waypoint = ComputeWalkWaypoint(VehicleActor, PawnLocation, EntryLocation);
	FVector Direction = Waypoint - PawnLocation;
	Direction.Z = 0.f;
	if (Direction.SizeSquared() < 1.f)
	{
		return;
	}
	Pawn->AddMovementInput(Direction.GetSafeNormal(), Def->WalkToDoorInputScale);
}

FVector UAVVehicleInteractionComponent::ComputeWalkWaypoint(AActor* VehicleActor, const FVector& PawnLocation, const FVector& EntryLocation) const
{
	IAVVehicleInterface* V = ResolveVehicle(VehicleActor);
	USceneComponent* Body = V ? V->GetVehicleMesh() : nullptr;
	if (!Body && VehicleActor)
	{
		Body = VehicleActor->GetRootComponent();
	}
	if (!Body)
	{
		return EntryLocation;
	}

	// Rodear el vehiculo por la punta mas cercana si la puerta esta del otro lado (sin navmesh, sin allocs).
	const FTransform BodyTransform = Body->GetComponentTransform();
	const FBoxSphereBounds LocalBounds = Body->GetLocalBounds();
	const FVector Extent = LocalBounds.BoxExtent;
	if (Extent.X < 1.f || Extent.Y < 1.f)
	{
		return EntryLocation;
	}

	const float Scale = FMath::Max(BodyTransform.GetScale3D().GetAbsMax(), KINDA_SMALL_NUMBER);
	const float Margin = GetDefinition()->AvoidanceMargin / Scale;
	const FVector LocalPawn = BodyTransform.InverseTransformPosition(PawnLocation) - LocalBounds.Origin;
	const FVector LocalEntry = BodyTransform.InverseTransformPosition(EntryLocation) - LocalBounds.Origin;

	const bool bSameSide = (LocalPawn.Y >= 0.f) == (LocalEntry.Y >= 0.f);
	const bool bInsideBox = FMath::Abs(LocalPawn.X) < Extent.X && FMath::Abs(LocalPawn.Y) < Extent.Y;
	if (bSameSide || bInsideBox)
	{
		return EntryLocation;
	}

	const float HalfX = Extent.X + Margin;
	const float HalfY = Extent.Y + Margin;
	const float PawnSideY = (LocalPawn.Y >= 0.f) ? 1.f : -1.f;
	const float EntrySideY = -PawnSideY;

	FVector LocalWaypoint;
	if (FMath::Abs(LocalPawn.X) < HalfX * 0.95f)
	{
		// Al costado: avanzar por su lado hasta pasar la punta mas conveniente.
		const float EndSign = ((LocalPawn.X + LocalEntry.X) >= 0.f) ? 1.f : -1.f;
		LocalWaypoint = FVector(EndSign * HalfX * 1.05f, PawnSideY * HalfY, LocalPawn.Z);
	}
	else
	{
		// Delante/detras: cruzar a la esquina del lado de la puerta.
		const float EndSign = (LocalPawn.X >= 0.f) ? 1.f : -1.f;
		LocalWaypoint = FVector(EndSign * HalfX, EntrySideY * HalfY, LocalPawn.Z);
	}

	FVector Waypoint = BodyTransform.TransformPosition(LocalWaypoint + LocalBounds.Origin);
	Waypoint.Z = PawnLocation.Z;
	return Waypoint;
}

void UAVVehicleInteractionComponent::ClearPrediction(bool bBroadcast)
{
	if (!bPredictingEntry)
	{
		return;
	}
	bPredictingEntry = false;
	PredictedVehicle.Reset();
	PredictedSeat = INDEX_NONE;
	PredictedDoor = INDEX_NONE;

	if (bBroadcast && NetState.State == EAVCharacterVehicleState::None)
	{
		BroadcastStateChange(EAVCharacterVehicleState::MovingToDoor, EAVCharacterVehicleState::None);
	}
}

void UAVVehicleInteractionComponent::PreloadMontages()
{
	const UAVVehicleEntryDefinition* Def = GetDefinition();
	if (!Def->bPreloadMontages || MontagePreloadHandle.IsValid() || !UAssetManager::IsInitialized())
	{
		return;
	}

	TArray<FSoftObjectPath> Paths;
	Def->GatherMontagePaths(Paths);
	if (Paths.Num() == 0)
	{
		return;
	}
	// El StreamableManager comparte la carga entre todos los personajes (mismos paths).
	MontagePreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
}
