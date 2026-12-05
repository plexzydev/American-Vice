// American Vice - modelo de neumaticos (P01).

#include "Tires/AVTireModelComponent.h"
#include "Tires/AVTireDefinition.h"
#include "Tires/AVTireSettings.h"
#include "Tires/AVVehicleWheel.h"
#include "AVLog.h"
#include "Environment/AVEnvironmentSubsystem.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "ChaosVehicleWheel.h"
#include "ChaosVehicleManagerAsyncCallback.h"
#include "Curves/RichCurve.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

namespace AVTireModelPrivate
{
	constexpr float KmhToCms = 100000.f / 3600.f;   // 1 km/h = 27.78 cm/s
	constexpr float CmsToKmh = 3600.f / 100000.f;
	constexpr float MaxSlipRatio = 2.f;
	constexpr float MaxDeltaTime = 0.5f;
	constexpr int32 MaxWheels = 64;
	constexpr float MinMaterialFriction = 0.05f;

	// Hysteresis de derrape: sale con este porcentaje del umbral de entrada.
	constexpr float DriftExitAngleFraction = 0.6f;
	constexpr float DriftExitSpeedFraction = 0.8f;

	// Evita reescribir Chaos (cada setter toma el lock de la escena fisica) si el cambio es minimo.
	FORCEINLINE bool NeedsPush(float Last, float New)
	{
		return Last < 0.f || FMath::Abs(New - Last) > FMath::Max(0.005f * FMath::Abs(New), 0.001f);
	}

	bool bWarnedMissingDefinition = false;
}

UAVTireModelComponent::UAVTireModelComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	// Sin replicacion: el estado se deriva localmente de la fisica (ya replicada por Chaos/P04).
	SetIsReplicatedByDefault(false);
}

const UAVTireDefinition* UAVTireModelComponent::GetTireDefinition() const
{
	return Definition.Get();
}

void UAVTireModelComponent::InitializeTires(UChaosWheeledVehicleMovementComponent* InMovement, const UAVTireDefinition* InDefinition)
{
	if (Movement && Movement != InMovement)
	{
		RemoveTickPrerequisiteComponent(Movement);
	}
	Movement = InMovement;

	const UAVTireDefinition* Resolved = InDefinition;
	if (!Resolved)
	{
		const UAVTireSettings* Settings = UAVTireSettings::Get();
		if (Settings && !Settings->DefaultTireDefinition.IsNull())
		{
			Resolved = Settings->DefaultTireDefinition.LoadSynchronous();
		}
	}
	if (!Resolved)
	{
		if (!AVTireModelPrivate::bWarnedMissingDefinition)
		{
			AVTireModelPrivate::bWarnedMissingDefinition = true;
			UE_LOG(LogAVTires, Warning, TEXT("%s: sin UAVTireDefinition (vehiculo ni UAVTireSettings::DefaultTireDefinition); se usan defaults de codigo."),
				*GetNameSafe(GetOwner()));
		}
		Resolved = GetDefault<UAVTireDefinition>();
	}

	// Solo lectura: el const_cast es para poder guardarla en un UPROPERTY (referencia para GC).
	Definition = const_cast<UAVTireDefinition*>(Resolved);
	bInitialized = true;

	WheelRuntime.Reset();
	WheelStates.Reset();
	WheelDefinitions.Reset();
	DriftAngleDeg = 0.f;
	bDrifting = false;
	bAnyWheelSkidding = false;
	NumWheelsInContact = 0;

	if (Movement)
	{
		// Leer el estado de ruedas ya actualizado por el movimiento en este frame.
		AddTickPrerequisiteComponent(Movement);
		if (IsPhysicsReady())
		{
			RebuildWheelCache();
		}
	}

	CurrentTickInterval = -1.f;
	SetComponentTickEnabled(Movement != nullptr);

	UE_LOG(LogAVTires, Verbose, TEXT("%s: InitializeTires (definicion %s, ruedas %d)."),
		*GetNameSafe(GetOwner()), *GetNameSafe(Definition), WheelStates.Num());
}

