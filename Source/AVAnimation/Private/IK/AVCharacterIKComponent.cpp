// American Vice - IK del personaje (P11).

#include "IK/AVCharacterIKComponent.h"
#include "IK/AVIKConfig.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Animation/AnimInstance.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

namespace AVIKPrivate
{
	/** Rotacion del pie (mundo) que alinea su "arriba" con la normal del piso, limitada. */
	static FRotator FootRotationFromNormal(const FVector& Normal, float MaxTiltDeg)
	{
		const double Roll = FMath::RadiansToDegrees(FMath::Atan2(Normal.Y, Normal.Z));
		const double Pitch = -FMath::RadiansToDegrees(FMath::Atan2(Normal.X, Normal.Z));
		const double Limit = static_cast<double>(MaxTiltDeg);
		return FRotator(FMath::Clamp(Pitch, -Limit, Limit), 0.0, FMath::Clamp(Roll, -Limit, Limit));
	}
}

UAVCharacterIKComponent::UAVCharacterIKComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// Antes de la evaluacion de la animacion (la malla ademas depende de este tick, ver BeginPlay).
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(false);
}

const UAVIKConfig* UAVCharacterIKComponent::GetEffectiveConfig() const
{
	return UAVIKConfig::Resolve(Config);
}

void UAVCharacterIKComponent::BeginPlay()
{
	Super::BeginPlay();

	const UAVIKConfig* Cfg = GetEffectiveConfig();
	if (!Config)
	{
		static bool bWarnedMissingConfig = false;
		if (!bWarnedMissingConfig)
		{
			bWarnedMissingConfig = true;
			UE_LOG(LogAVAnimation, Warning, TEXT("UAVCharacterIKComponent en %s sin Config: se usan los defaults de codigo."), *GetNameSafe(GetOwner()));
		}
	}

	// IK es cosmetico: en servidor dedicado no se calcula.
	if (Cfg->bDisableOnDedicatedServer && GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
		return;
	}

	CacheOwnerReferences();

	if (ACharacter* Character = CachedCharacter.Get())
	{
		// Leer la posicion ya movida por el CMC.
		if (UCharacterMovementComponent* CMC = Character->GetCharacterMovement())
		{
			AddTickPrerequisiteComponent(CMC);
		}
	}

	SetRelevant(false, *Cfg);
}

void UAVCharacterIKComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USkeletalMeshComponent* Mesh = CachedMesh.Get())
	{
		Mesh->RemoveTickPrerequisiteComponent(this);
	}
	if (ACharacter* Character = CachedCharacter.Get())
	{
		if (UCharacterMovementComponent* CMC = Character->GetCharacterMovement())
		{
			RemoveTickPrerequisiteComponent(CMC);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UAVCharacterIKComponent::CacheOwnerReferences()
{
	AActor* Owner = GetOwner();
	ACharacter* Character = Cast<ACharacter>(Owner);
	CachedCharacter = Character;

	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : (Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr);
	USkeletalMeshComponent* PreviousMesh = CachedMesh.Get();
	if (Mesh != PreviousMesh)
	{
		// La malla evalua la animacion despues de que este componente publico el IK del frame.
		if (PreviousMesh)
		{
			PreviousMesh->RemoveTickPrerequisiteComponent(this);
		}
		if (Mesh)
		{
			Mesh->AddTickPrerequisiteComponent(this);
		}
	}
	CachedMesh = Mesh;

	CachedOccupant = TWeakInterfacePtr<IAVVehicleOccupantInterface>(UAVImpactLibrary::FindVehicleOccupant(Owner));
	CachedRagdoll = TWeakInterfacePtr<IAVRagdollInterface>(UAVImpactLibrary::FindRagdoll(Owner));

	const UAVIKConfig* Cfg = GetEffectiveConfig();
	bHasLeftFootBone = Mesh && Mesh->DoesSocketExist(Cfg->LeftFootBone);
	bHasRightFootBone = Mesh && Mesh->DoesSocketExist(Cfg->RightFootBone);
	bHasHeadBone = Mesh && Mesh->DoesSocketExist(Cfg->HeadBone);
}

bool UAVCharacterIKComponent::ComputeRelevance(const UAVIKConfig& Cfg) const
{
	const USkeletalMeshComponent* Mesh = CachedMesh.Get();
	if (!Mesh || !Mesh->IsRegistered())
	{
		return false;
	}
	if (!Mesh->WasRecentlyRendered(Cfg.RenderedTolerance))
	{
		return false;
	}

	// Distancia a la camara del jugador local (si no hay jugador local, no hay nadie mirando).
	const UWorld* World = GetWorld();
	const APlayerController* LocalPC = (World && GEngine) ? GEngine->GetFirstLocalPlayerController(World) : nullptr;
	if (!LocalPC || !LocalPC->PlayerCameraManager)
	{
		return false;
	}
	const FVector CameraLocation = LocalPC->PlayerCameraManager->GetCameraLocation();
	const double MaxDistance = static_cast<double>(Cfg.MaxIKDistanceFromCamera);
	return FVector::DistSquared(CameraLocation, Mesh->GetComponentLocation()) <= FMath::Square(MaxDistance);
}

void UAVCharacterIKComponent::SetRelevant(bool bNewRelevant, const UAVIKConfig& Cfg)
{
	bIsRelevant = bNewRelevant;
	IKData.bIKRelevant = bNewRelevant;
	// Activo: cada frame (los valores se suavizan por tick). Inactivo: tick lento solo para detectar reactivacion.
	SetComponentTickInterval(bNewRelevant ? 0.f : Cfg.InactiveTickInterval);
	if (!bNewRelevant)
	{
		ResetIKState();
	}
}

void UAVCharacterIKComponent::ResetIKState()
{
	// Fuera de vista: todo a reposo de golpe (no se ve el salto).
	LeftFoot = FFootState();
	RightFoot = FFootState();
	PelvisOffsetZ = 0.f;
	TraceTimeAccumulator = 0.f;
	bHasValidLookAtLocation = false;

	const FTransform LeftHand = IKData.LeftHandTarget;
	const FTransform RightHand = IKData.RightHandTarget;
	const bool bRelevant = IKData.bIKRelevant;
	IKData = FAVIKAnimData();
	IKData.LeftHandTarget = LeftHand;
	IKData.RightHandTarget = RightHand;
	IKData.bIKRelevant = bRelevant;
}

void UAVCharacterIKComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const UAVIKConfig* Cfg = GetEffectiveConfig();

	if (!CachedMesh.IsValid())
	{
		CacheOwnerReferences();
		if (!CachedMesh.IsValid())
		{
			if (bIsRelevant)
			{
				SetRelevant(false, *Cfg);
			}
			return;
		}
	}

	const bool bShouldBeRelevant = ComputeRelevance(*Cfg);
	if (bShouldBeRelevant != bIsRelevant)
	{
		if (bShouldBeRelevant)
		{
			// La malla pudo cambiar mientras estaba inactivo.
			CacheOwnerReferences();
		}
		SetRelevant(bShouldBeRelevant, *Cfg);
	}
	if (!bIsRelevant)
	{
		return;
	}

	const float Dt = FMath::Max(DeltaTime, 0.f);

	bool bInVehicle = false;
	if (const IAVVehicleOccupantInterface* Occupant = CachedOccupant.Get())
	{
		bInVehicle = Occupant->IsInVehicle() || Occupant->GetVehicleState() != EAVCharacterVehicleState::None;
	}

	bool bInRagdoll = false;
	if (const IAVRagdollInterface* Ragdoll = CachedRagdoll.Get())
	{
		const EAVRagdollState State = Ragdoll->GetRagdollState();
		bInRagdoll = State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious
			|| State == EAVRagdollState::Dead || State == EAVRagdollState::Recovering;
	}

	UpdateAim();
	UpdateFeet(Dt, *Cfg, bInVehicle, bInRagdoll);
	UpdateLookAt(Dt, *Cfg, bInRagdoll);
	UpdateHands(Dt, *Cfg, bInRagdoll);
}

void UAVCharacterIKComponent::UpdateAim()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn)
	{
		IKData.AimYaw = 0.f;
		IKData.AimPitch = 0.f;
		return;
	}
	// GetBaseAimRotation usa el pitch replicado en proxies simulados.
	const FRotator Delta = (Pawn->GetBaseAimRotation() - Pawn->GetActorRotation()).GetNormalized();
	IKData.AimYaw = static_cast<float>(Delta.Yaw);
	IKData.AimPitch = static_cast<float>(FMath::Clamp(Delta.Pitch, -90.0, 90.0));
}

