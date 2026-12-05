// American Vice - P07 Recuperacion: implementacion de UAVRagdollRecoveryComponent.

#include "Recovery/AVRagdollRecoveryComponent.h"

#include "Recovery/AVRagdollRecoveryDefinition.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "Interfaces/AVRagdollInterface.h"
#include "AVAnimNames.h"
#include "AVLog.h"

#include "AlphaBlend.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AVRagdollRecoveryComponent)

namespace AVRagdollRecoveryPrivate
{
	static bool IsFullRagdollState(EAVRagdollState State)
	{
		return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious;
	}
}

UAVRagdollRecoveryComponent::UAVRagdollRecoveryComponent()
{
	// Tick solo en servidor y solo mientras hay ragdoll completo (chequeo de recuperacion automatica).
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.2f;

	SetIsReplicatedByDefault(true);
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

void UAVRagdollRecoveryComponent::BeginPlay()
{
	Super::BeginPlay();

	SetComponentTickInterval(GetEffectiveDefinition()->AutoRecoverCheckInterval);
	TryAutoInitialize();
}

void UAVRagdollRecoveryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
	}

	if (Ragdoll)
	{
		Ragdoll->OnRagdollStateChanged.RemoveDynamic(this, &UAVRagdollRecoveryComponent::HandleRagdollStateChanged);
	}

	bLocalRecovering = false;
	bHasValidSnapshot = false;
	ActiveMontage = nullptr;

	Super::EndPlay(EndPlayReason);
}

void UAVRagdollRecoveryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAVRagdollRecoveryComponent, RecoveryNetState);
}

void UAVRagdollRecoveryComponent::InitializeRecovery(UAVActiveRagdollComponent* InRagdoll, USkeletalMeshComponent* InMesh, UCapsuleComponent* InCapsule)
{
	if (Ragdoll && Ragdoll != InRagdoll)
	{
		Ragdoll->OnRagdollStateChanged.RemoveDynamic(this, &UAVRagdollRecoveryComponent::HandleRagdollStateChanged);
	}

	Ragdoll = InRagdoll;
	Mesh = InMesh;
	Capsule = InCapsule;
	bInitialized = (Mesh != nullptr && Capsule != nullptr);

	if (!bInitialized)
	{
		UE_LOG(LogAVRagdollRecovery, Warning, TEXT("%s: InitializeRecovery sin malla o capsula; la recuperacion queda desactivada."), *GetNameSafe(GetOwner()));
		return;
	}

	if (!Ragdoll)
	{
		UE_LOG(LogAVRagdollRecovery, Warning, TEXT("%s: InitializeRecovery sin UAVActiveRagdollComponent; solo se podra recolocar sin estados de ragdoll."), *GetNameSafe(GetOwner()));
	}

	// Los defaults de la malla solo se toman con el personaje en estado normal (no en medio de un ragdoll).
	if (!bMeshDefaultsCached || !IsInFullRagdollState())
	{
		CacheMeshDefaults();
	}

	BindRagdollEvents();
	LoadMontages();

	if (IsInFullRagdollState() && !bTrackingRagdoll)
	{
		bTrackingRagdoll = true;
		RagdollStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		RestAccumTime = 0.f;
	}

	UpdateAutoRecoverTick();

	// Replicacion recibida antes de inicializar (ej. cliente que entra con el personaje levantandose).
	if (GetOwnerRole() != ROLE_Authority && RecoveryNetState.bRecovering && !bLocalRecovering)
	{
		OnRep_RecoveryState();
	}
}

void UAVRagdollRecoveryComponent::TryAutoInitialize()
{
	if (bInitialized)
	{
		return;
	}

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	UAVActiveRagdollComponent* FoundRagdoll = Owner->FindComponentByClass<UAVActiveRagdollComponent>();
	USkeletalMeshComponent* FoundMesh = nullptr;
	UCapsuleComponent* FoundCapsule = nullptr;

	if (ACharacter* Character = Cast<ACharacter>(Owner))
	{
		FoundMesh = Character->GetMesh();
		FoundCapsule = Character->GetCapsuleComponent();
	}
	else
	{
		FoundMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
		FoundCapsule = Owner->FindComponentByClass<UCapsuleComponent>();
	}

	if (FoundMesh && FoundCapsule)
	{
		InitializeRecovery(FoundRagdoll, FoundMesh, FoundCapsule);
	}
}

