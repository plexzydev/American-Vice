// American Vice - tipos del modelo de neumaticos (P01).

#include "Tires/AVTireTypes.h"

float FAVPacejkaCurve::Evaluate(float Slip) const
{
	const float BX = B * Slip;
	return D * FMath::Sin(C * FMath::Atan(BX - E * (BX - FMath::Atan(BX))));
}

float FAVPacejkaCurve::FindPeakSlip(float MaxSlip, int32 NumSamples) const
{
	NumSamples = FMath::Max(NumSamples, 8);
	MaxSlip = FMath::Max(MaxSlip, UE_KINDA_SMALL_NUMBER);

	float BestSlip = MaxSlip;
	float BestValue = -UE_BIG_NUMBER;
	for (int32 Index = 1; Index <= NumSamples; ++Index)
	{
		const float X = MaxSlip * static_cast<float>(Index) / static_cast<float>(NumSamples);
		const float Value = Evaluate(X);
		if (Value > BestValue)
		{
			BestValue = Value;
			BestSlip = X;
		}
	}
	return BestSlip;
}

float FAVPacejkaCurve::EvaluateFalloff(float AbsSlip, float PeakSlip, float PeakValue) const
{
	AbsSlip = FMath::Abs(AbsSlip);
	if (AbsSlip <= PeakSlip || PeakValue <= UE_KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}
	return FMath::Clamp(Evaluate(AbsSlip) / PeakValue, 0.f, 1.f);
}