float UAVCharacterIKComponent::GetFootCurveWeight(FName CurveName) const
{
	if (CurveName.IsNone())
	{
		return 1.f;
	}
	const USkeletalMeshComponent* Mesh = CachedMesh.Get();
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	return AnimInstance ? FMath::Clamp(AnimInstance->GetCurveValue(CurveName), 0.f, 1.f) : 1.f;
}

void UAVCharacterIKComponent::TraceFoot(const UAVIKConfig& Cfg, FName FootBone, double CapsuleBottomZ, FFootState& Foot) const
{
	const USkeletalMeshComponent* Mesh = CachedMesh.Get();
	const UWorld* World = GetWorld();
	if (!Mesh || !World)
	{
		Foot.bHasHit = false;
		return;
	}

	const FVector FootLocation = Mesh->GetSocketLocation(FootBone);
	const FVector Start(FootLocation.X, FootLocation.Y, CapsuleBottomZ + Cfg.FootTraceUp);
	const FVector End(FootLocation.X, FootLocation.Y, CapsuleBottomZ - Cfg.FootTraceDown);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AVFootIK), Cfg.bTraceComplex, GetOwner());
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Start, End, Cfg.TraceChannel.GetValue(), Params) && Hit.bBlockingHit && !Hit.bStartPenetrating)
	{
		const float RawOffset = static_cast<float>(Hit.ImpactPoint.Z - CapsuleBottomZ);
		Foot.TargetOffsetZ = FMath::Clamp(RawOffset, -Cfg.MaxPelvisOffset, Cfg.FootTraceUp);
		Foot.TargetRotation = AVIKPrivate::FootRotationFromNormal(Hit.ImpactNormal, Cfg.MaxFootTiltDeg);
		Foot.bHasHit = true;
	}
	else
	{
		Foot.TargetOffsetZ = 0.f;
		Foot.TargetRotation = FRotator::ZeroRotator;
		Foot.bHasHit = false;
	}
}

