// American Vice - componente de traversal (P12).

#include "Traversal/AVTraversalComponent.h"

#include "Traversal/AVTraversalDefinition.h"
#include "AVAnimNames.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "HAL/IConsoleManager.h"
#include "MotionWarpingComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AVTraversalComponent)

namespace AVTraversalPrivate
{
	static TAutoConsoleVariable<int32> CVarTraversalDebug(
		TEXT("av.Traversal.Debug"),
		0,
		TEXT("Dibuja la deteccion de traversal (0 = apagado, 1 = encendido)."),
		ECVF_Cheat);

	static const FName FallbackRootMotionName(TEXT("AVTraversalFallback"));

	/** Prioridad del root motion source procedural (por encima de saltos/empujes comunes). */
	static constexpr uint16 FallbackRootMotionPriority = 900;

	/** Velocidad horizontal maxima al terminar el ultimo tramo procedural. cm/s. */
	static constexpr float FallbackExitClampVelocity = 150.f;

	static bool IsWallType(EAVTraversalType Type)
	{
		return Type == EAVTraversalType::Vault || Type == EAVTraversalType::MantleLow || Type == EAVTraversalType::MantleHigh;
	}

	static bool IsMantleType(EAVTraversalType Type)
	{
		return Type == EAVTraversalType::MantleLow || Type == EAVTraversalType::MantleHigh;
	}

	static bool IsVectorSane(const FVector& V, double Limit)
	{
		return !V.ContainsNaN() && FMath::Abs(V.X) < Limit && FMath::Abs(V.Y) < Limit && FMath::Abs(V.Z) < Limit;
	}

	/** Solo una advertencia por proceso para la definicion faltante (con 100+ personajes no inundar el log). */
	static bool bWarnedMissingDefinitionGlobal = false;
}

UAVTraversalComponent::UAVTraversalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

void UAVTraversalComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!Definition && !AVTraversalPrivate::bWarnedMissingDefinitionGlobal)
	{
		AVTraversalPrivate::bWarnedMissingDefinitionGlobal = true;
		UE_LOG(LogAVTraversal, Warning, TEXT("%s: sin UAVTraversalDefinition asignada; se usan los defaults de codigo (sin montajes, movimiento procedural)."),
			*GetNameSafe(GetOwner()));
	}
	bWarnedMissingDefinition = (Definition == nullptr);

	if (!GetCharacterOwner())
	{
		UE_LOG(LogAVTraversal, Warning, TEXT("%s: UAVTraversalComponent necesita un ACharacter como owner; queda inactivo."), *GetNameSafe(GetOwner()));
	}

	PreloadMontages();
}

void UAVTraversalComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bIsTraversing)
	{
		CleanupTraversal(false);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
	}
	if (MontagePreloadHandle.IsValid())
	{
		MontagePreloadHandle->CancelHandle();
		MontagePreloadHandle.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void UAVTraversalComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// El duenio predice su propio traversal: solo lo reciben los proxies simulados.
	DOREPLIFETIME_CONDITION(UAVTraversalComponent, TraversalState, COND_SkipOwner);
}

void UAVTraversalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Solo se tickea en modo procedural para encadenar tramos.
	if (!bIsTraversing || !bUsingFallback)
	{
		SetComponentTickEnabled(false);
		return;
	}

	UCharacterMovementComponent* CMC = GetCharacterMovement();
	if (!CMC || IsBlockedByExternalState() || CMC->MovementMode != MOVE_Flying)
	{
		// Algo externo (ragdoll, vehiculo, otro sistema) tomo el control del movimiento.
		FinishTraversal(true, false);
		return;
	}

	const TSharedPtr<FRootMotionSource> Source = CMC->GetRootMotionSourceByID(FallbackRootMotionId);
	const bool bSegmentDone = !Source.IsValid() || Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished);
	if (bSegmentDone && !ApplyNextFallbackSegment())
	{
		FinishTraversal(false, false);
	}
}

// ------------------------------------------------------------------------------------------------
// API publica
// ------------------------------------------------------------------------------------------------

bool UAVTraversalComponent::TryTraversal()
{
	if (!CanAttemptTraversal())
	{
		return false;
	}

	FAVTraversalCheckResult Result;
	FAVTraversalDetectContext Context;
	const bool bFound = DetectInternal(Result, Context, false);
	DrawDebugResult(Result, bFound);
	if (!bFound)
	{
		return false;
	}

	const ENetRole Role = GetOwnerRole();
	if (Role == ROLE_Authority)
	{
		// Servidor (IA, host de listen server o pawn remoto forzado desde el servidor).
		if (!StartTraversal(Result, Context.HitComponent.Get(), false))
		{
			return false;
		}
		PublishTraversalState(CurrentResult);

		const APawn* Pawn = GetCharacterOwner();
		if (Pawn && Pawn->IsPlayerControlled() && !Pawn->IsLocallyControlled())
		{
			ClientForceTraversal(CurrentResult);
		}
		return true;
	}

	if (Role == ROLE_AutonomousProxy)
	{
		// Prediccion local: se ejecuta ya y el servidor confirma o rechaza.
		if (!StartTraversal(Result, Context.HitComponent.Get(), true))
		{
			return false;
		}
		PendingServerAcks = static_cast<uint8>(FMath::Min<int32>(PendingServerAcks + 1, 255));
		ServerRequestTraversal(CurrentResult);
		return true;
	}

	return false;
}

bool UAVTraversalComponent::DetectTraversal(FAVTraversalCheckResult& OutResult) const
{
	FAVTraversalDetectContext Context;
	return DetectInternal(OutResult, Context, false);
}

bool UAVTraversalComponent::IsTraversing() const
{
	return bIsTraversing;
}

EAVTraversalType UAVTraversalComponent::GetCurrentTraversalType() const
{
	return bIsTraversing ? CurrentType : EAVTraversalType::None;
}

bool UAVTraversalComponent::CanAttemptTraversal() const
{
	if (bIsTraversing || !IsActive() || GetOwnerRole() == ROLE_SimulatedProxy)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	if (World->GetTimeSeconds() - LastTraversalEndTime < Def->MinTimeBetweenTraversals)
	{
		return false;
	}

	bool bInAir = false;
	return IsStateAllowingTraversal(bInAir);
}

void UAVTraversalComponent::CancelTraversal()
{
	if (bIsTraversing)
	{
		FinishTraversal(true, true);
	}
}

const UAVTraversalDefinition* UAVTraversalComponent::GetEffectiveDefinition() const
{
	if (Definition)
	{
		return Definition.Get();
	}
	return GetDefault<UAVTraversalDefinition>();
}

// ------------------------------------------------------------------------------------------------
// Red
// ------------------------------------------------------------------------------------------------