void UAVTireModelComponent::AutoInitialize()
{
	AActor* Owner = GetOwner();
	UChaosWheeledVehicleMovementComponent* Found = Owner ? Owner->FindComponentByClass<UChaosWheeledVehicleMovementComponent>() : nullptr;
	if (!Found)
	{
		UE_LOG(LogAVTires, Warning, TEXT("%s: UAVTireModelComponent sin UChaosWheeledVehicleMovementComponent; tick desactivado."), *GetNameSafe(Owner));
		bInitialized = true;
		SetComponentTickEnabled(false);
		return;
	}
	InitializeTires(Found, nullptr);
}

void UAVTireModelComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Movement)
	{
		RemoveTickPrerequisiteComponent(Movement);
	}
	WheelRuntime.Reset();
	WheelStates.Reset();
	WheelDefinitions.Reset();
	Super::EndPlay(EndPlayReason);
}

bool UAVTireModelComponent::IsPhysicsReady() const
{
	if (!Movement)
	{
		return false;
	}
	UChaosWheeledVehicleMovementComponent* Mov = Movement.Get();
	return Mov->PhysicsVehicleOutput().IsValid() && Mov->GetNumWheels() > 0 && Mov->Wheels.Num() == Mov->GetNumWheels();
}

bool UAVTireModelComponent::NeedsWheelCacheRebuild() const
{
	const int32 NumChaosWheels = Movement->GetNumWheels();
	if (NumChaosWheels != WheelRuntime.Num())
	{
		return true;
	}
	// Chaos recrea los objetos de rueda al recrear la fisica: los multiplicadores vuelven al valor base.
	for (int32 Index = 0; Index < NumChaosWheels; ++Index)
	{
		if (WheelRuntime[Index].WheelObject.Get() != Movement->Wheels[Index])
		{
			return true;
		}
	}
	return false;
}

void UAVTireModelComponent::RebuildWheelCache()
{
	UChaosWheeledVehicleMovementComponent* Mov = Movement.Get();
	const int32 Num = FMath::Min(Mov->GetNumWheels(), AVTireModelPrivate::MaxWheels);

	WheelRuntime.SetNum(Num);
	WheelStates.SetNum(Num);
	WheelDefinitions.SetNum(Num);

	const int32 OldScaleCount = WheelGripScales.Num();
	if (OldScaleCount < Num)
	{
		WheelGripScales.SetNum(Num);
		for (int32 Index = OldScaleCount; Index < Num; ++Index)
		{
			WheelGripScales[Index] = 1.f;
		}
	}

	const EVehicleDifferential Differential = Mov->DifferentialSetup.DifferentialType;

	for (int32 Index = 0; Index < Num; ++Index)
	{
		UChaosVehicleWheel* Wheel = Mov->Wheels.IsValidIndex(Index) ? Mov->Wheels[Index].Get() : nullptr;

		const UAVTireDefinition* WheelDef = Definition.Get();
		if (const UAVVehicleWheel* AVWheel = Cast<UAVVehicleWheel>(Wheel))
		{
			if (AVWheel->TireDefinitionOverride)
			{
				WheelDef = AVWheel->TireDefinitionOverride;
			}
		}
		WheelDefinitions[Index] = const_cast<UAVTireDefinition*>(WheelDef);

		FAVTireWheelRuntime& R = WheelRuntime[Index];
		R = FAVTireWheelRuntime();
		R.WheelObject = Wheel;

		if (Wheel)
		{
			R.bFront = Wheel->AxleType == EAxleType::Front || (Wheel->AxleType == EAxleType::Undefined && Wheel->bAffectedBySteering);
			if (Wheel->AxleType != EAxleType::Undefined)
			{
				// Igual que Chaos: con eje definido la traccion la decide el diferencial.
				R.bDriven = Differential == EVehicleDifferential::AllWheelDrive
					|| (R.bFront && Differential == EVehicleDifferential::FrontWheelDrive)
					|| (!R.bFront && Differential == EVehicleDifferential::RearWheelDrive);
			}
			else
			{
				R.bDriven = Wheel->bAffectedByEngine;
			}
			R.bHandbrake = Wheel->bAffectedByHandbrake;
			const FRichCurve* Graph = Wheel->LateralSlipGraph.GetRichCurveConst();
			R.bHasSlipGraph = Graph && Graph->GetNumKeys() > 0;
			R.LateralStiffnessRatio = WheelDef ? WheelDef->CorneringStiffness / FMath::Max(Wheel->CorneringStiffness, 1.f) : 1.f;
		}
		else
		{
			R.bFront = Index < Num / 2;
			R.bDriven = !R.bFront;
			R.bHandbrake = !R.bFront;
		}

		if (WheelDef)
		{
			R.LongPeakSlip = FMath::Max(WheelDef->Longitudinal.FindPeakSlip(1.5f), 0.01f);
			R.LongPeakValue = FMath::Max(WheelDef->Longitudinal.Evaluate(R.LongPeakSlip), UE_KINDA_SMALL_NUMBER);
			R.LatPeakSlip = FMath::Max(WheelDef->Lateral.FindPeakSlip(UE_HALF_PI), 0.01f);
			R.LatPeakValue = FMath::Max(WheelDef->Lateral.Evaluate(R.LatPeakSlip), UE_KINDA_SMALL_NUMBER);
		}

		FAVTireWheelState& State = WheelStates[Index];
		State = FAVTireWheelState();
		State.WheelIndex = Index;
	}

	UE_LOG(LogAVTires, Verbose, TEXT("%s: cache de %d ruedas reconstruida."), *GetNameSafe(GetOwner()), Num);
}