void UAVRagdollRecoveryComponent::BindRagdollEvents()
{
	if (Ragdoll)
	{
		Ragdoll->OnRagdollStateChanged.AddUniqueDynamic(this, &UAVRagdollRecoveryComponent::HandleRagdollStateChanged);
	}
}

void UAVRagdollRecoveryComponent::CacheMeshDefaults()
{
	if (!Mesh)
	{
		return;
	}

	MeshDefaultParent = Mesh->GetAttachParent();
	MeshDefaultSocket = Mesh->GetAttachSocketName();
	MeshDefaultRelativeTransform = Mesh->GetRelativeTransform();

	// En ACharacter el offset base es la referencia (el suavizado de red de proxies lo usa).
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		if (Character->GetMesh() == Mesh)
		{
			MeshDefaultRelativeTransform.SetLocation(Character->GetBaseTranslationOffset());
			MeshDefaultRelativeTransform.SetRotation(Character->GetBaseRotationOffset());
		}
	}

	bMeshDefaultsCached = true;
}

void UAVRagdollRecoveryComponent::LoadMontages()
{
	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();

	// Carga sincronica una sola vez al inicializar (no durante el juego).
	FaceUpMontage = Def->GetUpFaceUpMontage.IsNull() ? nullptr : Def->GetUpFaceUpMontage.LoadSynchronous();
	FaceDownMontage = Def->GetUpFaceDownMontage.IsNull() ? nullptr : Def->GetUpFaceDownMontage.LoadSynchronous();

	if (!FaceUpMontage || !FaceDownMontage)
	{
		UE_LOG(LogAVRagdollRecovery, Log, TEXT("%s: falta montaje de levantarse (boca arriba: %s, boca abajo: %s); se usa mezcla sin montaje."),
			*GetNameSafe(GetOwner()), *GetNameSafe(FaceUpMontage), *GetNameSafe(FaceDownMontage));
	}

	for (const UAnimMontage* Montage : { FaceUpMontage.Get(), FaceDownMontage.Get() })
	{
		if (Montage && !Montage->IsValidSlot(FAVAnimNames::SlotFullBody))
		{
			UE_LOG(LogAVRagdollRecovery, Warning, TEXT("Montaje %s no usa el slot '%s'; el AnimBP no lo va a mostrar."),
				*GetNameSafe(Montage), *FAVAnimNames::SlotFullBody.ToString());
		}
	}
}

// ------------------------------------------------------------------------------------------------
// Consultas
// ------------------------------------------------------------------------------------------------

const UAVRagdollRecoveryDefinition* UAVRagdollRecoveryComponent::GetEffectiveDefinition() const
{
	if (Definition)
	{
		return Definition.Get();
	}

	if (!bWarnedMissingDefinition)
	{
		bWarnedMissingDefinition = true;
		UE_LOG(LogAVRagdollRecovery, Warning, TEXT("%s: UAVRagdollRecoveryComponent sin Definition; se usan los defaults de codigo."), *GetNameSafe(GetOwner()));
	}

	return GetDefault<UAVRagdollRecoveryDefinition>();
}

EAVRagdollState UAVRagdollRecoveryComponent::GetCurrentRagdollState() const
{
	if (Ragdoll)
	{
		if (const IAVRagdollInterface* RagdollInterface = Cast<IAVRagdollInterface>(Ragdoll.Get()))
		{
			return RagdollInterface->GetRagdollState();
		}
	}
	return EAVRagdollState::Normal;
}

bool UAVRagdollRecoveryComponent::IsInFullRagdollState() const
{
	return AVRagdollRecoveryPrivate::IsFullRagdollState(GetCurrentRagdollState());
}

bool UAVRagdollRecoveryComponent::CanRecover() const
{
	if (!bInitialized || !Mesh || !Capsule || !Ragdoll || bLocalRecovering)
	{
		return false;
	}

	const EAVRagdollState State = GetCurrentRagdollState();
	// Recovering sin recuperacion local: P05 paso a Recovering por su cuenta y falta levantarse.
	return AVRagdollRecoveryPrivate::IsFullRagdollState(State) || State == EAVRagdollState::Recovering;
}

bool UAVRagdollRecoveryComponent::IsRecovering() const
{
	return bLocalRecovering;
}