void UAVCharacterIKComponent::UpdateFeet(float DeltaTime, const UAVIKConfig& Cfg, bool bInVehicle, bool bInRagdoll)
{
	const ACharacter* Character = CachedCharacter.Get();
	const UCharacterMovementComponent* CMC = Character ? Character->GetCharacterMovement() : nullptr;
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;

	bool bCanFootIK = bFootIKEnabled && !bInVehicle && !bInRagdoll && CMC && Capsule && bHasLeftFootBone && bHasRightFootBone;
	if (bCanFootIK)
	{
		const double Speed2D = Character->GetVelocity().Size2D();
		bCanFootIK = CMC->IsMovingOnGround() && Speed2D <= static_cast<double>(Cfg.FootIKMaxSpeed);
	}

	if (bCanFootIK)
	{
		TraceTimeAccumulator += DeltaTime;
		const bool bNeverTraced = !LeftFoot.bHasHit && !RightFoot.bHasHit && LeftFoot.Alpha <= 0.f && RightFoot.Alpha <= 0.f;
		if (TraceTimeAccumulator >= Cfg.TraceInterval || bNeverTraced)
		{
			TraceTimeAccumulator = 0.f;
			const double CapsuleBottomZ = Character->GetActorLocation().Z - static_cast<double>(Capsule->GetScaledCapsuleHalfHeight());
			TraceFoot(Cfg, Cfg.LeftFootBone, CapsuleBottomZ, LeftFoot);
			TraceFoot(Cfg, Cfg.RightFootBone, CapsuleBottomZ, RightFoot);
		}
	}
	else
	{
		TraceTimeAccumulator = 0.f;
		LeftFoot.bHasHit = false;
		RightFoot.bHasHit = false;
		LeftFoot.TargetOffsetZ = RightFoot.TargetOffsetZ = 0.f;
		LeftFoot.TargetRotation = RightFoot.TargetRotation = FRotator::ZeroRotator;
	}

	// Pelvis: baja lo necesario para que el pie mas bajo llegue al piso.
	float PelvisTarget = 0.f;
	if (bCanFootIK)
	{
		const float LeftZ = LeftFoot.bHasHit ? LeftFoot.TargetOffsetZ : 0.f;
		const float RightZ = RightFoot.bHasHit ? RightFoot.TargetOffsetZ : 0.f;
		PelvisTarget = FMath::Clamp(FMath::Min3(LeftZ, RightZ, 0.f), -Cfg.MaxPelvisOffset, 0.f);
	}
	PelvisOffsetZ = FMath::FInterpTo(PelvisOffsetZ, PelvisTarget, DeltaTime, Cfg.PelvisInterpSpeed);

	auto UpdateFootState = [&](FFootState& Foot, FName CurveName)
	{
		Foot.CurrentOffsetZ = FMath::FInterpTo(Foot.CurrentOffsetZ, Foot.TargetOffsetZ, DeltaTime, Cfg.FootInterpSpeed);
		Foot.CurrentRotation = FMath::RInterpTo(Foot.CurrentRotation, Foot.TargetRotation, DeltaTime, Cfg.FootInterpSpeed);
		const float AlphaTarget = (bCanFootIK && Foot.bHasHit) ? GetFootCurveWeight(CurveName) : 0.f;
		Foot.Alpha = FMath::FInterpTo(Foot.Alpha, AlphaTarget, DeltaTime, Cfg.FootAlphaInterpSpeed);
	};
	UpdateFootState(LeftFoot, Cfg.LeftFootIKCurveName);
	UpdateFootState(RightFoot, Cfg.RightFootIKCurveName);

	IKData.PelvisOffsetZ = PelvisOffsetZ;
	// Efectores compensados por la pelvis (la pelvis ya bajo todo el cuerpo).
	IKData.LeftFootOffset = FVector(0.0, 0.0, static_cast<double>(LeftFoot.CurrentOffsetZ - PelvisOffsetZ));
	IKData.RightFootOffset = FVector(0.0, 0.0, static_cast<double>(RightFoot.CurrentOffsetZ - PelvisOffsetZ));
	IKData.LeftFootRotation = LeftFoot.CurrentRotation;
	IKData.RightFootRotation = RightFoot.CurrentRotation;
	IKData.LeftFootAlpha = LeftFoot.Alpha;
	IKData.RightFootAlpha = RightFoot.Alpha;
	IKData.bFootIKActive = bCanFootIK;
}