bool UAVTraversalComponent::ServerRequestTraversal_Validate(const FAVTraversalCheckResult& ClientResult)
{
	// Solo se descartan valores imposibles (posible cliente modificado). Lo geometrico se verifica en la implementacion.
	constexpr double Limit = 2.0e6;
	if (static_cast<uint8>(ClientResult.Type) > static_cast<uint8>(EAVTraversalType::DropDown))
	{
		return false;
	}
	if (!AVTraversalPrivate::IsVectorSane(ClientResult.FrontLedgeLocation, Limit)
		|| !AVTraversalPrivate::IsVectorSane(ClientResult.FrontLedgeNormal, 2.0)
		|| !AVTraversalPrivate::IsVectorSane(ClientResult.BackLedgeLocation, Limit)
		|| !AVTraversalPrivate::IsVectorSane(ClientResult.BackFloorLocation, Limit))
	{
		return false;
	}
	if (!FMath::IsFinite(ClientResult.ObstacleHeight) || !FMath::IsFinite(ClientResult.ObstacleDepth)
		|| FMath::Abs(ClientResult.ObstacleHeight) > 100000.f || FMath::Abs(ClientResult.ObstacleDepth) > 1000000.f)
	{
		return false;
	}
	return true;
}

void UAVTraversalComponent::ServerRequestTraversal_Implementation(const FAVTraversalCheckResult& ClientResult)
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();

	// El cliente solo pide cuando termino localmente: si aca sigue el anterior (desfase de pocos frames) se cierra.
	if (bIsTraversing)
	{
		FinishTraversal(false, false);
	}

	bool bAccepted = false;
	const UWorld* World = GetWorld();
	const bool bCooldownOk = World && (World->GetTimeSeconds() - LastTraversalEndTime) >= Def->MinTimeBetweenTraversals * 0.5f;

	FAVTraversalDetectContext Context;
	if (bCooldownOk && ValidateClientResult(ClientResult, Context))
	{
		FAVTraversalCheckResult Sanitized = ClientResult;
		FVector Normal2D(Sanitized.FrontLedgeNormal.X, Sanitized.FrontLedgeNormal.Y, 0.f);
		Sanitized.FrontLedgeNormal = Normal2D.GetSafeNormal();

		bAccepted = StartTraversal(Sanitized, Context.HitComponent.Get(), false);
		if (bAccepted)
		{
			PublishTraversalState(Sanitized);
		}
	}

	if (!bAccepted)
	{
		UE_LOG(LogAVTraversal, Verbose, TEXT("%s: traversal %d rechazado por el servidor."),
			*GetNameSafe(GetOwner()), static_cast<int32>(ClientResult.Type));
	}

	ClientAckTraversal(bAccepted);
}

void UAVTraversalComponent::ClientAckTraversal_Implementation(bool bAccepted)
{
	if (PendingServerAcks > 0)
	{
		--PendingServerAcks;
	}

	// Solo se cancela si el rechazo corresponde a la prediccion en curso (no quedan pedidos mas nuevos).
	if (!bAccepted && PendingServerAcks == 0 && bIsTraversing && bLocallyPredicted)
	{
		UE_LOG(LogAVTraversal, Verbose, TEXT("%s: prediccion de traversal rechazada, se cancela."), *GetNameSafe(GetOwner()));
		FinishTraversal(true, true);
	}
}

void UAVTraversalComponent::ClientForceTraversal_Implementation(const FAVTraversalCheckResult& ServerResult)
{
	if (GetOwnerRole() != ROLE_AutonomousProxy || !ServerResult.IsValid())
	{
		return;
	}
	if (bIsTraversing)
	{
		FinishTraversal(true, false);
	}
	StartTraversal(ServerResult, nullptr, false);
}

void UAVTraversalComponent::OnRep_TraversalState()
{
	const uint8 NewCounter = TraversalState.Counter;
	if (bReceivedInitialRep && NewCounter == LastProcessedRepCounter)
	{
		// Mismo traversal (ej. el servidor marco el final): se deja terminar el montaje local.
		return;
	}
	bReceivedInitialRep = true;
	LastProcessedRepCounter = NewCounter;

	if (GetOwnerRole() == ROLE_SimulatedProxy && TraversalState.Result.IsValid())
	{
		StartTraversal(TraversalState.Result, nullptr, false);
	}
}

void UAVTraversalComponent::PublishTraversalState(const FAVTraversalCheckResult& Result)
{
	TraversalState.Result = Result;
	++TraversalState.Counter;
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

// ------------------------------------------------------------------------------------------------
// Estado
// ------------------------------------------------------------------------------------------------

ACharacter* UAVTraversalComponent::GetCharacterOwner() const
{
	return Cast<ACharacter>(GetOwner());
}

UCharacterMovementComponent* UAVTraversalComponent::GetCharacterMovement() const
{
	const ACharacter* Character = GetCharacterOwner();
	return Character ? Character->GetCharacterMovement() : nullptr;
}

UAnimInstance* UAVTraversalComponent::GetAnimInstance() const
{
	const ACharacter* Character = GetCharacterOwner();
	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	return Mesh ? Mesh->GetAnimInstance() : nullptr;
}

UMotionWarpingComponent* UAVTraversalComponent::GetMotionWarping() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
}

bool UAVTraversalComponent::ShouldMoveCharacterLocally() const
{
	const ENetRole Role = GetOwnerRole();
	return Role == ROLE_Authority || Role == ROLE_AutonomousProxy;
}

bool UAVTraversalComponent::IsBlockedByExternalState() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return true;
	}

	if (const IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Owner))
	{
		if (Occupant->IsInVehicle() || Occupant->GetVehicleState() != EAVCharacterVehicleState::None)
		{
			return true;
		}
	}

	if (const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Owner))
	{
		const EAVRagdollState State = Ragdoll->GetRagdollState();
		if (State != EAVRagdollState::Normal && State != EAVRagdollState::HitReaction)
		{
			return true;
		}
	}

	return false;
}

bool UAVTraversalComponent::IsStateAllowingTraversal(bool& bOutInAir) const
{
	bOutInAir = false;

	const ACharacter* Character = GetCharacterOwner();
	const UCharacterMovementComponent* CMC = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Character || !CMC || !Character->GetCapsuleComponent() || !GetWorld())
	{
		return false;
	}

	if (Character->IsCrouched() || IsBlockedByExternalState())
	{
		return false;
	}

	switch (CMC->MovementMode)
	{
	case MOVE_Walking:
	case MOVE_NavWalking:
		bOutInAir = false;
		return true;
	case MOVE_Falling:
		bOutInAir = true;
		return true;
	default:
		return false;
	}
}