EAVRagdollFacing UAVRagdollRecoveryComponent::GetFacing() const
{
	if (bLocalRecovering || RecoveryNetState.bRecovering)
	{
		return RecoveryNetState.Facing;
	}

	if (IsInFullRagdollState())
	{
		EAVRagdollFacing LiveFacing = RecoveryNetState.Facing;
		float HeadingYaw = 0.f;
		if (ComputeFacingAndHeading(LiveFacing, HeadingYaw))
		{
			return LiveFacing;
		}
	}

	return RecoveryNetState.Facing;
}

float UAVRagdollRecoveryComponent::GetRecoveryBlendAlpha() const
{
	if (!bLocalRecovering || !bHasValidSnapshot)
	{
		return 1.f;
	}

	const UWorld* World = GetWorld();
	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();
	if (!World || Def->PoseBlendTime <= KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}

	const float Linear = FMath::Clamp(static_cast<float>((World->GetTimeSeconds() - LocalBlendStartTime) / Def->PoseBlendTime), 0.f, 1.f);
	return FMath::Clamp(FAlphaBlend::AlphaToBlendOption(Linear, Def->PoseBlendOption, Def->PoseBlendCustomCurve.Get()), 0.f, 1.f);
}

FName UAVRagdollRecoveryComponent::GetPoseSnapshotName() const
{
	return FAVAnimNames::RagdollPoseSnapshot;
}

float UAVRagdollRecoveryComponent::GetServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.f;
	}

	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return static_cast<float>(GameState->GetServerWorldTimeSeconds());
	}
	return static_cast<float>(World->GetTimeSeconds());
}

UAnimMontage* UAVRagdollRecoveryComponent::GetMontageForFacing(EAVRagdollFacing Facing) const
{
	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();
	if (Facing == EAVRagdollFacing::FaceUp)
	{
		return FaceUpMontage ? FaceUpMontage.Get() : Def->GetUpFaceUpMontage.Get();
	}
	return FaceDownMontage ? FaceDownMontage.Get() : Def->GetUpFaceDownMontage.Get();
}

// ------------------------------------------------------------------------------------------------
// Calculo de facing / ubicacion final (servidor)
// ------------------------------------------------------------------------------------------------

bool UAVRagdollRecoveryComponent::ComputeFacingAndHeading(EAVRagdollFacing& OutFacing, float& OutHeadingYaw) const
{
	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();
	if (!Mesh || Mesh->GetBoneIndex(Def->PelvisBone) == INDEX_NONE || Mesh->GetBoneIndex(Def->FacingBone) == INDEX_NONE)
	{
		return false;
	}

	const FVector PelvisLocation = Mesh->GetSocketLocation(Def->PelvisBone);
	const FVector UpperLocation = Mesh->GetSocketLocation(Def->FacingBone);
	const FVector SpineDir = (UpperLocation - PelvisLocation).GetSafeNormal();

	// Normal del pecho: eje local del hueso o Cross(derecha, columna) (UE: Cross(+Y, +Z) = +X = adelante).
	FVector ChestDir = FVector::ZeroVector;
	const bool bHasSideBones = Mesh->GetBoneIndex(Def->LeftSideBone) != INDEX_NONE && Mesh->GetBoneIndex(Def->RightSideBone) != INDEX_NONE;
	if (Def->bUseFacingBoneAxis || !bHasSideBones)
	{
		ChestDir = Mesh->GetSocketQuaternion(Def->FacingBone).RotateVector(Def->FacingBoneChestAxis).GetSafeNormal();
	}
	else
	{
		const FVector RightDir = (Mesh->GetSocketLocation(Def->RightSideBone) - Mesh->GetSocketLocation(Def->LeftSideBone)).GetSafeNormal();
		ChestDir = FVector::CrossProduct(RightDir, SpineDir).GetSafeNormal();
	}

	if (ChestDir.IsNearlyZero())
	{
		return false;
	}

	OutFacing = (ChestDir.Z >= 0.0) ? EAVRagdollFacing::FaceUp : EAVRagdollFacing::FaceDown;

	const FVector Head2D(SpineDir.X, SpineDir.Y, 0.0);
	if (Head2D.SizeSquared() > 0.01)
	{
		OutHeadingYaw = static_cast<float>(Head2D.Rotation().Yaw);
	}
	else
	{
		// Columna casi vertical: el yaw final mira hacia donde apunta el pecho.
		const FVector Chest2D(ChestDir.X, ChestDir.Y, 0.0);
		if (Chest2D.SizeSquared() <= 0.01)
		{
			return false;
		}
		const float YawOffset = (OutFacing == EAVRagdollFacing::FaceUp) ? Def->FaceUpYawOffsetDeg : Def->FaceDownYawOffsetDeg;
		OutHeadingYaw = static_cast<float>(Chest2D.Rotation().Yaw) - YawOffset;
	}

	return true;
}