void UAVCharacterIKComponent::UpdateLookAt(float DeltaTime, const UAVIKConfig& Cfg, bool bInRagdoll)
{
	const AActor* Owner = GetOwner();
	const USkeletalMeshComponent* Mesh = CachedMesh.Get();
	if (!Owner || !Mesh)
	{
		return;
	}

	float DesiredAlpha = 0.f;
	FVector DesiredLocation = IKData.LookAtLocation;

	if (bHasLookAtTarget && !bInRagdoll)
	{
		FVector HeadLocation;
		if (bHasHeadBone)
		{
			HeadLocation = Mesh->GetSocketLocation(Cfg.HeadBone);
		}
		else if (const APawn* Pawn = Cast<APawn>(Owner))
		{
			HeadLocation = Pawn->GetPawnViewLocation();
		}
		else
		{
			HeadLocation = Owner->GetActorLocation();
		}

		const FVector ToTarget = LookAtTargetLocation - HeadLocation;
		const double Distance = ToTarget.Size();
		if (Distance > 1.0 && Distance <= static_cast<double>(Cfg.LookAtMaxDistance))
		{
			// Angulos relativos al frente del actor.
			const FRotator ActorRotation = Owner->GetActorRotation();
			const FVector Local = ActorRotation.UnrotateVector(ToTarget);
			const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
			const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(Local.Z, Local.Size2D()));

			const double MaxYaw = static_cast<double>(Cfg.LookAtMaxYaw);
			const double MaxPitch = static_cast<double>(Cfg.LookAtMaxPitch);
			const double FadeAngle = static_cast<double>(FMath::Max(Cfg.LookAtFadeOutAngle, 1.f));

			// Objetivo detras: se desvanece pasando el limite de yaw.
			const double Excess = FMath::Max(FMath::Abs(Yaw) - MaxYaw, 0.0);
			const float AngleFade = static_cast<float>(1.0 - FMath::Clamp(Excess / FadeAngle, 0.0, 1.0));

			const FRotator ClampedLocalRotation(FMath::Clamp(Pitch, -MaxPitch, MaxPitch), FMath::Clamp(Yaw, -MaxYaw, MaxYaw), 0.0);
			const FVector ClampedDirection = ActorRotation.RotateVector(ClampedLocalRotation.Vector());
			DesiredLocation = HeadLocation + ClampedDirection * Distance;
			DesiredAlpha = FMath::Clamp(LookAtRequestedAlpha, 0.f, 1.f) * AngleFade;
		}
	}

	if (DesiredAlpha > 0.f)
	{
		if (!bHasValidLookAtLocation || IKData.LookAtAlpha <= UE_KINDA_SMALL_NUMBER)
		{
			// Primera vez: arrancar en el objetivo (solo se anima el alpha).
			IKData.LookAtLocation = DesiredLocation;
			bHasValidLookAtLocation = true;
		}
		else
		{
			IKData.LookAtLocation = FMath::VInterpTo(IKData.LookAtLocation, DesiredLocation, DeltaTime, Cfg.LookAtInterpSpeed);
		}
	}
	IKData.LookAtAlpha = FMath::FInterpTo(IKData.LookAtAlpha, DesiredAlpha, DeltaTime, Cfg.LookAtInterpSpeed);
	if (IKData.LookAtAlpha <= UE_KINDA_SMALL_NUMBER && DesiredAlpha <= 0.f)
	{
		IKData.LookAtAlpha = 0.f;
		bHasValidLookAtLocation = false;
	}
}

void UAVCharacterIKComponent::UpdateHand(float DeltaTime, const UAVIKConfig& Cfg, const FHandRequest& Request, bool bHasDriverTarget,
	const FTransform& DriverTarget, bool bInRagdoll, FTransform& InOutTarget, float& InOutAlpha) const
{
	float DesiredAlpha = 0.f;
	if (!bInRagdoll)
	{
		if (Request.bActive)
		{
			if (Request.bAttached)
			{
				if (const USceneComponent* Component = Request.Component.Get())
				{
					const FTransform SocketTransform = Component->GetSocketTransform(Request.SocketName, RTS_World);
					InOutTarget = Request.RelativeOffset * SocketTransform;
					DesiredAlpha = Request.Alpha;
				}
			}
			else
			{
				InOutTarget = Request.WorldTarget;
				DesiredAlpha = Request.Alpha;
			}
		}
		else if (bHasDriverTarget)
		{
			InOutTarget = DriverTarget;
			DesiredAlpha = Cfg.DriverHandIKAlpha;
		}
	}
	// El transform sigue al objetivo sin retraso (volante en movimiento); solo se suaviza el peso.
	InOutAlpha = FMath::FInterpTo(InOutAlpha, FMath::Clamp(DesiredAlpha, 0.f, 1.f), DeltaTime, Cfg.HandAlphaInterpSpeed);
	if (DesiredAlpha <= 0.f && InOutAlpha <= UE_KINDA_SMALL_NUMBER)
	{
		InOutAlpha = 0.f;
	}
}

