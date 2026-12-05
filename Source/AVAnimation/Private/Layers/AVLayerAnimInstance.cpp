// American Vice - base de las Linked Anim Layers (P11).

#include "Layers/AVLayerAnimInstance.h"
#include "Layers/AVAnimLayerConfig.h"
#include "IK/AVCharacterIKComponent.h"
#include "IK/AVIKFunctionLibrary.h"
#include "Locomotion/AVCharacterAnimInstance.h"
#include "Character/AVCharacter.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

UAVLayerAnimInstance::UAVLayerAnimInstance(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

const UAVAnimLayerConfig* UAVLayerAnimInstance::GetEffectiveLayerConfig() const
{
	return UAVAnimLayerConfig::Resolve(LayerConfig);
}

void UAVLayerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	const UAVAnimLayerConfig* Cfg = GetEffectiveLayerConfig();
	UpperBodyRootBone = Cfg->UpperBodyRootBone;
	bSearchedIKComponent = false;
	CachedIKComponent.Reset();

	// Solo en juego (no en el preview del editor sin mundo de juego) se cargan aditivas.
	if (GetOwningActor())
	{
		RequestAdditiveLoad();
	}
}

void UAVLayerAnimInstance::NativeUninitializeAnimation()
{
	if (AdditivesLoadHandle.IsValid())
	{
		AdditivesLoadHandle->CancelHandle();
		AdditivesLoadHandle.Reset();
	}
	Super::NativeUninitializeAnimation();
}

void UAVLayerAnimInstance::RequestAdditiveLoad()
{
	const UAVAnimLayerConfig* Cfg = GetEffectiveLayerConfig();

	// Lo que ya esta en memoria se usa directo.
	LoadedBreathingAdditive = Cfg->BreathingAdditive.Get();
	LoadedFatigueAdditive = Cfg->FatigueAdditive.Get();
	LoadedWoundedAdditive = Cfg->WoundedAdditive.Get();

	TArray<FSoftObjectPath, TInlineAllocator<3>> Pending;
	if (!LoadedBreathingAdditive && !Cfg->BreathingAdditive.IsNull())
	{
		Pending.Add(Cfg->BreathingAdditive.ToSoftObjectPath());
	}
	if (!LoadedFatigueAdditive && !Cfg->FatigueAdditive.IsNull())
	{
		Pending.Add(Cfg->FatigueAdditive.ToSoftObjectPath());
	}
	if (!LoadedWoundedAdditive && !Cfg->WoundedAdditive.IsNull())
	{
		Pending.Add(Cfg->WoundedAdditive.ToSoftObjectPath());
	}
	if (Pending.Num() == 0)
	{
		return;
	}

	if (Cfg->bLoadAdditivesAsync && UAssetManager::IsInitialized())
	{
		FStreamableAsyncLoadParams Params;
		Params.TargetsToStream.Append(Pending.GetData(), Pending.Num());
		Params.OnComplete = FStreamableDelegateWithHandle::CreateWeakLambda(this, [this](TSharedPtr<FStreamableHandle>)
		{
			OnAdditivesLoaded();
		});
		AdditivesLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Params), FString(TEXT("AVLayerAdditives")));
	}
	else
	{
		LoadedBreathingAdditive = Cfg->BreathingAdditive.LoadSynchronous();
		LoadedFatigueAdditive = Cfg->FatigueAdditive.LoadSynchronous();
		LoadedWoundedAdditive = Cfg->WoundedAdditive.LoadSynchronous();
	}
}

void UAVLayerAnimInstance::OnAdditivesLoaded()
{
	const UAVAnimLayerConfig* Cfg = GetEffectiveLayerConfig();
	LoadedBreathingAdditive = Cfg->BreathingAdditive.Get();
	LoadedFatigueAdditive = Cfg->FatigueAdditive.Get();
	LoadedWoundedAdditive = Cfg->WoundedAdditive.Get();
	AdditivesLoadHandle.Reset();
}