const FAVTraversalActionConfig* UAVTraversalComponent::FindActionForResult(const FAVTraversalCheckResult& Result) const
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const FAVTraversalActionConfig* Action = Def->FindMatchingAction(Result.Type, Result.ObstacleHeight, Result.ObstacleDepth, Result.bHasBackFloor, 0.f);
	if (!Action)
	{
		Action = Def->FindMatchingAction(Result.Type, Result.ObstacleHeight, Result.ObstacleDepth, Result.bHasBackFloor, Def->ServerValidationTolerance);
	}
	return Action;
}

// ------------------------------------------------------------------------------------------------
// Deteccion
// ------------------------------------------------------------------------------------------------

bool UAVTraversalComponent::DetectInternal(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed) const
{
	OutResult = FAVTraversalCheckResult();
	OutContext = FAVTraversalDetectContext();

	bool bInAir = false;
	if (!IsStateAllowingTraversal(bInAir))
	{
		return false;
	}

	if (DetectWall(OutResult, OutContext, bRelaxed, bInAir))
	{
		return true;
	}

	OutResult = FAVTraversalCheckResult();
	OutContext = FAVTraversalDetectContext();
	if (!bInAir && DetectDropDown(OutResult, OutContext, bRelaxed))
	{
		return true;
	}

	OutResult = FAVTraversalCheckResult();
	OutContext = FAVTraversalDetectContext();
	return false;
}

bool UAVTraversalComponent::DetectWall(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed, bool bInAir) const
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const ACharacter* Character = GetCharacterOwner();
	const UCharacterMovementComponent* CMC = GetCharacterMovement();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const UWorld* World = GetWorld();
	if (!Character || !CMC || !Capsule || !World)
	{
		return false;
	}

	float MinHeight = 0.f;
	float MaxHeight = 0.f;
	if (!Def->GetWallHeightRange(MinHeight, MaxHeight))
	{
		return false;
	}

	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Center = Capsule->GetComponentLocation();
	const float FeetZ = static_cast<float>(Center.Z) - HalfHeight;
	const ECollisionChannel Channel = Def->TraceChannel.GetValue();

	FVector Forward = Character->GetActorForwardVector();
	Forward.Z = 0.f;
	if (!Forward.Normalize())
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AVTraversalWall), false, Character);

	// 1) Barrido frontal: capsula vertical desde arriba del escalon hasta la altura del personaje (evita techos/marcos de puerta).
	const float TraceRadius = Def->TraceRadius;
	const float SweepBottom = FeetZ + FMath::Max(5.f, MinHeight - TraceRadius - 5.f);
	const float SweepTop = FMath::Max(SweepBottom + 2.f * TraceRadius, FeetZ + FMath::Min(MaxHeight, 2.f * HalfHeight - 2.f));
	const float SweepHalfHeight = FMath::Max(TraceRadius, 0.5f * (SweepTop - SweepBottom));
	const FVector SweepStart(Center.X, Center.Y, 0.5f * (SweepTop + SweepBottom));
	const FVector SweepEnd = SweepStart + Forward * Def->ForwardTraceDistance;

	FHitResult WallHit;
	if (!World->SweepSingleByChannel(WallHit, SweepStart, SweepEnd, FQuat::Identity, Channel,
		FCollisionShape::MakeCapsule(TraceRadius, SweepHalfHeight), Params))
	{
		return false;
	}
	if (WallHit.bStartPenetrating || FMath::Abs(WallHit.ImpactNormal.Z) > Def->MaxWallNormalZ)
	{
		return false;
	}

	const FVector WallNormal = FVector(WallHit.ImpactNormal.X, WallHit.ImpactNormal.Y, 0.f).GetSafeNormal();
	if (WallNormal.IsNearlyZero() || FVector::DotProduct(Forward, -WallNormal) < Def->MinFacingDot)
	{
		return false;
	}
	const FVector Inward = -WallNormal;

	// 2) Parte de arriba: trace hacia abajo un poco adentro del obstaculo.
	const FVector TopProbe = FVector(WallHit.ImpactPoint) + Inward * Def->LedgeInwardOffset;
	const float TopStartZ = FeetZ + MaxHeight + Def->ClearanceZ + 5.f;
	FHitResult TopHit;
	if (!World->LineTraceSingleByChannel(TopHit, FVector(TopProbe.X, TopProbe.Y, TopStartZ), FVector(TopProbe.X, TopProbe.Y, FeetZ), Channel, Params))
	{
		return false;
	}
	if (TopHit.bStartPenetrating || TopHit.ImpactPoint.Z >= TopStartZ - 1.f || TopHit.ImpactNormal.Z < Def->MinWalkableNormalZ)
	{
		// Mas alto que el maximo, o la parte de arriba no es pisable.
		return false;
	}

	const float TopZ = static_cast<float>(TopHit.ImpactPoint.Z);
	const float Height = TopZ - FeetZ;
	const float HeightTolerance = bRelaxed ? Def->ServerValidationTolerance : 0.f;
	if (Height < MinHeight - HeightTolerance || Height > MaxHeight + HeightTolerance)
	{
		return false;
	}

	FVector FrontLedge(WallHit.ImpactPoint.X, WallHit.ImpactPoint.Y, TopZ);

	// Refina el borde frontal justo debajo de la parte de arriba (paredes inclinadas / barrido con hemisferio).
	{
		const float RefineZ = TopZ - 3.f;
		const FVector RefineStart = FVector(FrontLedge.X, FrontLedge.Y, RefineZ) - Inward * (TraceRadius + 10.f);
		const FVector RefineEnd = FVector(FrontLedge.X, FrontLedge.Y, RefineZ) + Inward * (Def->LedgeInwardOffset + 5.f);
		FHitResult RefineHit;
		if (World->LineTraceSingleByChannel(RefineHit, RefineStart, RefineEnd, Channel, Params) && !RefineHit.bStartPenetrating)
		{
			FrontLedge.X = RefineHit.ImpactPoint.X;
			FrontLedge.Y = RefineHit.ImpactPoint.Y;
		}
	}

	// 3) Profundidad: si la parte de arriba sigue a MaxDepthProbe es un muro/plataforma; si no, se busca la cara trasera.
	bool bHasBackLedge = false;
	float Depth = Def->MaxDepthProbe;
	FVector BackLedge = FrontLedge;
	{
		const FVector FarProbe = FrontLedge + Inward * Def->MaxDepthProbe;
		FHitResult FarHit;
		const bool bTopContinues = World->LineTraceSingleByChannel(FarHit,
			FVector(FarProbe.X, FarProbe.Y, TopZ + 5.f), FVector(FarProbe.X, FarProbe.Y, TopZ - 5.f), Channel, Params);

		if (!bTopContinues)
		{
			const float ProbeZ = TopZ - 3.f;
			FHitResult BackHit;
			const bool bBackHit = World->LineTraceSingleByChannel(BackHit,
				FVector(FarProbe.X, FarProbe.Y, ProbeZ), FVector(FrontLedge.X, FrontLedge.Y, ProbeZ) + Inward * 1.f, Channel, Params);

			bHasBackLedge = true;
			if (bBackHit && !BackHit.bStartPenetrating && FVector::DotProduct(FVector(BackHit.ImpactNormal), Inward) > 0.3f)
			{
				BackLedge = FVector(BackHit.ImpactPoint.X, BackHit.ImpactPoint.Y, TopZ);
			}
			else
			{
				// Sin cara trasera clara: obstaculo muy delgado.
				BackLedge = FrontLedge + Inward * Def->LedgeInwardOffset;
			}
			Depth = static_cast<float>(FVector::Dist2D(FrontLedge, BackLedge));
		}
	}

	// 4) Piso detras (solo si hay borde trasero).
	bool bHasBackFloor = false;
	FVector BackFloor = BackLedge;
	if (bHasBackLedge)
	{
		const FVector FloorProbe = BackLedge + Inward * (Radius + Def->LandForwardOffset);
		FHitResult FloorHit;
		if (World->LineTraceSingleByChannel(FloorHit,
			FVector(FloorProbe.X, FloorProbe.Y, TopZ + Def->ClearanceZ), FVector(FloorProbe.X, FloorProbe.Y, TopZ - Def->MaxBackFloorDrop), Channel, Params)
			&& !FloorHit.bStartPenetrating && FloorHit.ImpactNormal.Z >= Def->MinWalkableNormalZ)
		{
			BackFloor = FloorHit.ImpactPoint;
			bHasBackFloor = IsCapsuleSpaceFree(BackFloor + FVector(0.f, 0.f, HalfHeight + Def->ClearanceZ));
		}
	}

	// Medidas.
	OutResult.FrontLedgeLocation = FrontLedge;
	OutResult.FrontLedgeNormal = WallNormal;
	OutResult.BackLedgeLocation = BackLedge;
	OutResult.BackFloorLocation = BackFloor;
	OutResult.ObstacleHeight = Height;
	OutResult.ObstacleDepth = Depth;
	OutResult.bHasBackLedge = bHasBackLedge;
	OutResult.bHasBackFloor = bHasBackFloor;

	// 5) Espacio libre.
	const float UpOffset = HalfHeight + Def->ClearanceZ;
	const bool bVaultRoom = bHasBackLedge
		&& IsCapsuleSpaceFree(FrontLedge + Inward * (Depth * 0.5f) + FVector(0.f, 0.f, UpOffset));
	const bool bMantleRoom =
		IsCapsuleSpaceFree(ComputeMantleLandLocation(OutResult) + FVector(0.f, 0.f, UpOffset))
		&& IsCapsuleSpaceFree(FrontLedge - Inward * (Radius + 2.f) + FVector(0.f, 0.f, UpOffset));

	// 6) Seleccion.
	const float ApproachDistance = FMath::Max(0.f, static_cast<float>(FVector::Dist2D(Center, FrontLedge)) - Radius);
	const float Speed2D = static_cast<float>(CMC->Velocity.Size2D());
	const EAVTraversalType Type = SelectAction(OutResult, true, bVaultRoom, bMantleRoom, ApproachDistance, Speed2D, bInAir, bRelaxed);
	if (Type == EAVTraversalType::None)
	{
		return false;
	}

	OutResult.Type = Type;
	OutContext.HitComponent = WallHit.GetComponent();
	return true;
}