void UAVCharacterIKComponent::UpdateHands(float DeltaTime, const UAVIKConfig& Cfg, bool bInRagdoll)
{
	// Conductor: manos al volante desde el vehiculo.
	bool bHasDriverTargets = false;
	FTransform DriverLeft = FTransform::Identity;
	FTransform DriverRight = FTransform::Identity;
	if (Cfg.bAutoDriverHandIK && !bInRagdoll)
	{
		if (const IAVVehicleOccupantInterface* Occupant = CachedOccupant.Get())
		{
			if (Occupant->GetVehicleState() == EAVCharacterVehicleState::InVehicle)
			{
				if (IAVVehicleInterface* Vehicle = UAVImpactLibrary::FindVehicle(Occupant->GetCurrentVehicle()))
				{
					const int32 DriverSeat = Vehicle->GetDriverSeatIndex();
					if (DriverSeat != INDEX_NONE && DriverSeat == Occupant->GetCurrentSeatIndex())
					{
						bHasDriverTargets = Vehicle->GetDriverHandIKTargets(DriverLeft, DriverRight);
					}
				}
			}
		}
	}

	UpdateHand(DeltaTime, Cfg, LeftHandRequest, bHasDriverTargets, DriverLeft, bInRagdoll, IKData.LeftHandTarget, IKData.LeftHandAlpha);
	UpdateHand(DeltaTime, Cfg, RightHandRequest, bHasDriverTargets, DriverRight, bInRagdoll, IKData.RightHandTarget, IKData.RightHandAlpha);
}

void UAVCharacterIKComponent::SetLookAtTarget(FVector WorldLocation, float Alpha)
{
	bHasLookAtTarget = true;
	LookAtTargetLocation = WorldLocation;
	LookAtRequestedAlpha = FMath::Clamp(Alpha, 0.f, 1.f);
}

void UAVCharacterIKComponent::ClearLookAtTarget()
{
	bHasLookAtTarget = false;
	LookAtRequestedAlpha = 0.f;
}

void UAVCharacterIKComponent::SetHandIKTarget(bool bLeftHand, const FTransform& WorldTarget, float Alpha)
{
	FHandRequest& Request = bLeftHand ? LeftHandRequest : RightHandRequest;
	Request.bActive = true;
	Request.bAttached = false;
	Request.WorldTarget = WorldTarget;
	Request.Component.Reset();
	Request.SocketName = NAME_None;
	Request.RelativeOffset = FTransform::Identity;
	Request.Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
}

void UAVCharacterIKComponent::SetHandIKTargetAttached(bool bLeftHand, USceneComponent* Component, FName SocketName, const FTransform& RelativeOffset, float Alpha)
{
	if (!Component)
	{
		ClearHandIKTarget(bLeftHand);
		return;
	}
	FHandRequest& Request = bLeftHand ? LeftHandRequest : RightHandRequest;
	Request.bActive = true;
	Request.bAttached = true;
	Request.Component = Component;
	Request.SocketName = SocketName;
	Request.RelativeOffset = RelativeOffset;
	Request.Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
}

void UAVCharacterIKComponent::ClearHandIKTarget(bool bLeftHand)
{
	FHandRequest& Request = bLeftHand ? LeftHandRequest : RightHandRequest;
	Request = FHandRequest();
}

void UAVCharacterIKComponent::SetFootIKEnabled(bool bEnabled)
{
	bFootIKEnabled = bEnabled;
}