bool UAVTireModelComponent::ShouldApplyPhysics() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}
	if (Owner->HasAuthority())
	{
		return true;
	}
	const APawn* Pawn = Cast<APawn>(Owner);
	if (Pawn && Pawn->IsLocallyControlled())
	{
		return true;
	}
	const UAVTireSettings* Settings = UAVTireSettings::Get();
	return Settings && Settings->bApplyGripOnSimulatedProxies;
}

float UAVTireModelComponent::GetSurfaceWetness()
{
	UAVEnvironmentSubsystem* Env = EnvironmentSubsystem.Get();
	if (!Env)
	{
		Env = UAVEnvironmentSubsystem::Get(this);
		EnvironmentSubsystem = Env;
	}
	return Env ? FMath::Clamp(Env->GetSurfaceWetness(), 0.f, 1.f) : 0.f;
}

void UAVTireModelComponent::SetWheelGripScale(int32 WheelIndex, float Scale)
{
	if (WheelIndex < 0 || WheelIndex >= AVTireModelPrivate::MaxWheels)
	{
		UE_LOG(LogAVTires, Warning, TEXT("%s: SetWheelGripScale con indice invalido %d."), *GetNameSafe(GetOwner()), WheelIndex);
		return;
	}
	const int32 OldCount = WheelGripScales.Num();
	if (WheelIndex >= OldCount)
	{
		WheelGripScales.SetNum(WheelIndex + 1);
		for (int32 Index = OldCount; Index < WheelGripScales.Num(); ++Index)
		{
			WheelGripScales[Index] = 1.f;
		}
	}
	WheelGripScales[WheelIndex] = FMath::Clamp(Scale, 0.f, 4.f);
}

float UAVTireModelComponent::GetWheelGripScale(int32 WheelIndex) const
{
	return WheelGripScales.IsValidIndex(WheelIndex) ? WheelGripScales[WheelIndex] : 1.f;
}

FAVTireWheelState UAVTireModelComponent::GetTireState(int32 WheelIndex) const
{
	return WheelStates.IsValidIndex(WheelIndex) ? WheelStates[WheelIndex] : FAVTireWheelState();
}

float UAVTireModelComponent::GetMaxSlipRatio(bool bDrivenWheelsOnly) const
{
	float MaxSlip = 0.f;
	const int32 Num = FMath::Min(WheelStates.Num(), WheelRuntime.Num());
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const FAVTireWheelState& State = WheelStates[Index];
		if (!State.bInContact || (bDrivenWheelsOnly && !WheelRuntime[Index].bDriven))
		{
			continue;
		}
		MaxSlip = FMath::Max(MaxSlip, FMath::Abs(State.SlipRatio));
	}
	return MaxSlip;
}

void UAVTireModelComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bInitialized && bAutoInitialize)
	{
		AutoInitialize();
	}
	if (!Movement || !Definition)
	{
		return;
	}
	if (!IsPhysicsReady())
	{
		// La fisica del vehiculo aun no existe (o se esta recreando).
		bAnyWheelSkidding = false;
		bDrifting = false;
		DriftAngleDeg = 0.f;
		NumWheelsInContact = 0;
		return;
	}
	if (NeedsWheelCacheRebuild())
	{
		RebuildWheelCache();
	}

	UChaosWheeledVehicleMovementComponent* Mov = Movement.Get();
	const UAVTireSettings* Settings = UAVTireSettings::Get();
	const TUniquePtr<FPhysicsVehicleOutput>& PhysOutput = Mov->PhysicsVehicleOutput();
	const float DT = FMath::Clamp(DeltaTime, 0.f, AVTireModelPrivate::MaxDeltaTime);

	bApplyingPhysics = ShouldApplyPhysics();

	// --- Estado del cuerpo ---
	UPrimitiveComponent* Body = Mov->UpdatedPrimitive;
	const AActor* Owner = GetOwner();
	const FTransform BodyTransform = Body ? Body->GetComponentTransform() : (Owner ? Owner->GetActorTransform() : FTransform::Identity);
	const FVector WorldVelocity = (Body && Body->IsSimulatingPhysics()) ? Body->GetPhysicsLinearVelocity() : (Owner ? Owner->GetVelocity() : FVector::ZeroVector);
	const FVector LocalVelocity = BodyTransform.InverseTransformVectorNoScale(WorldVelocity);
	const float PlanarSpeed = static_cast<float>(FVector2D(LocalVelocity.X, LocalVelocity.Y).Size());
	const float SpeedKmh = PlanarSpeed * AVTireModelPrivate::CmsToKmh;

	UpdateDrift(LocalVelocity, SpeedKmh);

	const float Wetness = GetSurfaceWetness();
	const bool bHandbrakeInput = Mov->GetHandbrakeInput();
	const int32 Num = WheelRuntime.Num();

	// Carga media de las ruedas apoyadas (sensibilidad a la carga relativa, sin depender de unidades).
	float LoadSum = 0.f;
	int32 LoadCount = 0;
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const FWheelStatus& Status = Mov->GetWheelState(Index);
		if (Status.bInContact)
		{
			LoadSum += FMath::Max(Status.SpringForce, 0.f);
			++LoadCount;
		}
	}
	const float AverageLoad = LoadCount > 0 ? LoadSum / static_cast<float>(LoadCount) : 0.f;

	bool bSkiddingAny = false;
	int32 InContact = 0;
	float RollingSum = 0.f;

	for (int32 Index = 0; Index < Num; ++Index)
	{
		FAVTireWheelRuntime& R = WheelRuntime[Index];
		FAVTireWheelState& State = WheelStates[Index];
		const UAVTireDefinition* Def = WheelDefinitions[Index] ? WheelDefinitions[Index].Get() : Definition.Get();
		const FWheelStatus& Status = Mov->GetWheelState(Index);

		State.WheelIndex = Index;
		State.bInContact = Status.bInContact;
		State.NormalLoad = FMath::Max(Status.SpringForce, 0.f);

		// --- Superficie (resuelta solo cuando cambia el material) ---
		UPhysicalMaterial* Material = Status.PhysMaterial.Get();
		if (Material != R.CachedMaterial.Get())
		{
			R.CachedMaterial = Material;
			R.CachedSurface = Settings ? Settings->ResolveSurfaceType(Material) : EAVSurfaceType::Default;
			R.CachedMaterialFriction = Material ? Material->Friction : 0.f;
		}
		State.Surface = Status.bInContact ? R.CachedSurface : EAVSurfaceType::Default;
		const FAVSurfaceGrip& Surface = Def->GetSurfaceGrip(State.Surface);

		// --- Slip ratio y angulo de deriva ---
		const float MinRefSpeed = Def->MinSlipReferenceSpeedKmh * AVTireModelPrivate::KmhToCms;
		float SlipRatio = 0.f;
		float GroundSpeedAbs = PlanarSpeed;
		if (PhysOutput.IsValid() && PhysOutput->Wheels.IsValidIndex(Index))
		{
			const FWheelsOutput& WheelOut = PhysOutput->Wheels[Index];
			const float WheelSurfaceSpeed = WheelOut.AngularVelocity * WheelOut.WheelRadius;
			const float GroundSpeed = WheelSurfaceSpeed - WheelOut.SlipMagnitude;
			GroundSpeedAbs = FMath::Abs(GroundSpeed);
			SlipRatio = WheelOut.SlipMagnitude / FMath::Max(GroundSpeedAbs, MinRefSpeed);
		}
		SlipRatio = Status.bInContact ? FMath::Clamp(SlipRatio, -AVTireModelPrivate::MaxSlipRatio, AVTireModelPrivate::MaxSlipRatio) : 0.f;
		const float SlipAngleRad = Status.bInContact ? FMath::Abs(Status.SlipAngle) : 0.f;
		State.SlipRatio = SlipRatio;
		State.SlipAngleDeg = FMath::RadiansToDegrees(SlipAngleRad);

		// A baja velocidad el angulo de deriva es ruido: se desvanece su efecto.
		const float LowSpeedFade = FMath::Clamp(GroundSpeedAbs / FMath::Max(MinRefSpeed, 1.f), 0.f, 1.f);
		const float NormLong = FMath::Abs(SlipRatio) / R.LongPeakSlip;
		const float NormLat = SlipAngleRad * LowSpeedFade / R.LatPeakSlip;
		const float CombinedSlip = FMath::Sqrt(NormLong * NormLong + NormLat * NormLat);

		// --- Caida pasado el pico (Pacejka). Con grafo lateral, Chaos ya aplica la curva lateral. ---
		const float LongFalloff = Def->Longitudinal.EvaluateFalloff(SlipRatio, R.LongPeakSlip, R.LongPeakValue);
		const float LatFalloff = R.bHasSlipGraph ? 1.f : Def->Lateral.EvaluateFalloff(SlipAngleRad * LowSpeedFade, R.LatPeakSlip, R.LatPeakValue);
		const float CurveGrip = FMath::Min(LongFalloff, LatFalloff);

		// --- Perdida progresiva con histeresis (deslizar cuesta grip; recuperarlo lleva tiempo) ---
		if (Status.bInContact && CombinedSlip > 1.f)
		{
			const float LossRate = Def->GripLossRate * FMath::Clamp(CombinedSlip - 1.f, 0.1f, 3.f);
			R.DynamicGrip = FMath::FInterpConstantTo(R.DynamicGrip, Def->MinSlidingGrip, DT, LossRate);
		}
		else
		{
			R.DynamicGrip = FMath::FInterpConstantTo(R.DynamicGrip, 1.f, DT, Def->GripRecoveryRate);
		}

		// --- Carga ---
		float LoadFactor = 1.f;
		if (Status.bInContact && AverageLoad > UE_KINDA_SMALL_NUMBER)
		{
			LoadFactor = FMath::Clamp(1.f - Def->LoadSensitivity * (State.NormalLoad / AverageLoad - 1.f), 0.6f, 1.3f);
		}

		const float WetFactor = FMath::Lerp(1.f, Surface.WetGripMultiplier, Wetness);
		const float AxleScale = R.bFront ? Def->FrontGripScale : Def->RearGripScale;
		const float ExternalScale = WheelGripScales.IsValidIndex(Index) ? WheelGripScales[Index] : 1.f;

		State.GripFactor = WetFactor * LoadFactor * AxleScale * ExternalScale * R.DynamicGrip * CurveGrip;

		float LateralScale = 1.f;
		if (!R.bFront)
		{
			if (R.bHandbrake && bHandbrakeInput)
			{
				LateralScale *= Def->HandbrakeRearLateralScale;
			}
			if (bDrifting)
			{
				LateralScale *= Def->DriftLateralGripScale;
			}
		}

		State.LongitudinalGrip = State.GripFactor * Surface.LongitudinalGrip;
		State.LateralGrip = State.GripFactor * Surface.LateralGrip * LateralScale;

		// --- Derrape visual (humo/marcas) ---
		State.bSkidding = Status.bInContact && SpeedKmh >= Def->SkidMinSpeedKmh && CombinedSlip > Def->SkidSlipThreshold;
		bSkiddingAny |= State.bSkidding;

		if (Status.bInContact)
		{
			++InContact;
			RollingSum += Surface.RollingResistance;
		}

		// --- Aplicar a Chaos ---
		if (bApplyingPhysics)
		{
			// Chaos multiplica por la friccion del material fisico: se compensa para que mande SurfaceGrip.
			float MaterialCompensation = 1.f;
			if (Def->bNormalizePhysicalMaterialFriction && Status.bInContact && R.CachedMaterial.IsValid())
			{
				MaterialCompensation = Def->ReferenceSurfaceFriction / FMath::Max(R.CachedMaterialFriction, AVTireModelPrivate::MinMaterialFriction);
			}

			float Friction = 0.f;
			float SlipGraphMultiplier = 1.f;
			if (R.bHasSlipGraph)
			{
				// Tope del circulo de friccion = longitudinal; fuerza lateral = grafo * multiplicador.
				Friction = Def->FrictionForceMultiplier * State.LongitudinalGrip * MaterialCompensation;
				SlipGraphMultiplier = R.LateralStiffnessRatio * State.LateralGrip;
			}
			else
			{
				// Sin grafo, Chaos ignora el multiplicador lateral: solo queda limitar el circulo de friccion.
				Friction = Def->FrictionForceMultiplier * FMath::Min(State.LongitudinalGrip, State.LateralGrip) * MaterialCompensation;
			}
			PushToChaos(Index, Friction, SlipGraphMultiplier);
		}
	}

	NumWheelsInContact = InContact;
	bAnyWheelSkidding = bSkiddingAny;

	if (bApplyingPhysics && Body && Body->IsSimulatingPhysics())
	{
		if (Settings && Settings->bEnableDriftAssist)
		{
			ApplyDriftAssist(Body, BodyTransform);
		}
		if (Settings && Settings->bEnableRollingResistance && Num > 0 && InContact > 0)
		{
			ApplyRollingResistance(Body, WorldVelocity, RollingSum / static_cast<float>(Num));
		}
	}

	UpdateTickInterval(SpeedKmh);
}

