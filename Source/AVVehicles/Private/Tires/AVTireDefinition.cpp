// American Vice - definicion de neumatico (P01).

#include "Tires/AVTireDefinition.h"
#include "ChaosVehicleWheel.h"
#include "Curves/CurveFloat.h"
#include "Curves/RichCurve.h"

UAVTireDefinition::UAVTireDefinition()
{
	Longitudinal = FAVPacejkaCurve::MakeDefaultLongitudinal();
	Lateral = FAVPacejkaCurve::MakeDefaultLateral();
	SurfaceGrip = MakeDefaultSurfaceGrip();
}

TMap<EAVSurfaceType, FAVSurfaceGrip> UAVTireDefinition::MakeDefaultSurfaceGrip()
{
	// Long, Lat, Rodadura, Mojado
	TMap<EAVSurfaceType, FAVSurfaceGrip> Map;
	Map.Add(EAVSurfaceType::Default,  FAVSurfaceGrip(1.00f, 1.00f, 0.000f, 0.75f));
	Map.Add(EAVSurfaceType::Asphalt,  FAVSurfaceGrip(1.00f, 1.00f, 0.000f, 0.70f));
	Map.Add(EAVSurfaceType::Concrete, FAVSurfaceGrip(0.95f, 0.95f, 0.000f, 0.72f));
	Map.Add(EAVSurfaceType::Dirt,     FAVSurfaceGrip(0.72f, 0.65f, 0.015f, 0.80f));
	Map.Add(EAVSurfaceType::Gravel,   FAVSurfaceGrip(0.68f, 0.60f, 0.020f, 0.90f));
	Map.Add(EAVSurfaceType::Grass,    FAVSurfaceGrip(0.62f, 0.55f, 0.030f, 0.75f));
	Map.Add(EAVSurfaceType::Sand,     FAVSurfaceGrip(0.55f, 0.50f, 0.060f, 1.00f));
	Map.Add(EAVSurfaceType::Mud,      FAVSurfaceGrip(0.45f, 0.40f, 0.050f, 0.90f));
	Map.Add(EAVSurfaceType::Ice,      FAVSurfaceGrip(0.15f, 0.12f, 0.000f, 0.90f));
	Map.Add(EAVSurfaceType::Metal,    FAVSurfaceGrip(0.80f, 0.78f, 0.000f, 0.60f));
	Map.Add(EAVSurfaceType::Wood,     FAVSurfaceGrip(0.85f, 0.82f, 0.005f, 0.65f));
	return Map;
}

const FAVSurfaceGrip& UAVTireDefinition::GetSurfaceGrip(EAVSurfaceType Surface) const
{
	if (const FAVSurfaceGrip* Found = SurfaceGrip.Find(Surface))
	{
		return *Found;
	}
	if (const FAVSurfaceGrip* Fallback = SurfaceGrip.Find(EAVSurfaceType::Default))
	{
		return *Fallback;
	}
	static const FAVSurfaceGrip NeutralGrip;
	return NeutralGrip;
}

void UAVTireDefinition::ApplyToChaosWheel(UChaosVehicleWheel* Wheel, bool bGenerateLateralSlipGraph) const
{
	if (!Wheel)
	{
		return;
	}

	Wheel->FrictionForceMultiplier = FrictionForceMultiplier;
	Wheel->CorneringStiffness = CorneringStiffness;
	Wheel->SideSlipModifier = SideSlipModifier;
	Wheel->SlipThreshold = SlipThreshold;
	Wheel->SkidThreshold = SkidThreshold;

	if (bGenerateLateralSlipGraph)
	{
		BuildLateralSlipGraph(Lateral, CorneringStiffness, LateralSlipGraphMaxAngleDeg, Wheel->LateralSlipGraph);
	}
}

void UAVTireDefinition::BuildLateralSlipGraph(const FAVPacejkaCurve& Curve, float InCorneringStiffness, float MaxAngleDeg, FRuntimeFloatCurve& OutGraph)
{
	// Sin curva externa: GetRichCurve devuelve EditorCurveData.
	OutGraph.ExternalCurve = nullptr;
	FRichCurve* Rich = OutGraph.GetRichCurve();
	if (!Rich)
	{
		return;
	}

	Rich->Reset();

	// Chaos: fuerza = Graph(grados) * 10000 * LateralSlipGraphMultiplier.
	// Sin grafo: fuerza = angulo(rad) * CorneringStiffness * 10000. Pendiente de Pacejka en 0 = B*C*D,
	// por eso Scale = CorneringStiffness / (B*C) iguala la pendiente inicial (con D = 1).
	const float BC = FMath::Max(Curve.B * Curve.C, 0.01f);
	const float Scale = FMath::Max(InCorneringStiffness, 1.f) / BC;
	const float MaxDeg = FMath::Clamp(MaxAngleDeg, 10.f, 90.f);
	const int32 NumKeys = FMath::Max(AVTireDefaults::LateralSlipGraphNumKeys, 2);

	for (int32 Index = 0; Index < NumKeys; ++Index)
	{
		const float Deg = MaxDeg * static_cast<float>(Index) / static_cast<float>(NumKeys - 1);
		const float Value = FMath::Max(Scale * Curve.Evaluate(FMath::DegreesToRadians(Deg)), 0.f);
		const FKeyHandle Handle = Rich->AddKey(Deg, Value);
		Rich->SetKeyInterpMode(Handle, RCIM_Linear);
	}
}