UAnimSequence* UAVLayerAnimInstance::GetBreathingAdditive() const
{
	return LoadedBreathingAdditive;
}

UAnimSequence* UAVLayerAnimInstance::GetFatigueAdditive() const
{
	return LoadedFatigueAdditive;
}

UAnimSequence* UAVLayerAnimInstance::GetWoundedAdditive() const
{
	return LoadedWoundedAdditive;
}

void UAVLayerAnimInstance::SetFatigue(float NewFatigue)
{
	Fatigue = FMath::Clamp(NewFatigue, 0.f, 1.f);
}

void UAVLayerAnimInstance::CopyLocomotionFromOwnerFallback()
{
	// Sin UAVCharacterAnimInstance principal: datos minimos derivados del dueno.
	AActor* Owner = GetOwningActor();
	if (!Owner)
	{
		return;
	}

	LocomotionData.Velocity = Owner->GetVelocity();
	LocomotionData.Speed2D = static_cast<float>(LocomotionData.Velocity.Size2D());
	LocomotionData.bIsMoving = LocomotionData.Speed2D > 3.f;
	LocomotionData.VerticalSpeed = static_cast<float>(LocomotionData.Velocity.Z);

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		if (const UCharacterMovementComponent* CMC = Character->GetCharacterMovement())
		{
			LocomotionData.bIsInAir = CMC->IsFalling();
			LocomotionData.Acceleration = CMC->GetCurrentAcceleration();
			LocomotionData.bHasAcceleration = !LocomotionData.Acceleration.IsNearlyZero();
		}
		LocomotionData.bIsCrouching = Character->IsCrouched();
	}

	if (const AAVCharacter* AVCharacter = Cast<AAVCharacter>(Owner))
	{
		LocomotionData.bIsSprinting = AVCharacter->IsSprinting();
		LocomotionData.bIsAiming = AVCharacter->IsAiming();
		LocomotionData.Gait = AVCharacter->GetGait();
		LocomotionData.Stance = AVCharacter->GetStance();
		LocomotionData.WoundedAmount = AVCharacter->GetWoundedAmount();
	}

	if (const IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Owner))
	{
		LocomotionData.VehicleState = Occupant->GetVehicleState();
		LocomotionData.bIsInVehicle = Occupant->IsInVehicle();
	}

	if (const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Owner))
	{
		LocomotionData.RagdollState = Ragdoll->GetRagdollState();
		LocomotionData.RagdollBlendWeight = Ragdoll->GetPhysicsBlendWeight();
	}
}

void UAVLayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// ---- Game thread: solo copias ----
	USkeletalMeshComponent* Mesh = GetOwningComponent();
	UAnimInstance* MainInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const UAVCharacterAnimInstance* MainAV = (MainInstance && MainInstance != this) ? Cast<UAVCharacterAnimInstance>(MainInstance) : nullptr;

	if (MainAV)
	{
		LocomotionData = MainAV->GetLocomotionData();
		bHasMainInstanceData = true;
	}
	else
	{
		bHasMainInstanceData = false;
		CopyLocomotionFromOwnerFallback();
	}

	if (!bSearchedIKComponent)
	{
		bSearchedIKComponent = true;
		CachedIKComponent = UAVIKFunctionLibrary::GetCharacterIKComponent(GetOwningActor());
	}
	if (const UAVCharacterIKComponent* IK = CachedIKComponent.Get())
	{
		IKData = IK->GetIKAnimData();
	}
	else
	{
		IKData = FAVIKAnimData();
	}

	MeshComponentTransform = Mesh ? Mesh->GetComponentTransform() : FTransform::Identity;

	const EAVRagdollState RagdollState = LocomotionData.RagdollState;
	bOwnerInRagdoll = RagdollState == EAVRagdollState::Falling || RagdollState == EAVRagdollState::Unconscious
		|| RagdollState == EAVRagdollState::Dead;
}

void UAVLayerAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	const UAVAnimLayerConfig* Cfg = GetEffectiveLayerConfig();
	const float Dt = FMath::Max(DeltaSeconds, 0.f);

	// ---- Objetivos de IK en espacio de componente ----
	LeftHandTargetCS = UAVIKFunctionLibrary::GetHandTargetInComponentSpace(IKData, true, MeshComponentTransform);
	RightHandTargetCS = UAVIKFunctionLibrary::GetHandTargetInComponentSpace(IKData, false, MeshComponentTransform);
	LookAtLocationCS = UAVIKFunctionLibrary::GetLookAtLocationInComponentSpace(IKData, MeshComponentTransform);

	const bool bInVehicle = LocomotionData.bIsInVehicle;
	const bool bLayersAllowed = !bOwnerInRagdoll;

	// ---- Cuerpo superior: separado al apuntar (apuntar mientras corre) ----
	const float UpperTarget = (bLayersAllowed && !bInVehicle && LocomotionData.bIsAiming) ? Cfg->AimUpperBodyWeight : 0.f;
	UpperBodyBlendWeight = FMath::FInterpTo(UpperBodyBlendWeight, UpperTarget, Dt, Cfg->UpperBodyBlendSpeed);
	if (UpperTarget <= 0.f && UpperBodyBlendWeight < UE_KINDA_SMALL_NUMBER)
	{
		UpperBodyBlendWeight = 0.f;
	}

	// ---- Cansancio: sube con sprint (y opcionalmente trote), baja en reposo ----
	float FatigueRate = 0.f;
	if (!bInVehicle && LocomotionData.bIsMoving && !LocomotionData.bIsInAir)
	{
		if (LocomotionData.bIsSprinting || LocomotionData.Gait == EAVGait::Sprint)
		{
			FatigueRate = Cfg->FatigueBuildUpRate;
		}
		else if (LocomotionData.Gait == EAVGait::Jog)
		{
			FatigueRate = Cfg->FatigueBuildUpRate * Cfg->JogFatigueScale;
		}
	}
	if (FatigueRate > 0.f)
	{
		Fatigue = FMath::Clamp(Fatigue + FatigueRate * Dt, 0.f, 1.f);
	}
	else
	{
		Fatigue = FMath::Clamp(Fatigue - Cfg->FatigueRecoverRate * Dt, 0.f, 1.f);
	}

	// ---- Aditivas ----
	const float MoveRatio = FMath::Clamp(LocomotionData.Speed2D / FMath::Max(Cfg->BreathingFullSpeed, 1.f), 0.f, 1.f);
	const float BreathingTarget = bLayersAllowed
		? FMath::Clamp(FMath::Lerp(Cfg->IdleBreathingAlpha, Cfg->MovingBreathingAlpha, MoveRatio) + Fatigue * Cfg->FatigueBreathingBoost, 0.f, 1.f)
		: 0.f;
	const float FatigueTarget = bLayersAllowed ? Fatigue : 0.f;

	const float Threshold = FMath::Clamp(Cfg->WoundedAlphaThreshold, 0.f, 0.99f);
	const float WoundedTarget = bLayersAllowed
		? FMath::Clamp((LocomotionData.WoundedAmount - Threshold) / (1.f - Threshold), 0.f, 1.f)
		: 0.f;

	BreathingAlpha = FMath::FInterpTo(BreathingAlpha, BreathingTarget, Dt, Cfg->AdditiveAlphaInterpSpeed);
	FatigueAlpha = FMath::FInterpTo(FatigueAlpha, FatigueTarget, Dt, Cfg->AdditiveAlphaInterpSpeed);
	WoundedAlpha = FMath::FInterpTo(WoundedAlpha, WoundedTarget, Dt, Cfg->AdditiveAlphaInterpSpeed);
}
