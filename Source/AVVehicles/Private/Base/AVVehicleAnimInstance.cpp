// American Vice - AnimInstance de vehiculo con puertas/volante procedurales (P03).

#include "Base/AVVehicleAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Base/AVVehicleAnimInstanceProxy.h"
#include "Base/AVVehicleBase.h"
#include "BoneContainer.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "GameFramework/Actor.h"

UAVVehicleAnimInstance::UAVVehicleAnimInstance(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UAVVehicleAnimInstance::NativeInitializeAnimation()
{
	// UVehicleAnimationInstance::NativeInitializeAnimation es privada: replicamos su logica y ademas
	// inicializamos nuestro proxy (el del padre queda sin usar).
	UAnimInstance::NativeInitializeAnimation();

	if (AActor* OwnerActor = GetOwningActor())
	{
		if (UChaosWheeledVehicleMovementComponent* WheeledMovement = OwnerActor->FindComponentByClass<UChaosWheeledVehicleMovementComponent>())
		{
			SetWheeledVehicleComponent(WheeledMovement);
			GetProxyOnGameThread<FAVVehicleAnimInstanceProxy>().SetWheeledVehicleComponent(WheeledMovement);
		}
	}
}

FAnimInstanceProxy* UAVVehicleAnimInstance::CreateAnimInstanceProxy()
{
	return new FAVVehicleAnimInstanceProxy(this);
}

void UAVVehicleAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete InProxy;
}

// ---------------------------------------------------------------------------------------------------
// Proxy

void FAVVehicleAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FVehicleAnimationInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

	BoneRotations.Reset();

	const UAVVehicleAnimInstance* AVInstance = Cast<UAVVehicleAnimInstance>(InAnimInstance);
	if (!AVInstance)
	{
		return;
	}

	bApplyWheelsWithoutGraph = AVInstance->bApplyWheelOffsetsWithoutGraph;

	if (const AAVVehicleBase* Vehicle = Cast<AAVVehicleBase>(InAnimInstance->GetOwningActor()))
	{
		Vehicle->GetProceduralBoneRotations(BoneRotations, AVInstance->bApplyProceduralDoors, AVInstance->bApplyProceduralSteeringWheel);
	}
}

bool FAVVehicleAnimInstanceProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	const bool bIsMainGraph = (InRootNode == GetRootNode());

	if (InRootNode != nullptr)
	{
		EvaluateAnimationNode_WithRoot(Output, InRootNode);
	}
	else
	{
		Output.ResetToRefPose();
		if (bApplyWheelsWithoutGraph)
		{
			ApplyWheelOffsetsLocal(Output);
		}
	}

	if (bIsMainGraph)
	{
		ApplyBoneRotations(Output);
	}
	return true;
}

namespace AVVehicleAnimPrivate
{
	/** Indice compacto de un hueso por nombre (sin logs si no existe). */
	FCompactPoseBoneIndex FindCompactIndex(const FCompactPose& Pose, FName BoneName)
	{
		if (BoneName.IsNone())
		{
			return FCompactPoseBoneIndex(INDEX_NONE);
		}
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(BoneName);
		if (MeshIndex == INDEX_NONE)
		{
			return FCompactPoseBoneIndex(INDEX_NONE);
		}
		return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	}
}

void FAVVehicleAnimInstanceProxy::ApplyWheelOffsetsLocal(FPoseContext& Output) const
{
	const TArray<FWheelAnimationData>& WheelData = GetWheelAnimData();
	for (const FWheelAnimationData& Wheel : WheelData)
	{
		const FCompactPoseBoneIndex PoseIndex = AVVehicleAnimPrivate::FindCompactIndex(Output.Pose, Wheel.BoneName);
		if (!Output.Pose.IsValidIndex(PoseIndex))
		{
			continue;
		}
		FTransform& BoneTM = Output.Pose[PoseIndex];
		BoneTM.SetRotation(FQuat(Wheel.RotOffset) * BoneTM.GetRotation());
		BoneTM.AddToTranslation(Wheel.LocOffset);
	}
}

void FAVVehicleAnimInstanceProxy::ApplyBoneRotations(FPoseContext& Output) const
{
	for (const FAVVehicleBoneRotation& BoneRot : BoneRotations)
	{
		const FCompactPoseBoneIndex PoseIndex = AVVehicleAnimPrivate::FindCompactIndex(Output.Pose, BoneRot.BoneName);
		if (!Output.Pose.IsValidIndex(PoseIndex))
		{
			continue;
		}
		FTransform& BoneTM = Output.Pose[PoseIndex];
		BoneTM.SetRotation((BoneTM.GetRotation() * BoneRot.LocalRotation).GetNormalized());
	}
}