bool UAVTraversalComponent::DetectDropDown(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed) const
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const ACharacter* Character = GetCharacterOwner();
	const UCharacterMovementComponent* CMC = GetCharacterMovement();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const UWorld* World = GetWorld();
	if (!Character || !CMC || !Capsule || !World || !CMC->IsMovingOnGround())
	{
		return false;
	}

	float MinDrop = 0.f;
	float MaxDrop = 0.f;
	if (!Def->GetDropHeightRange(MinDrop, MaxDrop))
	{
		return false;
	}

	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Center = Capsule->GetComponentLocation();
	const float FeetZ = static_cast<float>(Center.Z) - HalfHeight;
	const ECollisionChannel Channel = Def->TraceChannel.GetValue();
	const float Tolerance = bRelaxed ? Def->ServerValidationTolerance : 0.f;

	FVector Forward = Character->GetActorForwardVector();
	Forward.Z = 0.f;
	if (!Forward.Normalize())
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AVTraversalDrop), false, Character);

	// 1) Hay caida delante?
	const FVector Probe = Center + Forward * (Radius + Def->DropDownProbeForward);
	FHitResult DropHit;
	if (!World->LineTraceSingleByChannel(DropHit, FVector(Probe.X, Probe.Y, FeetZ + 10.f), FVector(Probe.X, Probe.Y, FeetZ - Def->DropDownMaxProbe), Channel, Params))
	{
		return false; // Demasiado alto (o vacio).
	}
	if (DropHit.bStartPenetrating || DropHit.ImpactNormal.Z < Def->MinWalkableNormalZ)
	{
		return false;
	}
	if (FeetZ - DropHit.ImpactPoint.Z < MinDrop - Tolerance)
	{
		return false; // Piso normal o escalon.
	}

	// 2) Borde: trace horizontal desde el vacio hacia el personaje, justo debajo de los pies.
	FVector Edge(Center.X + Forward.X * Radius, Center.Y + Forward.Y * Radius, FeetZ);
	{
		const float EdgeZ = FeetZ - 5.f;
		FHitResult EdgeHit;
		if (World->LineTraceSingleByChannel(EdgeHit, FVector(Probe.X, Probe.Y, EdgeZ), FVector(Center.X, Center.Y, EdgeZ), Channel, Params)
			&& !EdgeHit.bStartPenetrating)
		{
			Edge = FVector(EdgeHit.ImpactPoint.X, EdgeHit.ImpactPoint.Y, FeetZ);
		}
	}

	// 3) Aterrizaje un poco despues del borde.
	FVector Land = DropHit.ImpactPoint;
	{
		const FVector LandProbe = Edge + Forward * (Radius + Def->LandForwardOffset);
		FHitResult LandHit;
		if (World->LineTraceSingleByChannel(LandHit, FVector(LandProbe.X, LandProbe.Y, FeetZ - 5.f), FVector(LandProbe.X, LandProbe.Y, FeetZ - Def->DropDownMaxProbe), Channel, Params)
			&& !LandHit.bStartPenetrating && LandHit.ImpactNormal.Z >= Def->MinWalkableNormalZ)
		{
			Land = LandHit.ImpactPoint;
		}
	}

	const float UpOffset = HalfHeight + Def->ClearanceZ;
	// Hay que poder salir del borde a la altura actual (barandas, paredes) y caber abajo.
	if (!IsCapsuleSpaceFree(Edge + Forward * (Radius + Def->LandForwardOffset) + FVector(0.f, 0.f, UpOffset)))
	{
		return false;
	}
	const bool bLandRoom = IsCapsuleSpaceFree(Land + FVector(0.f, 0.f, UpOffset));

	OutResult.FrontLedgeLocation = Edge;
	OutResult.FrontLedgeNormal = -Forward;
	OutResult.BackLedgeLocation = Edge;
	OutResult.BackFloorLocation = Land;
	OutResult.ObstacleHeight = FeetZ - static_cast<float>(Land.Z);
	OutResult.ObstacleDepth = 0.f;
	OutResult.bHasBackLedge = false;
	OutResult.bHasBackFloor = bLandRoom;

	const float ApproachDistance = FMath::Max(0.f, static_cast<float>(FVector::Dist2D(Center, Edge)) - Radius);
	const float Speed2D = static_cast<float>(CMC->Velocity.Size2D());
	const EAVTraversalType Type = SelectAction(OutResult, false, false, false, ApproachDistance, Speed2D, false, bRelaxed);
	if (Type == EAVTraversalType::None)
	{
		return false;
	}

	OutResult.Type = Type;
	OutContext.HitComponent = nullptr; // No se ignora el piso.
	return true;
}

