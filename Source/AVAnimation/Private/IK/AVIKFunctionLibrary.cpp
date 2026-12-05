// American Vice - utilidades de IK para AnimBP y Control Rig (P11).

#include "IK/AVIKFunctionLibrary.h"
#include "IK/AVCharacterIKComponent.h"
#include "GameFramework/Actor.h"

UAVCharacterIKComponent* UAVIKFunctionLibrary::GetCharacterIKComponent(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UAVCharacterIKComponent>() : nullptr;
}

FRotator UAVIKFunctionLibrary::ComputeFootRotationFromNormal(const FVector& GroundNormal, float MaxTiltDeg)
{
	const FVector Normal = GroundNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const double Limit = static_cast<double>(FMath::Max(MaxTiltDeg, 0.f));
	const double Roll = FMath::RadiansToDegrees(FMath::Atan2(Normal.Y, Normal.Z));
	const double Pitch = -FMath::RadiansToDegrees(FMath::Atan2(Normal.X, Normal.Z));
	return FRotator(FMath::Clamp(Pitch, -Limit, Limit), 0.0, FMath::Clamp(Roll, -Limit, Limit));
}

float UAVIKFunctionLibrary::ComputePelvisOffset(float LeftFootOffsetZ, float RightFootOffsetZ, float MaxPelvisOffset)
{
	const float MaxOffset = FMath::Max(MaxPelvisOffset, 0.f);
	return FMath::Clamp(FMath::Min3(LeftFootOffsetZ, RightFootOffsetZ, 0.f), -MaxOffset, 0.f);
}

FVector UAVIKFunctionLibrary::GetWeightedFootOffset(const FAVIKAnimData& Data, bool bLeftFoot)
{
	return bLeftFoot ? Data.LeftFootOffset * static_cast<double>(Data.LeftFootAlpha)
		: Data.RightFootOffset * static_cast<double>(Data.RightFootAlpha);
}

FVector UAVIKFunctionLibrary::GetFootEffectorWorldLocation(const FAVIKAnimData& Data, bool bLeftFoot, const FVector& AnimatedFootWorldLocation)
{
	return AnimatedFootWorldLocation + (bLeftFoot ? Data.LeftFootOffset : Data.RightFootOffset);
}

FTransform UAVIKFunctionLibrary::GetHandTargetInComponentSpace(const FAVIKAnimData& Data, bool bLeftHand, const FTransform& ComponentToWorld)
{
	const FTransform& WorldTarget = bLeftHand ? Data.LeftHandTarget : Data.RightHandTarget;
	return WorldTarget.GetRelativeTransform(ComponentToWorld);
}

FVector UAVIKFunctionLibrary::GetLookAtLocationInComponentSpace(const FAVIKAnimData& Data, const FTransform& ComponentToWorld)
{
	return ComponentToWorld.InverseTransformPosition(Data.LookAtLocation);
}

FVector UAVIKFunctionLibrary::ClampLookDirection(const FVector& LocalDirection, float MaxYawDeg, float MaxPitchDeg)
{
	const FVector Direction = LocalDirection.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(Direction.Z, Direction.Size2D()));
	const double MaxYaw = static_cast<double>(FMath::Max(MaxYawDeg, 0.f));
	const double MaxPitch = static_cast<double>(FMath::Max(MaxPitchDeg, 0.f));
	return FRotator(FMath::Clamp(Pitch, -MaxPitch, MaxPitch), FMath::Clamp(Yaw, -MaxYaw, MaxYaw), 0.0).Vector();
}

FAVIKAnimData UAVIKFunctionLibrary::BlendIKAnimData(const FAVIKAnimData& A, const FAVIKAnimData& B, float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	const double TD = static_cast<double>(T);

	FAVIKAnimData Out;
	Out.LeftFootOffset = FMath::Lerp(A.LeftFootOffset, B.LeftFootOffset, TD);
	Out.RightFootOffset = FMath::Lerp(A.RightFootOffset, B.RightFootOffset, TD);
	Out.LeftFootRotation = FMath::Lerp(A.LeftFootRotation, B.LeftFootRotation, T);
	Out.RightFootRotation = FMath::Lerp(A.RightFootRotation, B.RightFootRotation, T);
	Out.PelvisOffsetZ = FMath::Lerp(A.PelvisOffsetZ, B.PelvisOffsetZ, T);
	Out.LeftFootAlpha = FMath::Lerp(A.LeftFootAlpha, B.LeftFootAlpha, T);
	Out.RightFootAlpha = FMath::Lerp(A.RightFootAlpha, B.RightFootAlpha, T);
	Out.LookAtLocation = FMath::Lerp(A.LookAtLocation, B.LookAtLocation, TD);
	Out.LookAtAlpha = FMath::Lerp(A.LookAtAlpha, B.LookAtAlpha, T);
	Out.LeftHandTarget.Blend(A.LeftHandTarget, B.LeftHandTarget, T);
	Out.RightHandTarget.Blend(A.RightHandTarget, B.RightHandTarget, T);
	Out.LeftHandAlpha = FMath::Lerp(A.LeftHandAlpha, B.LeftHandAlpha, T);
	Out.RightHandAlpha = FMath::Lerp(A.RightHandAlpha, B.RightHandAlpha, T);
	Out.AimYaw = A.AimYaw + FMath::FindDeltaAngleDegrees(A.AimYaw, B.AimYaw) * T;
	Out.AimPitch = FMath::Lerp(A.AimPitch, B.AimPitch, T);
	Out.bFootIKActive = T < 0.5f ? A.bFootIKActive : B.bFootIKActive;
	Out.bIKRelevant = A.bIKRelevant || B.bIKRelevant;
	return Out;
}

FAVIKAnimData UAVIKFunctionLibrary::ScaleIKAlphas(const FAVIKAnimData& Data, float FeetScale, float HandsScale, float LookAtScale)
{
	FAVIKAnimData Out = Data;
	const float Feet = FMath::Clamp(FeetScale, 0.f, 1.f);
	const float Hands = FMath::Clamp(HandsScale, 0.f, 1.f);
	Out.LeftFootAlpha *= Feet;
	Out.RightFootAlpha *= Feet;
	Out.PelvisOffsetZ *= Feet;
	Out.LeftHandAlpha *= Hands;
	Out.RightHandAlpha *= Hands;
	Out.LookAtAlpha *= FMath::Clamp(LookAtScale, 0.f, 1.f);
	return Out;
}
