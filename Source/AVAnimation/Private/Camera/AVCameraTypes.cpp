// American Vice - tipos de la camara (P11).

#include "Camera/AVCameraTypes.h"

FAVCameraProfile FAVCameraProfile::Blend(const FAVCameraProfile& A, const FAVCameraProfile& B, float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	if (T <= 0.f)
	{
		return A;
	}
	if (T >= 1.f)
	{
		return B;
	}
	const double TD = static_cast<double>(T);

	FAVCameraProfile Out;
	Out.ArmLength = FMath::Lerp(A.ArmLength, B.ArmLength, T);
	Out.ShoulderOffset = FMath::Lerp(A.ShoulderOffset, B.ShoulderOffset, TD);
	Out.PivotOffset = FMath::Lerp(A.PivotOffset, B.PivotOffset, TD);
	Out.FieldOfView = FMath::Lerp(A.FieldOfView, B.FieldOfView, T);
	Out.BlendTime = FMath::Lerp(A.BlendTime, B.BlendTime, T);

	// Lag: 0 = sin lag (infinito). Mezclar el tiempo de respuesta evita lag enorme a mitad de mezcla.
	const float LagTimeA = A.LocationLagSpeed > 0.f ? 1.f / A.LocationLagSpeed : 0.f;
	const float LagTimeB = B.LocationLagSpeed > 0.f ? 1.f / B.LocationLagSpeed : 0.f;
	const float LagTime = FMath::Lerp(LagTimeA, LagTimeB, T);
	Out.LocationLagSpeed = LagTime > UE_KINDA_SMALL_NUMBER ? 1.f / LagTime : 0.f;
	Out.MaxLagDistance = FMath::Lerp(A.MaxLagDistance, B.MaxLagDistance, T);

	Out.PitchMin = FMath::Lerp(A.PitchMin, B.PitchMin, T);
	Out.PitchMax = FMath::Lerp(A.PitchMax, B.PitchMax, T);

	// Booleanos: el destino manda desde la mitad de la mezcla.
	Out.bAutoAlignBehindTarget = T < 0.5f ? A.bAutoAlignBehindTarget : B.bAutoAlignBehindTarget;
	Out.AutoAlignDelay = FMath::Lerp(A.AutoAlignDelay, B.AutoAlignDelay, T);
	Out.AutoAlignSpeed = FMath::Lerp(A.AutoAlignSpeed, B.AutoAlignSpeed, T);
	Out.AutoAlignMinSpeedKmh = FMath::Lerp(A.AutoAlignMinSpeedKmh, B.AutoAlignMinSpeedKmh, T);

	Out.SpeedArmLengthBonus = FMath::Lerp(A.SpeedArmLengthBonus, B.SpeedArmLengthBonus, T);
	Out.SpeedForMaxBonusKmh = FMath::Lerp(A.SpeedForMaxBonusKmh, B.SpeedForMaxBonusKmh, T);
	Out.SpeedFieldOfViewBonus = FMath::Lerp(A.SpeedFieldOfViewBonus, B.SpeedFieldOfViewBonus, T);
	return Out;
}