bool UAVRagdollRecoveryComponent::ComputeRecoveryTarget(EAVRagdollFacing& OutFacing, FVector& OutLocation, float& OutYaw) const
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World || !Mesh || !Capsule)
	{
		return false;
	}

	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();

	EAVRagdollFacing Facing = EAVRagdollFacing::FaceUp;
	float HeadingYaw = static_cast<float>(Owner->GetActorRotation().Yaw) - Def->FaceUpYawOffsetDeg;
	if (!ComputeFacingAndHeading(Facing, HeadingYaw))
	{
		UE_LOG(LogAVRagdollRecovery, Verbose, TEXT("%s: no se pudo calcular el facing desde los huesos; se usa boca arriba y el yaw del actor."), *GetNameSafe(Owner));
		Facing = EAVRagdollFacing::FaceUp;
		HeadingYaw = static_cast<float>(Owner->GetActorRotation().Yaw) - Def->FaceUpYawOffsetDeg;
	}

	const float YawOffset = (Facing == EAVRagdollFacing::FaceUp) ? Def->FaceUpYawOffsetDeg : Def->FaceDownYawOffsetDeg;
	const float FinalYaw = static_cast<float>(FRotator::NormalizeAxis(static_cast<double>(HeadingYaw + YawOffset)));
	const FRotator FinalRotation(0.0, FinalYaw, 0.0);

	const FVector PelvisLocation = Ragdoll ? Ragdoll->GetPelvisLocation() : Mesh->GetSocketLocation(Def->PelvisBone);
	const FVector RootOffsetLocal = (Facing == EAVRagdollFacing::FaceUp) ? Def->FaceUpRootOffset : Def->FaceDownRootOffset;
	const FVector RootOffset = FinalRotation.RotateVector(FVector(RootOffsetLocal.X, RootOffsetLocal.Y, 0.0));
	const FVector Base = PelvisLocation + RootOffset;

	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();

	// Trace al piso bajo la pelvis.
	const FVector TraceStart(Base.X, Base.Y, PelvisLocation.Z + Def->GroundTraceUp);
	const FVector TraceEnd(Base.X, Base.Y, PelvisLocation.Z - Def->GroundTraceDistance);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(AVRagdollRecoveryGround), false, Owner);
	FHitResult Hit;

	double FinalZ = 0.0;
	if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, Def->GroundTraceChannel.GetValue(), QueryParams))
	{
		FinalZ = Hit.ImpactPoint.Z + HalfHeight + Def->GroundClearance;
	}
	else
	{
		FinalZ = PelvisLocation.Z - Def->FallbackPelvisHeight + HalfHeight + Def->GroundClearance;
	}

	FVector FinalLocation(Base.X, Base.Y, FinalZ);

	// Sacar la capsula de paredes/objetos si la ubicacion final los penetra.
	if (Def->bResolvePenetration)
	{
		FVector FreeSpot = FinalLocation;
		if (World->FindTeleportSpot(Owner, FreeSpot, FinalRotation))
		{
			FinalLocation = FreeSpot;
		}
	}

	OutFacing = Facing;
	OutLocation = FinalLocation;
	OutYaw = FinalYaw;
	return true;
}

// ------------------------------------------------------------------------------------------------
// Inicio (servidor) y replicacion
// ------------------------------------------------------------------------------------------------