EAVTraversalType UAVTraversalComponent::SelectAction(const FAVTraversalCheckResult& Measured, bool bIsWall, bool bVaultRoom, bool bMantleRoom,
	float ApproachDistance, float Speed2D, bool bInAir, bool bRelaxed) const
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const float Tol = bRelaxed ? Def->ServerValidationTolerance : 0.f;

	for (const FAVTraversalActionConfig& Action : Def->Actions)
	{
		if (Action.Type == EAVTraversalType::None || AVTraversalPrivate::IsWallType(Action.Type) != bIsWall)
		{
			continue;
		}
		if (bInAir && !Action.bAllowedInAir)
		{
			continue;
		}
		if (Measured.ObstacleHeight < Action.MinHeight - Tol || Measured.ObstacleHeight > Action.MaxHeight + Tol)
		{
			continue;
		}
		if (Measured.ObstacleDepth < Action.MinDepth - Tol || Measured.ObstacleDepth > Action.MaxDepth + Tol)
		{
			continue;
		}
		if (Action.bRequiresBackFloor && !Measured.bHasBackFloor)
		{
			continue;
		}
		if (ApproachDistance > Action.MaxApproachDistance + Tol)
		{
			continue;
		}
		if (!bRelaxed && Speed2D < Action.MinApproachSpeed)
		{
			continue;
		}
		if (Action.Type == EAVTraversalType::Vault && (!Measured.bHasBackLedge || !bVaultRoom))
		{
			continue;
		}
		if (AVTraversalPrivate::IsMantleType(Action.Type) && !bMantleRoom)
		{
			continue;
		}
		return Action.Type;
	}
	return EAVTraversalType::None;
}

bool UAVTraversalComponent::IsCapsuleSpaceFree(const FVector& CapsuleCenter) const
{
	const ACharacter* Character = GetCharacterOwner();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return false;
	}

	// Misma respuesta de colision que usa la capsula al moverse (como el CMC), un poco reducida para no tocar el piso.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AVTraversalRoom), false, Character);
	FCollisionResponseParams ResponseParams;
	Capsule->InitSweepCollisionParams(Params, ResponseParams);

	const float Radius = FMath::Max(1.f, Capsule->GetScaledCapsuleRadius() - 1.f);
	const float HalfHeight = FMath::Max(Radius, Capsule->GetScaledCapsuleHalfHeight() - 1.f);
	return !World->OverlapBlockingTestByChannel(CapsuleCenter, FQuat::Identity, Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Radius, HalfHeight), Params, ResponseParams);
}

FVector UAVTraversalComponent::ComputeMantleLandLocation(const FAVTraversalCheckResult& Result) const
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const ACharacter* Character = GetCharacterOwner();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const float Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 34.f;

	float ForwardDistance = Radius + Def->LandForwardOffset;
	if (Result.bHasBackLedge)
	{
		// Obstaculo poco profundo: quedarse en la mitad de la parte de arriba.
		ForwardDistance = FMath::Min(ForwardDistance, Result.ObstacleDepth * 0.5f);
	}
	return FVector(Result.FrontLedgeLocation) + Result.GetTraversalForward() * ForwardDistance;
}

bool UAVTraversalComponent::ValidateClientResult(const FAVTraversalCheckResult& ClientResult, FAVTraversalDetectContext& OutContext) const
{
	OutContext = FAVTraversalDetectContext();

	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const ACharacter* Character = GetCharacterOwner();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const UWorld* World = GetWorld();
	if (!Capsule || !World || !ClientResult.IsValid())
	{
		return false;
	}

	const FAVTraversalActionConfig* Action = FindActionForResult(ClientResult);
	if (!Action)
	{
		return false;
	}

	bool bInAir = false;
	if (!IsStateAllowingTraversal(bInAir) || (bInAir && !Action->bAllowedInAir))
	{
		return false;
	}

	const FVector Forward = ClientResult.GetTraversalForward();
	if (Forward.IsNearlyZero())
	{
		return false;
	}

	const float Tol = Def->ServerValidationTolerance;
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Center = Capsule->GetComponentLocation();
	const float FeetZ = static_cast<float>(Center.Z) - HalfHeight;
	const FVector FrontLedge = ClientResult.FrontLedgeLocation;

	// Alcance: el borde tiene que estar donde el cliente pudo haberlo detectado.
	const float MaxReach2D = Def->ForwardTraceDistance + Def->TraceRadius + Radius + Def->DropDownProbeForward + Tol;
	if (FVector::Dist2D(Center, FrontLedge) > MaxReach2D)
	{
		return false;
	}
	const float ExpectedLedgeDZ = (ClientResult.Type == EAVTraversalType::DropDown) ? 0.f : ClientResult.ObstacleHeight;
	if (FMath::Abs((FrontLedge.Z - FeetZ) - ExpectedLedgeDZ) > Tol)
	{
		return false;
	}

	// a) Re-deteccion del servidor (relajada). Si coincide, se acepta lo del cliente para que los warp targets sean identicos.
	{
		FAVTraversalCheckResult ServerResult;
		FAVTraversalDetectContext ServerContext;
		if (DetectInternal(ServerResult, ServerContext, true)
			&& ServerResult.Type == ClientResult.Type
			&& FVector::Dist(FVector(ServerResult.FrontLedgeLocation), FrontLedge) <= Tol)
		{
			OutContext = ServerContext;
			return true;
		}
	}

	// b) Verificacion geometrica de los puntos del cliente (posicion del servidor algo atrasada).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AVTraversalValidate), false, Character);
	const ECollisionChannel Channel = Def->TraceChannel.GetValue();

	const bool bIsDrop = ClientResult.Type == EAVTraversalType::DropDown;
	const FVector LedgeProbe = bIsDrop
		? FrontLedge - Forward * Def->LedgeInwardOffset   // piso de este lado del borde
		: FrontLedge + Forward * Def->LedgeInwardOffset;  // parte de arriba del obstaculo
	FHitResult LedgeHit;
	if (!World->LineTraceSingleByChannel(LedgeHit, LedgeProbe + FVector(0.f, 0.f, Tol), LedgeProbe - FVector(0.f, 0.f, Tol), Channel, Params)
		|| LedgeHit.bStartPenetrating
		|| FMath::Abs(LedgeHit.ImpactPoint.Z - FrontLedge.Z) > Tol)
	{
		return false;
	}

	// Destino libre.
	FVector FinalFeet = FVector::ZeroVector;
	bool bCheckFinal = true;
	if (AVTraversalPrivate::IsMantleType(ClientResult.Type))
	{
		FinalFeet = ComputeMantleLandLocation(ClientResult);
	}
	else if (ClientResult.bHasBackFloor)
	{
		FinalFeet = ClientResult.BackFloorLocation;
	}
	else
	{
		bCheckFinal = false;
	}
	if (bCheckFinal && !IsCapsuleSpaceFree(FinalFeet + FVector(0.f, 0.f, HalfHeight + Def->ClearanceZ)))
	{
		return false;
	}

	if (!bIsDrop)
	{
		OutContext.HitComponent = LedgeHit.GetComponent();
	}
	return true;
}

