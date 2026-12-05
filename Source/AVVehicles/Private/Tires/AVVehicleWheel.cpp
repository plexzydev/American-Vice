// American Vice - ruedas Chaos con neumatico AV (P01).

#include "Tires/AVVehicleWheel.h"
#include "Tires/AVTireDefinition.h"
#include "Tires/AVTireTypes.h"
#include "Curves/CurveFloat.h"
#include "UObject/UnrealType.h"

UAVVehicleWheel::UAVVehicleWheel(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Defaults sin asset (misma fuente que UAVTireDefinition).
	FrictionForceMultiplier = AVTireDefaults::FrictionForceMultiplier;
	CorneringStiffness = AVTireDefaults::CorneringStiffness;
	SideSlipModifier = AVTireDefaults::SideSlipModifier;
	SlipThreshold = AVTireDefaults::SlipThreshold;
	SkidThreshold = AVTireDefaults::SkidThreshold;

	// Grafo lateral desde la curva por defecto: habilita SetWheelSlipGraphMultiplier en Chaos.
	UAVTireDefinition::BuildLateralSlipGraph(FAVPacejkaCurve::MakeDefaultLateral(), CorneringStiffness,
		AVTireDefaults::LateralSlipGraphMaxAngleDeg, LateralSlipGraph);
}

void UAVVehicleWheel::ApplyTireDefinition(const UAVTireDefinition* Definition)
{
	if (Definition)
	{
		Definition->ApplyToChaosWheel(this, bAutoGenerateLateralSlipGraph);
		return;
	}

	FrictionForceMultiplier = AVTireDefaults::FrictionForceMultiplier;
	CorneringStiffness = AVTireDefaults::CorneringStiffness;
	SideSlipModifier = AVTireDefaults::SideSlipModifier;
	SlipThreshold = AVTireDefaults::SlipThreshold;
	SkidThreshold = AVTireDefaults::SkidThreshold;
	if (bAutoGenerateLateralSlipGraph)
	{
		UAVTireDefinition::BuildLateralSlipGraph(FAVPacejkaCurve::MakeDefaultLateral(), CorneringStiffness,
			AVTireDefaults::LateralSlipGraphMaxAngleDeg, LateralSlipGraph);
	}
}

void UAVVehicleWheel::RefreshFromTireDefinition()
{
	Modify();
	ApplyTireDefinition(TireDefinitionOverride);
}

bool UAVVehicleWheel::IsFrontAxleWheel() const
{
	return AxleType == EAxleType::Front || (AxleType == EAxleType::Undefined && bAffectedBySteering);
}

#if WITH_EDITOR
void UAVVehicleWheel::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	const FName PropertyName = PropertyChangedEvent.GetPropertyName();

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UAVVehicleWheel, TireDefinitionOverride)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UAVVehicleWheel, bSyncChaosParamsFromDefinition))
	{
		if (bSyncChaosParamsFromDefinition && TireDefinitionOverride)
		{
			ApplyTireDefinition(TireDefinitionOverride);
		}
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAVVehicleWheel, bAutoGenerateLateralSlipGraph)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UChaosVehicleWheel, CorneringStiffness))
	{
		if (bAutoGenerateLateralSlipGraph)
		{
			const FAVPacejkaCurve Curve = TireDefinitionOverride ? TireDefinitionOverride->Lateral : FAVPacejkaCurve::MakeDefaultLateral();
			const float MaxDeg = TireDefinitionOverride ? TireDefinitionOverride->LateralSlipGraphMaxAngleDeg : AVTireDefaults::LateralSlipGraphMaxAngleDeg;
			UAVTireDefinition::BuildLateralSlipGraph(Curve, CorneringStiffness, MaxDeg, LateralSlipGraph);
		}
	}

	// El Super incrementa el tag de setup de Chaos (reconstruye vehiculos en PIE).
	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif

UAVVehicleWheelFront::UAVVehicleWheelFront(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AxleType = EAxleType::Front;
	bAffectedBySteering = true;
	MaxSteerAngle = 40.f;
	bAffectedByBrake = true;
	bAffectedByHandbrake = false;
	bAffectedByEngine = false;
}

UAVVehicleWheelRear::UAVVehicleWheelRear(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AxleType = EAxleType::Rear;
	bAffectedBySteering = false;
	MaxSteerAngle = 0.f;
	bAffectedByBrake = true;
	bAffectedByHandbrake = true;
	bAffectedByEngine = true;
}