void UAVTireModelComponent::PushToChaos(int32 WheelIndex, float Friction, float SlipGraphMultiplier)
{
	FAVTireWheelRuntime& R = WheelRuntime[WheelIndex];
	UChaosWheeledVehicleMovementComponent* Mov = Movement.Get();

	Friction = FMath::Max(Friction, 0.f);
	SlipGraphMultiplier = FMath::Max(SlipGraphMultiplier, 0.f);

	if (AVTireModelPrivate::NeedsPush(R.LastPushedFriction, Friction))
	{
		Mov->SetWheelFrictionMultiplier(WheelIndex, Friction);
		R.LastPushedFriction = Friction;
	}
	if (R.bHasSlipGraph && AVTireModelPrivate::NeedsPush(R.LastPushedSlipGraph, SlipGraphMultiplier))
	{
		Mov->SetWheelSlipGraphMultiplier(WheelIndex, SlipGraphMultiplier);
		R.LastPushedSlipGraph = SlipGraphMultiplier;
	}
}

void UAVTireModelComponent::UpdateDrift(const FVector& LocalVelocity, float SpeedKmh)
{
	const UAVTireDefinition* Def = Definition.Get();

	float NewAngle = 0.f;
	if (SpeedKmh >= Def->DriftMinSpeedKmh * AVTireModelPrivate::DriftExitSpeedFraction)
	{
		NewAngle = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X)));
		// Marcha atras pura: no es derrape.
		if (FMath::Abs(NewAngle) > 135.f)
		{
			NewAngle = 0.f;
		}
	}
	DriftAngleDeg = NewAngle;

	const int32 Num = WheelRuntime.Num();
	int32 Grounded = 0;
	for (int32 Index = 0; Index < Num; ++Index)
	{
		if (Movement->GetWheelState(Index).bInContact)
		{
			++Grounded;
		}
	}
	const bool bGrounded = Grounded >= FMath::Max(2, Num / 2);
	const float AbsAngle = FMath::Abs(DriftAngleDeg);

	if (bDrifting)
	{
		bDrifting = bGrounded
			&& AbsAngle >= Def->DriftAngleThresholdDeg * AVTireModelPrivate::DriftExitAngleFraction
			&& SpeedKmh >= Def->DriftMinSpeedKmh * AVTireModelPrivate::DriftExitSpeedFraction;
	}
	else
	{
		bDrifting = bGrounded && AbsAngle >= Def->DriftAngleThresholdDeg && SpeedKmh >= Def->DriftMinSpeedKmh;
	}
}