// ------------------------------------------------------------------------------------------------
// Ejecucion
// ------------------------------------------------------------------------------------------------

UAnimMontage* UAVTraversalComponent::ResolveMontage(const FAVTraversalActionConfig& Action) const
{
	if (Action.Montage.IsNull())
	{
		return nullptr;
	}
	UAnimMontage* Montage = Action.Montage.Get();
	if (!Montage)
	{
		// No deberia pasar si la precarga termino; carga sincronica como ultimo recurso.
		UE_LOG(LogAVTraversal, Verbose, TEXT("Carga sincronica del montaje %s (precarga sin terminar)."), *Action.Montage.ToString());
		Montage = Action.Montage.LoadSynchronous();
	}
	return Montage;
}

void UAVTraversalComponent::PreloadMontages()
{
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	TArray<FSoftObjectPath> Paths;
	for (const FAVTraversalActionConfig& Action : Def->Actions)
	{
		if (!Action.Montage.IsNull() && !Action.Montage.Get())
		{
			Paths.AddUnique(Action.Montage.ToSoftObjectPath());
		}
	}
	if (Paths.Num() > 0 && UAssetManager::IsInitialized())
	{
		MontagePreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UAVTraversalComponent::ApplyWarpTargets(const FAVTraversalCheckResult& Result) const
{
	UMotionWarpingComponent* MotionWarping = GetMotionWarping();
	if (!MotionWarping)
	{
		return;
	}

	FVector Forward = Result.GetTraversalForward();
	if (Forward.IsNearlyZero())
	{
		const AActor* Owner = GetOwner();
		Forward = Owner ? Owner->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	}
	const FRotator Facing = Forward.Rotation();

	const ACharacter* Character = GetCharacterOwner();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const float Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 34.f;
	const float LandOffset = GetEffectiveDefinition()->LandForwardOffset;

	const FVector Begin = Result.FrontLedgeLocation;
	FVector Middle = Begin;
	FVector Land = Begin;

	switch (Result.Type)
	{
	case EAVTraversalType::Vault:
		Middle = Result.bHasBackLedge ? FVector(Result.BackLedgeLocation) : Begin;
		Land = Result.bHasBackFloor ? FVector(Result.BackFloorLocation) : Middle + Forward * (Radius + LandOffset);
		break;
	case EAVTraversalType::MantleLow:
	case EAVTraversalType::MantleHigh:
		Land = ComputeMantleLandLocation(Result);
		Middle = Land;
		break;
	case EAVTraversalType::DropDown:
		Middle = Begin + Forward * Radius;
		Land = Result.BackFloorLocation;
		break;
	default:
		break;
	}

	MotionWarping->AddOrUpdateWarpTargetFromTransform(FAVAnimNames::WarpTraversalBegin, FTransform(Facing, Begin));
	MotionWarping->AddOrUpdateWarpTargetFromTransform(FAVAnimNames::WarpTraversalMiddle, FTransform(Facing, Middle));
	MotionWarping->AddOrUpdateWarpTargetFromTransform(FAVAnimNames::WarpTraversalLand, FTransform(Facing, Land));
}

void UAVTraversalComponent::ClearWarpTargets() const
{
	if (UMotionWarpingComponent* MotionWarping = GetMotionWarping())
	{
		MotionWarping->RemoveWarpTarget(FAVAnimNames::WarpTraversalBegin);
		MotionWarping->RemoveWarpTarget(FAVAnimNames::WarpTraversalMiddle);
		MotionWarping->RemoveWarpTarget(FAVAnimNames::WarpTraversalLand);
	}
}

bool UAVTraversalComponent::StartTraversal(const FAVTraversalCheckResult& Result, UPrimitiveComponent* ObstacleComponent, bool bPredicted)
{
	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* CMC = GetCharacterMovement();
	UWorld* World = GetWorld();
	if (!Character || !CMC || !World || !Result.IsValid())
	{
		return false;
	}

	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const FAVTraversalActionConfig* Action = FindActionForResult(Result);
	if (!Action)
	{
		UE_LOG(LogAVTraversal, Verbose, TEXT("%s: no hay accion configurada para el traversal %d (altura %.1f, profundidad %.1f)."),
			*GetNameSafe(Character), static_cast<int32>(Result.Type), Result.ObstacleHeight, Result.ObstacleDepth);
		return false;
	}

	if (bIsTraversing)
	{
		FinishTraversal(true, true);
	}

	const bool bMovesCharacter = ShouldMoveCharacterLocally();
	UAnimInstance* AnimInstance = GetAnimInstance();
	UAnimMontage* Montage = ResolveMontage(*Action);
	const bool bCanUseFallback = bMovesCharacter && Def->bUseRootMotionFallback;

	if (bMovesCharacter && !(Montage && AnimInstance) && !bCanUseFallback)
	{
		UE_LOG(LogAVTraversal, Warning, TEXT("%s: traversal %d sin montaje/AnimInstance y con el modo procedural desactivado."),
			*GetNameSafe(Character), static_cast<int32>(Result.Type));
		return false;
	}

	++TraversalInstanceId;
	const uint32 InstanceId = TraversalInstanceId;

	CurrentResult = Result;
	CurrentType = Result.Type;
	bIsTraversing = true;
	bLocallyPredicted = bPredicted;
	bUsingFallback = false;
	CurrentMontage = nullptr;

	ApplyWarpTargets(Result);

	if (bMovesCharacter)
	{
		if (Def->bIgnoreObstacleWhileTraversing && ObstacleComponent)
		{
			if (UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
			{
				Capsule->IgnoreComponentWhenMoving(ObstacleComponent, true);
				IgnoredObstacle = ObstacleComponent;
			}
		}
		// Flying: el CMC aplica el Z del root motion y no hay gravedad durante el montaje.
		CMC->SetMovementMode(MOVE_Flying);
		bChangedMovementMode = true;
	}

	float ExpectedDuration = Action->FallbackDuration;
	bool bStarted = false;

	if (Montage && AnimInstance)
	{
		const float PlayRate = FMath::Max(0.1f, Action->PlayRate);
		const float Duration = AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::Duration, 0.f, true);
		if (Duration > 0.f)
		{
			CurrentMontage = Montage;

			FOnMontageBlendingOutStarted BlendingOutDelegate =
				FOnMontageBlendingOutStarted::CreateUObject(this, &UAVTraversalComponent::HandleMontageBlendingOut, InstanceId);
			AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, Montage);

			FOnMontageEnded EndedDelegate = FOnMontageEnded::CreateUObject(this, &UAVTraversalComponent::HandleMontageEnded, InstanceId);
			AnimInstance->Montage_SetEndDelegate(EndedDelegate, Montage);

			ExpectedDuration = Duration;
			bStarted = true;
		}
		else
		{
			UE_LOG(LogAVTraversal, Warning, TEXT("%s: no se pudo reproducir el montaje %s (falta el slot '%s' en el AnimBP?)."),
				*GetNameSafe(Character), *GetNameSafe(Montage), *FAVAnimNames::SlotFullBody.ToString());
		}
	}

	if (!bStarted && bCanUseFallback)
	{
		BuildFallbackSegments(Result, Action->FallbackDuration);
		if (ApplyNextFallbackSegment())
		{
			bUsingFallback = true;
			const FVector Forward = Result.GetTraversalForward();
			if (!Forward.IsNearlyZero())
			{
				Character->SetActorRotation(Forward.Rotation());
			}
			SetComponentTickEnabled(true);
			ExpectedDuration = Action->FallbackDuration;
			bStarted = true;
		}
	}

	if (!bStarted && !bMovesCharacter)
	{
		// Proxy simulado sin montaje: solo estado (para el AnimBP); la posicion llega replicada.
		bStarted = true;
	}

	if (!bStarted)
	{
		CleanupTraversal(false);
		return false;
	}

	World->GetTimerManager().SetTimer(SafetyTimerHandle, this, &UAVTraversalComponent::HandleSafetyTimeout,
		FMath::Max(0.05f, ExpectedDuration + Def->SafetyTimeoutMargin), false);

	UE_LOG(LogAVTraversal, Verbose, TEXT("%s: traversal %d iniciado (altura %.1f, profundidad %.1f, %s%s)."),
		*GetNameSafe(Character), static_cast<int32>(CurrentType), Result.ObstacleHeight, Result.ObstacleDepth,
		bUsingFallback ? TEXT("procedural") : TEXT("montaje"), bPredicted ? TEXT(", predicho") : TEXT(""));

	OnTraversalStarted.Broadcast(CurrentType);
	return true;
}

void UAVTraversalComponent::BuildFallbackSegments(const FAVTraversalCheckResult& Result, float TotalDuration)
{
	FallbackSegments.Reset();
	FallbackSegmentIndex = INDEX_NONE;

	const ACharacter* Character = GetCharacterOwner();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (!Capsule)
	{
		return;
	}

	const UAVTraversalDefinition* Def = GetEffectiveDefinition();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector Up(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight() + Def->ClearanceZ);
	FVector Forward = Result.GetTraversalForward();
	if (Forward.IsNearlyZero())
	{
		Forward = Character->GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector FrontLedge = Result.FrontLedgeLocation;

	// Puntos del centro de la capsula.
	TArray<FVector, TInlineAllocator<3>> Points;
	switch (Result.Type)
	{
	case EAVTraversalType::Vault:
		Points.Add(FrontLedge + Forward * (Result.ObstacleDepth * 0.5f) + Up);
		if (Result.bHasBackFloor)
		{
			Points.Add(FVector(Result.BackFloorLocation) + Up);
		}
		else
		{
			Points.Add(FVector(Result.BackLedgeLocation) + Forward * (Radius + Def->LandForwardOffset) + Up);
		}
		break;
	case EAVTraversalType::MantleLow:
	case EAVTraversalType::MantleHigh:
		Points.Add(FrontLedge - Forward * (Radius + 2.f) + Up);
		Points.Add(ComputeMantleLandLocation(Result) + Up);
		break;
	case EAVTraversalType::DropDown:
		// Paso fuera del borde a la altura actual; la gravedad hace el resto (termina en Falling).
		Points.Add(FrontLedge + Forward * (Radius + Def->LandForwardOffset) + Up);
		break;
	default:
		return;
	}

	// Reparte la duracion por longitud de tramo.
	FVector Previous = Character->GetActorLocation();
	float TotalLength = 0.f;
	for (const FVector& Point : Points)
	{
		TotalLength += static_cast<float>(FVector::Dist(Previous, Point));
		Previous = Point;
	}
	TotalLength = FMath::Max(TotalLength, 1.f);

	Previous = Character->GetActorLocation();
	for (const FVector& Point : Points)
	{
		FAVTraversalFallbackSegment& Segment = FallbackSegments.AddDefaulted_GetRef();
		Segment.Target = Point;
		Segment.Duration = FMath::Max(0.05f, TotalDuration * static_cast<float>(FVector::Dist(Previous, Point)) / TotalLength);
		Previous = Point;
	}
}

bool UAVTraversalComponent::ApplyNextFallbackSegment()
{
	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* CMC = GetCharacterMovement();
	if (!Character || !CMC)
	{
		return false;
	}

	++FallbackSegmentIndex;
	if (!FallbackSegments.IsValidIndex(FallbackSegmentIndex))
	{
		return false;
	}

	const FAVTraversalFallbackSegment& Segment = FallbackSegments[FallbackSegmentIndex];
	const bool bLastSegment = FallbackSegmentIndex == FallbackSegments.Num() - 1;

	TSharedPtr<FRootMotionSource_MoveToForce> MoveTo = MakeShared<FRootMotionSource_MoveToForce>();
	MoveTo->InstanceName = AVTraversalPrivate::FallbackRootMotionName;
	MoveTo->AccumulateMode = ERootMotionAccumulateMode::Override;
	MoveTo->Priority = AVTraversalPrivate::FallbackRootMotionPriority;
	MoveTo->StartLocation = Character->GetActorLocation();
	MoveTo->TargetLocation = Segment.Target;
	MoveTo->Duration = Segment.Duration;
	MoveTo->bRestrictSpeedToExpected = false;
	MoveTo->PathOffsetCurve = nullptr;
	if (bLastSegment)
	{
		MoveTo->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
		MoveTo->FinishVelocityParams.ClampVelocity = AVTraversalPrivate::FallbackExitClampVelocity;
	}
	else
	{
		MoveTo->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
		MoveTo->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	}

	FallbackRootMotionId = CMC->ApplyRootMotionSource(MoveTo);
	return FallbackRootMotionId != static_cast<uint16>(ERootMotionSourceID::Invalid);
}

void UAVTraversalComponent::HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 InstanceId)
{
	// Al empezar el blend out se devuelve el control a la locomocion.
	if (InstanceId != TraversalInstanceId || !bIsTraversing)
	{
		return;
	}
	FinishTraversal(bInterrupted, false);
}

void UAVTraversalComponent::HandleMontageEnded(UAnimMontage* Montage, bool bInterrupted, uint32 InstanceId)
{
	if (InstanceId != TraversalInstanceId || !bIsTraversing)
	{
		return;
	}
	FinishTraversal(bInterrupted, false);
}

void UAVTraversalComponent::HandleSafetyTimeout()
{
	if (!bIsTraversing)
	{
		return;
	}
	UE_LOG(LogAVTraversal, Verbose, TEXT("%s: traversal %d abortado por tiempo de seguridad."),
		*GetNameSafe(GetOwner()), static_cast<int32>(CurrentType));
	FinishTraversal(true, true);
}

void UAVTraversalComponent::FinishTraversal(bool bInterrupted, bool bStopMontage)
{
	if (!bIsTraversing)
	{
		return;
	}

	const EAVTraversalType FinishedType = CleanupTraversal(bStopMontage);

	// Servidor: deja de publicar el traversal (los que entren tarde no lo reproducen). El contador no cambia.
	if (GetOwnerRole() == ROLE_Authority && TraversalState.Result.Type != EAVTraversalType::None)
	{
		TraversalState.Result.Type = EAVTraversalType::None;
	}

	UE_LOG(LogAVTraversal, Verbose, TEXT("%s: traversal %d terminado%s."),
		*GetNameSafe(GetOwner()), static_cast<int32>(FinishedType), bInterrupted ? TEXT(" (interrumpido)") : TEXT(""));

	OnTraversalFinished.Broadcast(FinishedType, bInterrupted);
}

EAVTraversalType UAVTraversalComponent::CleanupTraversal(bool bStopMontage)
{
	const EAVTraversalType PreviousType = CurrentType;
	const UAVTraversalDefinition* Def = GetEffectiveDefinition();

	// Primero se invalida el estado para que los delegados del montaje que se disparen ahora no re-entren.
	bIsTraversing = false;
	CurrentType = EAVTraversalType::None;
	++TraversalInstanceId;

	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
		LastTraversalEndTime = World->GetTimeSeconds();
	}
	SetComponentTickEnabled(false);

	ACharacter* Character = GetCharacterOwner();
	UCharacterMovementComponent* CMC = GetCharacterMovement();

	if (bUsingFallback && CMC && FallbackRootMotionId != static_cast<uint16>(ERootMotionSourceID::Invalid))
	{
		CMC->RemoveRootMotionSourceByID(FallbackRootMotionId);
	}
	bUsingFallback = false;
	FallbackRootMotionId = static_cast<uint16>(ERootMotionSourceID::Invalid);
	FallbackSegments.Reset();
	FallbackSegmentIndex = INDEX_NONE;

	if (bStopMontage && CurrentMontage)
	{
		UAnimInstance* AnimInstance = GetAnimInstance();
		if (AnimInstance && AnimInstance->Montage_IsPlaying(CurrentMontage))
		{
			AnimInstance->Montage_Stop(Def->CancelBlendOutTime, CurrentMontage);
		}
	}
	CurrentMontage = nullptr;

	ClearWarpTargets();

	if (UPrimitiveComponent* Obstacle = IgnoredObstacle.Get())
	{
		if (UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr)
		{
			Capsule->IgnoreComponentWhenMoving(Obstacle, false);
		}
	}
	IgnoredObstacle.Reset();

	if (bChangedMovementMode && CMC && CMC->MovementMode == MOVE_Flying)
	{
		// Mantle termina parado arriba; Vault/DropDown terminan cayendo hasta el piso.
		CMC->SetMovementMode(AVTraversalPrivate::IsMantleType(PreviousType) ? MOVE_Walking : MOVE_Falling);
	}
	bChangedMovementMode = false;
	bLocallyPredicted = false;

	return PreviousType;
}