bool UAVRagdollRecoveryComponent::StartRecovery()
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return false;
	}

	// Reentrada (P05 puede llamar StartRecovery desde RequestRagdollState/RequestRecovery mientras arrancamos).
	if (bStartingRecovery || bLocalRecovering)
	{
		return true;
	}

	TryAutoInitialize();

	if (!CanRecover())
	{
		UE_LOG(LogAVRagdollRecovery, Verbose, TEXT("%s: StartRecovery rechazado (estado %d)."), *GetNameSafe(Owner), static_cast<int32>(GetCurrentRagdollState()));
		return false;
	}

	FAVRecoveryNetState NewState;
	FVector FinalLocation = FVector::ZeroVector;
	float FinalYaw = 0.f;
	EAVRagdollFacing Facing = EAVRagdollFacing::FaceUp;
	if (!ComputeRecoveryTarget(Facing, FinalLocation, FinalYaw))
	{
		return false;
	}

	NewState.bRecovering = true;
	NewState.Facing = Facing;
	NewState.FinalLocation = FinalLocation;
	NewState.FinalYaw = FinalYaw;
	NewState.Counter = static_cast<uint8>(RecoveryNetState.Counter + 1);
	NewState.StartServerTime = GetServerTimeSeconds();

	TGuardValue<bool> StartingGuard(bStartingRecovery, true);

	RecoveryNetState = NewState;
	if (!ApplyRecoveryLocal(RecoveryNetState, 0.f))
	{
		RecoveryNetState.bRecovering = false;
		return false;
	}

	// El estado de P05 pasa a Recovering (replica). P05 puede reentrar aca: el guard lo absorbe.
	if (IAVRagdollInterface* RagdollInterface = Cast<IAVRagdollInterface>(Ragdoll.Get()))
	{
		if (bLocalRecovering && RagdollInterface->GetRagdollState() != EAVRagdollState::Recovering)
		{
			RagdollInterface->RequestRagdollState(EAVRagdollState::Recovering);
		}
	}

	Owner->ForceNetUpdate();

	UE_LOG(LogAVRagdollRecovery, Verbose, TEXT("%s: recuperacion %d iniciada (%s) en %s yaw %.1f."), *GetNameSafe(Owner), RecoveryNetState.Counter,
		RecoveryNetState.Facing == EAVRagdollFacing::FaceUp ? TEXT("boca arriba") : TEXT("boca abajo"),
		*FVector(RecoveryNetState.FinalLocation).ToString(), RecoveryNetState.FinalYaw);

	return true;
}

void UAVRagdollRecoveryComponent::OnRep_RecoveryState()
{
	if (GetOwnerRole() == ROLE_Authority)
	{
		return;
	}

	if (!bInitialized)
	{
		// InitializeRecovery vuelve a llamar a este OnRep si hace falta.
		TryAutoInitialize();
		return;
	}

	if (RecoveryNetState.bRecovering)
	{
		if (!bLocalRecovering || LocalCounter != RecoveryNetState.Counter)
		{
			const float Elapsed = FMath::Max(0.f, GetServerTimeSeconds() - RecoveryNetState.StartServerTime);
			ApplyRecoveryLocal(RecoveryNetState, Elapsed);
		}
		return;
	}

	// El servidor termino o cancelo la recuperacion que estamos mostrando.
	if (bLocalRecovering && LocalCounter == RecoveryNetState.Counter)
	{
		const EAVRagdollState State = GetCurrentRagdollState();
		if (AVRagdollRecoveryPrivate::IsFullRagdollState(State) || State == EAVRagdollState::Dead)
		{
			AbortRecoveryLocal();
			return;
		}

		const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (!ActiveMontage || !AnimInstance || !AnimInstance->Montage_IsPlaying(ActiveMontage))
		{
			FinishRecoveryLocal();
		}
		// Si el montaje sigue, termina solo (blend out o temporizador de seguridad).
	}
}

// ------------------------------------------------------------------------------------------------
// Ejecucion local (cada maquina)
// ------------------------------------------------------------------------------------------------