void UAVTireModelComponent::ApplyDriftAssist(UPrimitiveComponent* Body, const FTransform& BodyTransform)
{
	const UAVTireDefinition* Def = Definition.Get();
	if (!bDrifting || Def->DriftAssist <= 0.f)
	{
		return;
	}
	FBodyInstance* BodyInstance = Body->GetBodyInstance();
	if (!BodyInstance)
	{
		return;
	}

	const FVector Up = BodyTransform.GetUnitAxis(EAxis::Z);
	// Guinada + = la nariz gira a la derecha (hacia +Y local).
	const float YawRate = static_cast<float>(FVector::DotProduct(Body->GetPhysicsAngularVelocityInRadians(), Up));
	const float AngleSign = FMath::Sign(DriftAngleDeg);

	float YawAccel = 0.f;

	// Pasado el angulo maximo: llevar la nariz hacia la velocidad.
	const float ExcessDeg = FMath::Abs(DriftAngleDeg) - Def->DriftAssistMaxAngleDeg;
	if (ExcessDeg > 0.f)
	{
		YawAccel += AngleSign * FMath::DegreesToRadians(ExcessDeg) * Def->DriftAssistAngleStiffness;
	}

	// Amortiguar solo la guinada que abre el angulo (la nariz alejandose de la velocidad).
	if (YawRate * AngleSign < 0.f)
	{
		YawAccel -= YawRate * Def->DriftAssistYawDamping;
	}

	YawAccel *= Def->DriftAssist;
	const float MaxAccel = FMath::DegreesToRadians(Def->DriftAssistMaxYawAccelDeg);
	YawAccel = FMath::Clamp(YawAccel, -MaxAccel, MaxAccel);

	if (!FMath::IsNearlyZero(YawAccel))
	{
		// bAccelChange = true: aceleracion angular, independiente de la inercia del vehiculo.
		BodyInstance->AddTorqueInRadians(Up * YawAccel, true, true);
	}
}