// ------------------------------------------------------------------------------------------------
// Debug
// ------------------------------------------------------------------------------------------------

void UAVTraversalComponent::DrawDebugResult(const FAVTraversalCheckResult& Result, bool bSuccess) const
{
#if ENABLE_DRAW_DEBUG
	if (AVTraversalPrivate::CVarTraversalDebug.GetValueOnGameThread() <= 0)
	{
		return;
	}
	const UWorld* World = GetWorld();
	const AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return;
	}

	constexpr float LifeTime = 3.f;
	if (!bSuccess)
	{
		DrawDebugSphere(World, Owner->GetActorLocation() + Owner->GetActorForwardVector() * 50.f, 10.f, 8, FColor::Red, false, LifeTime);
		return;
	}

	DrawDebugSphere(World, Result.FrontLedgeLocation, 8.f, 8, FColor::Green, false, LifeTime);
	DrawDebugLine(World, Result.FrontLedgeLocation, FVector(Result.FrontLedgeLocation) + FVector(Result.FrontLedgeNormal) * 40.f, FColor::Green, false, LifeTime, 0, 1.5f);
	if (Result.bHasBackLedge)
	{
		DrawDebugSphere(World, Result.BackLedgeLocation, 8.f, 8, FColor::Yellow, false, LifeTime);
	}
	if (Result.bHasBackFloor)
	{
		DrawDebugSphere(World, Result.BackFloorLocation, 8.f, 8, FColor::Blue, false, LifeTime);
	}
	if (AVTraversalPrivate::IsMantleType(Result.Type))
	{
		DrawDebugSphere(World, ComputeMantleLandLocation(Result), 8.f, 8, FColor::Cyan, false, LifeTime);
	}
#endif
}
