// American Vice - P17 Jugador bot: secuencia de pasos.

#include "Bot/AVBotSequence.h"
#include "Bot/AVBotSettings.h"
#include "UObject/Package.h"

FString UAVBotSequence::GetEffectiveName() const
{
	return SequenceName.IsEmpty() ? GetName() : SequenceName;
}

FAVBotTuning UAVBotSequence::GetEffectiveTuning() const
{
	if (bOverrideTuning)
	{
		return Tuning;
	}
	const UAVBotSettings* Settings = UAVBotSettings::Get();
	return Settings ? Settings->DefaultTuning : FAVBotTuning();
}

FAVBotStep& UAVBotSequence::AddStep(EAVBotAction Action, const FString& StepName, float Timeout)
{
	FAVBotStep& Step = Steps.AddDefaulted_GetRef();
	Step.Action = Action;
	Step.Name = StepName;
	Step.Timeout = Timeout;
	return Step;
}

FPrimaryAssetId UAVBotSequence::GetPrimaryAssetId() const
{
	// Tipo AVBotSequence (seccion 7 de la arquitectura).
	return FPrimaryAssetId(FPrimaryAssetType(FName(TEXT("AVBotSequence"))), GetFName());
}

// ------------------------------------------------------------------------------------------------
// Secuencias de ejemplo en codigo
// ------------------------------------------------------------------------------------------------

namespace AVBotSequencePrivate
{
	static UAVBotSequence* NewSequence(UObject* Outer, const TCHAR* Name)
	{
		UObject* SafeOuter = Outer ? Outer : GetTransientPackage();
		UAVBotSequence* Sequence = NewObject<UAVBotSequence>(SafeOuter, NAME_None, RF_Transient);
		Sequence->SequenceName = Name;
		return Sequence;
	}

	static FAVBotConditionSpec Cond(EAVBotCondition Condition, float Value = 0.f, bool bNegate = false)
	{
		FAVBotConditionSpec Spec;
		Spec.Condition = Condition;
		Spec.Value = Value;
		Spec.bNegate = bNegate;
		return Spec;
	}
}

UAVBotSequence* UAVBotSequence::MakeOnFootSmokeSequence(UObject* Outer)
{
	using namespace AVBotSequencePrivate;

	UAVBotSequence* Sequence = NewSequence(Outer, TEXT("OnFootSmoke"));
	Sequence->Description = TEXT("Caminar, mirar, saltar y agacharse por entrada inyectada.");
	Sequence->GlobalTimeout = 60.f;

	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("Esperar suelo"), 5.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsOnFoot));
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsGrounded));
	}
	{
		// Mantiene adelante hasta que el personaje se mueve.
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Move, TEXT("Arrancar a caminar"), 3.f);
		Step.Axis = FVector2D(0.f, 1.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::SpeedAboveKmh, 3.f));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Move, TEXT("Caminar adelante"), 5.f);
		Step.Axis = FVector2D(0.f, 1.f);
		Step.Duration = 1.5f;
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("Detenerse"), 3.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::SpeedBelowKmh, 1.f));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Look, TEXT("Girar camara"), 3.f);
		Step.Axis = FVector2D(90.f, 0.f); // grados/s
		Step.Duration = 1.f;
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Jump, TEXT("Saltar"), 2.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsInAir));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("Aterrizar"), 4.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsGrounded));
	}
	Sequence->AddStep(EAVBotAction::Crouch, TEXT("Agacharse"), 2.f);
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("Pausa agachado"), 2.f);
		Step.Duration = 0.5f;
	}
	Sequence->AddStep(EAVBotAction::Crouch, TEXT("Pararse"), 2.f);
	return Sequence;
}

UAVBotSequence* UAVBotSequence::MakeWalkSequence(UObject* Outer, const TArray<FVector>& Points, float ArriveRadius)
{
	using namespace AVBotSequencePrivate;

	UAVBotSequence* Sequence = NewSequence(Outer, TEXT("Walk"));
	Sequence->Description = TEXT("Caminar por puntos.");
	Sequence->GlobalTimeout = 0.f; // cada paso tiene su timeout

	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::MoveToLocation, FString::Printf(TEXT("Punto %d"), Index + 1), 60.f);
		Step.Location = Points[Index];
		Step.Value = ArriveRadius;
		Step.FailConditions.Add(Cond(EAVBotCondition::IsRagdoll));
	}
	return Sequence;
}

UAVBotSequence* UAVBotSequence::MakeEnterDriveExitSequence(UObject* Outer, const FVector& EntryLocation, const TArray<FVector>& Route, float SpeedKmh)
{
	using namespace AVBotSequencePrivate;

	UAVBotSequence* Sequence = NewSequence(Outer, TEXT("EnterDriveExit"));
	Sequence->Description = TEXT("Caminar al auto, entrar, manejar la ruta, frenar y salir.");

	// Timeout de manejo estimado por largo de ruta (x2 + margen).
	float RouteLengthCm = 0.f;
	FVector Previous = EntryLocation;
	for (const FVector& Point : Route)
	{
		RouteLengthCm += FVector::Dist2D(Previous, Point);
		Previous = Point;
	}
	const float SafeSpeedKmh = FMath::Max(SpeedKmh, 5.f);
	const float DriveSeconds = (RouteLengthCm / 100.f) / (SafeSpeedKmh / 3.6f);
	const float DriveTimeout = DriveSeconds * 2.f + 30.f;
	Sequence->GlobalTimeout = DriveTimeout + 180.f;

	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::MoveToLocation, TEXT("Caminar a la puerta"), 60.f);
		Step.Location = EntryLocation;
		Step.Value = 100.f;
		Step.FailConditions.Add(Cond(EAVBotCondition::IsRagdoll));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Interact, TEXT("Entrar al auto"), 15.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsInVehicle));
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsDriver));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("Acomodarse"), 3.f);
		Step.Duration = 1.f;
	}
	if (Route.Num() > 0)
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::DriveRoute, TEXT("Manejar ruta"), DriveTimeout);
		Step.Route = Route;
		Step.Value = SpeedKmh;
		Step.FailConditions.Add(Cond(EAVBotCondition::VehicleUpsideDown));
		Step.FailConditions.Add(Cond(EAVBotCondition::IsInVehicle, 0.f, true));
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::StopVehicle, TEXT("Frenar"), 20.f);
		Step.FailConditions.Add(Cond(EAVBotCondition::VehicleUpsideDown));
	}
	{
		// ExitVehicle espera a estar a pie.
		Sequence->AddStep(EAVBotAction::ExitVehicle, TEXT("Salir del auto"), 15.f);
	}
	{
		FAVBotStep& Step = Sequence->AddStep(EAVBotAction::Wait, TEXT("A pie y quieto"), 5.f);
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsOnFoot));
		Step.SuccessConditions.Add(Cond(EAVBotCondition::IsGrounded));
	}
	return Sequence;
}
