// American Vice - proxy del AnimInstance de vehiculo (P03, interno).
// Copia en PreUpdate (game thread) las rotaciones procedurales del vehiculo y las aplica en la evaluacion (worker thread).

#pragma once

#include "CoreMinimal.h"
#include "VehicleAnimationInstance.h"
#include "Base/AVVehicleBase.h"

struct FAVVehicleAnimInstanceProxy : public FVehicleAnimationInstanceProxy
{
	FAVVehicleAnimInstanceProxy()
		: FVehicleAnimationInstanceProxy()
	{
	}

	explicit FAVVehicleAnimInstanceProxy(UAnimInstance* InInstance)
		: FVehicleAnimationInstanceProxy(InInstance)
	{
	}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;

protected:
	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override;

private:
	/** Ruedas en espacio local cuando no hay grafo (equivale al nodo Wheel Controller si el padre del hueso no esta rotado). */
	void ApplyWheelOffsetsLocal(FPoseContext& Output) const;

	/** Puertas y volante. */
	void ApplyBoneRotations(FPoseContext& Output) const;

	TArray<FAVVehicleBoneRotation> BoneRotations;
	bool bApplyWheelsWithoutGraph = true;
};