bool UAVRagdollRecoveryComponent::ApplyRecoveryLocal(const FAVRecoveryNetState& State, float ElapsedSinceStart)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!bInitialized || !Owner || !World || !Mesh || !Capsule)
	{
		UE_LOG(LogAVRagdollRecovery, Warning, TEXT("%s: no se puede aplicar la recuperacion (componente sin inicializar)."), *GetNameSafe(Owner));
		return false;
	}

	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();
	UAnimInstance* AnimInstance = Mesh->GetAnimInstance();

	// Cortar una recuperacion local anterior (llego una nueva del servidor).
	if (bLocalRecovering)
	{
		bLocalRecovering = false;
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
		if (ActiveMontage && AnimInstance)
		{
			AnimInstance->Montage_Stop(0.f, ActiveMontage);
		}
		ActiveMontage = nullptr;
	}

	const float PlayRate = FMath::Max(Def->MontagePlayRate, 0.1f);
	UAnimMontage* Montage = AnimInstance ? GetMontageForFacing(State.Facing) : nullptr;
	const float MontageDuration = Montage ? Montage->GetPlayLength() / PlayRate : 0.f;
	const bool bCatchUp = ElapsedSinceStart > Def->LateCatchUpThreshold;

	// 1. Snapshot de la pose del ragdoll (antes de apagar la fisica). En servidor dedicado no hace falta.
	bHasValidSnapshot = false;
	const bool bWantSnapshot = !bCatchUp && Def->PoseBlendTime > KINDA_SMALL_NUMBER && AnimInstance != nullptr
		&& Mesh->GetSkeletalMeshAsset() != nullptr && GetNetMode() != NM_DedicatedServer;
	const FTransform OldMeshTransform = Mesh->GetComponentTransform();
	if (bWantSnapshot)
	{
		Mesh->SnapshotPose(WorkingSnapshot);
	}

	// 2. P05 apaga la simulacion conservando la pose.
	if (Ragdoll)
	{
		Ragdoll->StopSimulationForRecovery();
	}

	// 3. Movimiento quieto mientras se levanta.
	SetMovementModeForRecovery(true);

	// 4. Capsula a la ubicacion/yaw del servidor (los clientes corrigen aca su ragdoll local).
	Capsule->SetWorldLocationAndRotation(FVector(State.FinalLocation), FRotator(0.0, State.FinalYaw, 0.0), false, nullptr, ETeleportType::TeleportPhysics);

	// 5. Malla de vuelta a su padre y offset relativo.
	RestoreMeshRelativeTransform();

	// 6. Corregir el root del snapshot para que la pose quede en el mismo lugar del mundo (sin salto).
	if (bWantSnapshot && WorkingSnapshot.bIsValid && WorkingSnapshot.LocalTransforms.Num() > 0)
	{
		const FTransform NewMeshTransform = Mesh->GetComponentTransform();
		const FTransform RootWorld = WorkingSnapshot.LocalTransforms[0] * OldMeshTransform;
		WorkingSnapshot.LocalTransforms[0] = RootWorld.GetRelativeTransform(NewMeshTransform);

		const FName SnapshotName = GetPoseSnapshotName();
		FPoseSnapshot& StoredSnapshot = AnimInstance->AddPoseSnapshot(SnapshotName);
		StoredSnapshot = WorkingSnapshot;
		StoredSnapshot.SnapshotName = SnapshotName;
		bHasValidSnapshot = true;
	}

	// 7. Montaje de levantarse en el slot de cuerpo completo.
	ActiveMontage = nullptr;
	const bool bPlayMontage = Montage != nullptr && (!bCatchUp || ElapsedSinceStart < MontageDuration);
	if (bPlayMontage)
	{
		const float StartPosition = bCatchUp ? ElapsedSinceStart * PlayRate : 0.f;
		// Con snapshot la mezcla la hace el AnimBP; sin snapshot el montaje mezcla por su cuenta.
		const FAlphaBlendArgs BlendIn(bHasValidSnapshot ? Def->MontageBlendInTime : Def->PoseBlendTime);
		const float PlayedLength = AnimInstance->Montage_PlayWithBlendIn(Montage, BlendIn, PlayRate, EMontagePlayReturnType::MontageLength, StartPosition, true);
		if (PlayedLength > 0.f)
		{
			ActiveMontage = Montage;
			FOnMontageBlendingOutStarted BlendingOutDelegate = FOnMontageBlendingOutStarted::CreateUObject(
				this, &UAVRagdollRecoveryComponent::HandleGetUpMontageBlendingOut, State.Counter);
			AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, Montage);
		}
		else
		{
			UE_LOG(LogAVRagdollRecovery, Warning, TEXT("%s: no se pudo reproducir el montaje %s."), *GetNameSafe(Owner), *GetNameSafe(Montage));
		}
	}

	// 8. Estado local.
	bLocalRecovering = true;
	LocalCounter = State.Counter;
	LocalBlendStartTime = World->GetTimeSeconds() - (bCatchUp ? ElapsedSinceStart : 0.f);

	// 9. Temporizador de seguridad (sin montaje es el que termina la recuperacion).
	const float TotalDuration = ActiveMontage ? (MontageDuration + Def->SafetyTimeMargin) : FMath::Max(Def->NoMontageRecoveryTime, Def->PoseBlendTime);
	const float Remaining = TotalDuration - (bCatchUp ? ElapsedSinceStart : 0.f);

	OnRecoveryStarted.Broadcast(State.Facing);
	UpdateAutoRecoverTick();

	if (Remaining <= KINDA_SMALL_NUMBER)
	{
		// Cliente que entra tarde: la recuperacion ya termino en el servidor.
		FinishRecoveryLocal();
	}
	else
	{
		World->GetTimerManager().SetTimer(SafetyTimerHandle, this, &UAVRagdollRecoveryComponent::HandleSafetyTimer, Remaining, false);
	}

	return true;
}