void UAVTireModelComponent::ApplyRollingResistance(UPrimitiveComponent* Body, const FVector& WorldVelocity, float RollingCoefficient)
{
	if (RollingCoefficient <= 0.f)
	{
		return;
	}
	const UWorld* World = GetWorld();
	FBodyInstance* BodyInstance = Body->GetBodyInstance();
	if (!World || !BodyInstance)
	{
		return;
	}

	const FVector PlanarVelocity(WorldVelocity.X, WorldVelocity.Y, 0.f);
	const float Speed = static_cast<float>(PlanarVelocity.Size());
	if (Speed < 10.f)
	{
		return;
	}

	// Desaceleracion = coef * g, suavizada bajo 1 m/s para no oscilar al detenerse.
	const float Decel = RollingCoefficient * FMath::Abs(World->GetGravityZ()) * FMath::Clamp(Speed / 100.f, 0.f, 1.f);
	BodyInstance->AddForce(-PlanarVelocity / Speed * Decel, true, true);
}

void UAVTireModelComponent::UpdateTickInterval(float SpeedKmh)
{
	const UAVTireSettings* Settings = UAVTireSettings::Get();
	if (!Settings)
	{
		return;
	}

	float Desired = Settings->ActiveTickInterval;
	if (!bApplyingPhysics)
	{
		Desired = Settings->SimulatedProxyTickInterval;
	}
	else if (SpeedKmh < Settings->IdleSpeedKmh && !bAnyWheelSkidding && Movement && FMath::Abs(Movement->GetThrottleInput()) < 0.01f)
	{
		Desired = Settings->IdleTickInterval;
	}

	if (!FMath::IsNearlyEqual(Desired, CurrentTickInterval))
	{
		SetComponentTickInterval(Desired);
		CurrentTickInterval = Desired;
	}
}