void UAVRagdollRecoveryComponent::RestoreMeshRelativeTransform()
{
	if (!Mesh || !bMeshDefaultsCached)
	{
		return;
	}

	USceneComponent* Parent = MeshDefaultParent ? MeshDefaultParent.Get() : static_cast<USceneComponent*>(Capsule.Get());
	if (Parent && (Mesh->GetAttachParent() != Parent || Mesh->GetAttachSocketName() != MeshDefaultSocket))
	{
		Mesh->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, MeshDefaultSocket);
	}

	Mesh->SetRelativeLocationAndRotation(MeshDefaultRelativeTransform.GetLocation(), MeshDefaultRelativeTransform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);

	// Proxies simulados: descartar el offset de suavizado de red pendiente (si no, la malla se desliza desde la posicion vieja).
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (Character && Character->GetMesh() == Mesh && GetNetMode() == NM_Client && Character->GetLocalRole() == ROLE_SimulatedProxy)
	{
		if (UCharacterMovementComponent* MovementComponent = Character->GetCharacterMovement())
		{
			if (FNetworkPredictionData_Client_Character* ClientData = MovementComponent->GetPredictionData_Client_Character())
			{
				ClientData->MeshTranslationOffset = FVector::ZeroVector;
				ClientData->OriginalMeshTranslationOffset = FVector::ZeroVector;
			}
		}
	}
}

void UAVRagdollRecoveryComponent::SetMovementModeForRecovery(bool bRecovering)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || Character->GetLocalRole() == ROLE_SimulatedProxy)
	{
		// En proxies simulados el modo de movimiento lo replica el servidor.
		return;
	}

	UCharacterMovementComponent* MovementComponent = Character->GetCharacterMovement();
	if (!MovementComponent)
	{
		return;
	}

	if (bRecovering)
	{
		MovementComponent->StopMovementImmediately();
		MovementComponent->SetMovementMode(MOVE_None);
	}
	else
	{
		// Si no hay piso, el CMC pasa solo a Falling en el proximo update.
		MovementComponent->SetMovementMode(MOVE_Walking);
	}
}

void UAVRagdollRecoveryComponent::HandleGetUpMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint8 RecoveryCounter)
{
	if (!bLocalRecovering || RecoveryCounter != LocalCounter || Montage != ActiveMontage)
	{
		return;
	}

	// Interrumpido por otro montaje (ej. tropiezo de P06): igual se considera de pie.
	FinishRecoveryLocal();
}

void UAVRagdollRecoveryComponent::HandleSafetyTimer()
{
	if (bLocalRecovering)
	{
		UE_LOG(LogAVRagdollRecovery, Verbose, TEXT("%s: recuperacion cerrada por temporizador."), *GetNameSafe(GetOwner()));
		FinishRecoveryLocal();
	}
}

void UAVRagdollRecoveryComponent::FinishRecoveryLocal()
{
	if (!bLocalRecovering)
	{
		return;
	}

	bLocalRecovering = false;
	bHasValidSnapshot = false;
	ActiveMontage = nullptr;
	bTrackingRagdoll = false;
	RestAccumTime = 0.f;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
	}

	SetMovementModeForRecovery(false);

	if (Ragdoll)
	{
		Ragdoll->NotifyRecoveryFinished();
	}

	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority() && RecoveryNetState.bRecovering && RecoveryNetState.Counter == LocalCounter)
	{
		RecoveryNetState.bRecovering = false;
		Owner->ForceNetUpdate();
	}

	OnRecoveryFinished.Broadcast();
	UpdateAutoRecoverTick();
}

void UAVRagdollRecoveryComponent::AbortRecoveryLocal()
{
	if (!bLocalRecovering)
	{
		return;
	}

	// Primero bajar la bandera: el blend out del Montage_Stop no debe terminar la recuperacion.
	bLocalRecovering = false;
	bHasValidSnapshot = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafetyTimerHandle);
	}

	if (ActiveMontage && Mesh)
	{
		if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
		{
			AnimInstance->Montage_Stop(GetEffectiveDefinition()->AbortBlendOutTime, ActiveMontage);
		}
	}
	ActiveMontage = nullptr;

	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority() && RecoveryNetState.bRecovering)
	{
		RecoveryNetState.bRecovering = false;
		Owner->ForceNetUpdate();
	}

	UE_LOG(LogAVRagdollRecovery, Verbose, TEXT("%s: recuperacion cancelada."), *GetNameSafe(Owner));
	OnRecoveryAborted.Broadcast();
}

// ------------------------------------------------------------------------------------------------
// Estados de P05 y recuperacion automatica
// ------------------------------------------------------------------------------------------------

void UAVRagdollRecoveryComponent::HandleRagdollStateChanged(EAVRagdollState OldState, EAVRagdollState NewState)
{
	const bool bNewFull = AVRagdollRecoveryPrivate::IsFullRagdollState(NewState);
	const bool bOldFull = AVRagdollRecoveryPrivate::IsFullRagdollState(OldState);

	if (bNewFull || NewState == EAVRagdollState::Dead)
	{
		// Golpeado / muerto mientras se levantaba.
		if (bLocalRecovering && !bStartingRecovery)
		{
			AbortRecoveryLocal();
		}

		if (bNewFull && (!bOldFull || !bTrackingRagdoll))
		{
			bTrackingRagdoll = true;
			RagdollStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
			RestAccumTime = 0.f;
		}
		if (NewState == EAVRagdollState::Dead)
		{
			bTrackingRagdoll = false;
		}
	}
	else if (NewState == EAVRagdollState::Recovering)
	{
		// P05 paso a Recovering por su cuenta (ej. timer de su perfil): el servidor arranca el levantarse.
		const AActor* Owner = GetOwner();
		if (Owner && Owner->HasAuthority() && !bLocalRecovering && !bStartingRecovery)
		{
			StartRecovery();
		}
	}
	else
	{
		bTrackingRagdoll = false;
		RestAccumTime = 0.f;
	}

	UpdateAutoRecoverTick();
}

void UAVRagdollRecoveryComponent::UpdateAutoRecoverTick()
{
	const AActor* Owner = GetOwner();
	const bool bNeedTick = Owner && Owner->HasAuthority() && bInitialized && Ragdoll && !bLocalRecovering
		&& GetEffectiveDefinition()->bAutoRecover && IsInFullRagdollState();

	if (IsComponentTickEnabled() != bNeedTick)
	{
		SetComponentTickEnabled(bNeedTick);
	}
}

void UAVRagdollRecoveryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	const UAVRagdollRecoveryDefinition* Def = GetEffectiveDefinition();
	if (!Owner || !World || !Owner->HasAuthority() || !Ragdoll || bLocalRecovering || !Def->bAutoRecover)
	{
		UpdateAutoRecoverTick();
		return;
	}

	const EAVRagdollState State = GetCurrentRagdollState();
	if (!AVRagdollRecoveryPrivate::IsFullRagdollState(State))
	{
		UpdateAutoRecoverTick();
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (!bTrackingRagdoll)
	{
		bTrackingRagdoll = true;
		RagdollStartTime = Now;
		RestAccumTime = 0.f;
	}

	const float Elapsed = static_cast<float>(Now - RagdollStartTime);
	const float MinTime = (State == EAVRagdollState::Unconscious) ? FMath::Max(Def->MinTimeInRagdoll, Def->UnconsciousMinTime) : Def->MinTimeInRagdoll;
	if (Elapsed < MinTime)
	{
		return;
	}

	const bool bAtRest = Ragdoll->IsAtRest() && Ragdoll->GetPelvisVelocity().SizeSquared() <= FMath::Square(static_cast<double>(Def->RestSpeedThreshold));
	RestAccumTime = bAtRest ? RestAccumTime + DeltaTime : 0.f;

	if (RestAccumTime >= Def->RestConfirmTime || Elapsed >= MinTime + Def->MaxTimeToRest)
	{
		StartRecovery();
	}
}
