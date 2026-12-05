// American Vice - P17 Jugador bot: ejecucion de secuencias por inyeccion de Enhanced Input.

#include "Bot/AVBotRunnerSubsystem.h"
#include "Bot/AVBotSequence.h"
#include "Bot/AVBotSettings.h"

#include "AVLog.h"
#include "AVImpactLibrary.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Character/AVCharacter.h"
#include "Base/AVVehicleBase.h"

#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputModifiers.h"
#include "InputTriggers.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "UObject/Package.h"

namespace AVBotPrivate
{
	// cm/s -> km/h
	static constexpr float CmPerSecToKmh = 0.036f;

	static FString ActionName(EAVBotAction Action)
	{
		if (const UEnum* Enum = StaticEnum<EAVBotAction>())
		{
			return Enum->GetNameStringByValue(static_cast<int64>(Action));
		}
		return FString::FromInt(static_cast<int32>(Action));
	}

	static FString InputName(EAVInputAction Action)
	{
		if (const UEnum* Enum = StaticEnum<EAVInputAction>())
		{
			return Enum->GetNameStringByValue(static_cast<int64>(Action));
		}
		return FString::FromInt(static_cast<int32>(Action));
	}

	/** Telemetria del vehiculo con respaldo si la implementacion devuelve el default (sin ruedas). */
	struct FVehicleReading
	{
		float SpeedKmh = 0.f;
		float ForwardSpeedKmh = 0.f;
		bool bInAir = false;
		bool bUpsideDown = false;
		bool bGrounded = true;
	};

	static FVehicleReading ReadVehicle(AActor* VehicleActor, IAVVehicleInterface* Vehicle)
	{
		FVehicleReading Out;
		if (!VehicleActor || !Vehicle)
		{
			return Out;
		}

		const FAVVehicleTelemetry Telemetry = Vehicle->GetTelemetry();
		if (Telemetry.NumWheels > 0)
		{
			Out.SpeedKmh = Telemetry.SpeedKmh;
			Out.ForwardSpeedKmh = Telemetry.ForwardSpeedKmh;
			Out.bInAir = Telemetry.bIsInAir;
			Out.bUpsideDown = Telemetry.bIsUpsideDown;
			Out.bGrounded = Telemetry.NumWheelsOnGround > 0 && !Telemetry.bIsInAir;
		}
		else
		{
			// Respaldo: velocidad del actor y orientacion.
			const FVector Velocity = VehicleActor->GetVelocity();
			Out.SpeedKmh = Velocity.Size() * CmPerSecToKmh;
			Out.ForwardSpeedKmh = FVector::DotProduct(Velocity, VehicleActor->GetActorForwardVector()) * CmPerSecToKmh;
			Out.bUpsideDown = VehicleActor->GetActorUpVector().Z < 0.f;
			Out.bInAir = false;
			Out.bGrounded = true;
		}
		return Out;
	}
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

UAVBotRunnerSubsystem* UAVBotRunnerSubsystem::Get(const UObject* WorldContextObject)
{
	if (!GEngine || !WorldContextObject)
	{
		return nullptr;
	}
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
}

bool UAVBotRunnerSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Solo mundos de juego (PIE y standalone); nunca editor ni previews.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UAVBotRunnerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UAVBotRunnerSubsystem::Deinitialize()
{
	if (bRunning)
	{
		FinishRun(false, TEXT("El mundo se cerro durante la corrida."));
	}
	Super::Deinitialize();
}

bool UAVBotRunnerSubsystem::IsTickable() const
{
	return bRunning;
}

TStatId UAVBotRunnerSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAVBotRunnerSubsystem, STATGROUP_Tickables);
}

// ------------------------------------------------------------------------------------------------
// API publica
// ------------------------------------------------------------------------------------------------

bool UAVBotRunnerSubsystem::StartSequence(UAVBotSequence* Sequence, APlayerController* PlayerController)
{
	const UAVBotSettings* Settings = UAVBotSettings::Get();

	auto FailStart = [this](const FString& SeqName, const FString& Reason)
	{
		FAVBotRunResult Failed;
		Failed.SequenceName = SeqName;
		Failed.bFinished = true;
		Failed.bSuccess = false;
		Failed.FailureReason = Reason;
		LastResult = Failed;
		UE_LOG(LogAVBot, Error, TEXT("[Bot] No se pudo iniciar '%s': %s"), *SeqName, *Reason);
		return false;
	};

	if (!Sequence)
	{
		return FailStart(TEXT("<null>"), TEXT("Secuencia nula."));
	}

	const FString SeqName = Sequence->GetEffectiveName();

	if (Sequence->Steps.Num() == 0)
	{
		return FailStart(SeqName, TEXT("La secuencia no tiene pasos."));
	}
	if (Settings && Sequence->Steps.Num() > Settings->MaxStepsPerSequence)
	{
		return FailStart(SeqName, FString::Printf(TEXT("Demasiados pasos (%d > MaxStepsPerSequence %d)."), Sequence->Steps.Num(), Settings->MaxStepsPerSequence));
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return FailStart(SeqName, TEXT("Sin mundo."));
	}

	// Jugador local: el bot actua como el usuario de ESTA maquina.
	if (!PlayerController)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* Candidate = It->Get();
			if (Candidate && Candidate->IsLocalController() && Candidate->GetLocalPlayer())
			{
				PlayerController = Candidate;
				break;
			}
		}
	}
	if (!PlayerController || !PlayerController->IsLocalController() || !PlayerController->GetLocalPlayer())
	{
		return FailStart(SeqName, TEXT("No hay PlayerController local (en servidor dedicado no hay jugador local)."));
	}
	if (!ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
	{
		return FailStart(SeqName, TEXT("El jugador local no tiene UEnhancedInputLocalPlayerSubsystem."));
	}

	// Mapa esperado (informativo).
	if (!Sequence->Map.IsNull())
	{
		const FString Expected = Sequence->Map.GetLongPackageName();
		const FString Current = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
		if (!Expected.Equals(Current, ESearchCase::IgnoreCase))
		{
			const FString Msg = FString::Printf(TEXT("Mapa actual '%s' distinto del esperado '%s'."), *Current, *Expected);
			if (Settings && Settings->bFailOnMapMismatch)
			{
				return FailStart(SeqName, Msg);
			}
			UE_LOG(LogAVBot, Warning, TEXT("[Bot] %s: %s"), *SeqName, *Msg);
		}
	}

	if (bRunning)
	{
		UE_LOG(LogAVBot, Warning, TEXT("[Bot] Se interrumpe '%s' para iniciar '%s'."), *CurrentResult.SequenceName, *SeqName);
		StopSequence(true);
	}

	// Estado nuevo
	ActiveSequence = Sequence;
	PlayerControllerWeak = PlayerController;
	TrackedCharacter.Reset();
	PinnedInputConfigs.Reset();
	InjectedActions.Reset();
	StepInputs.Reset();
	HeldInputs.Reset();
	WarnedMissingActions.Reset();

	Tuning = Sequence->GetEffectiveTuning();
	LookDegPerUnit = Tuning.LookDegreesPerUnit;
	if (FMath::Abs(LookDegPerUnit.X) < UE_KINDA_SMALL_NUMBER) { LookDegPerUnit.X = 1.f; }
	if (FMath::Abs(LookDegPerUnit.Y) < UE_KINDA_SMALL_NUMBER) { LookDegPerUnit.Y = 1.f; }
	LastInjectedLook = FVector2D::ZeroVector;
	PrevInjectedLook = FVector2D::ZeroVector;
	bHasLookSample = false;

	CurrentResult = FAVBotRunResult();
	CurrentResult.SequenceName = SeqName;
	bAnyStepFailed = false;
	FirstFailureMessage.Reset();
	RunElapsed = 0.f;
	StepElapsed = 0.f;
	CurrentStepIndex = 0;
	bPendingStepStart = true;
	bRunning = true;

	RefreshTrackedActors();

	UE_LOG(LogAVBot, Log, TEXT("[Bot] Inicia '%s' (%d pasos) con %s."), *SeqName, Sequence->Steps.Num(), *PlayerController->GetName());
	return true;
}

void UAVBotRunnerSubsystem::StopSequence(bool bMarkFailed)
{
	if (!bRunning)
	{
		return;
	}

	// Registrar el paso en curso como interrumpido.
	if (!bPendingStepStart)
	{
		if (const FAVBotStep* Step = GetCurrentStep())
		{
			FAVBotStepResult StepResult;
			StepResult.StepIndex = CurrentStepIndex;
			StepResult.StepName = Step->Name;
			StepResult.bSuccess = !bMarkFailed;
			StepResult.DurationSeconds = StepElapsed;
			StepResult.Message = TEXT("Interrumpido por StopSequence.");
			CurrentResult.Steps.Add(StepResult);
		}
	}

	if (bMarkFailed)
	{
		FinishRun(false, TEXT("Detenida por StopSequence."));
	}
	else
	{
		FinishRun(!bAnyStepFailed, bAnyStepFailed ? FirstFailureMessage : FString());
	}
}

bool UAVBotRunnerSubsystem::IsRunning() const
{
	return bRunning;
}

FAVBotRunResult UAVBotRunnerSubsystem::GetCurrentResult() const
{
	if (!bRunning)
	{
		return LastResult;
	}
	FAVBotRunResult Partial = CurrentResult;
	Partial.bFinished = false;
	Partial.bSuccess = false;
	Partial.TotalSeconds = RunElapsed;
	return Partial;
}

FAVBotRunResult UAVBotRunnerSubsystem::GetLastResult() const
{
	return LastResult;
}

// ------------------------------------------------------------------------------------------------
// Tick y pasos
// ------------------------------------------------------------------------------------------------

void UAVBotRunnerSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bRunning)
	{
		return;
	}

	APlayerController* PC = PlayerControllerWeak.Get();
	if (!PC || !PC->GetLocalPlayer() || !ActiveSequence)
	{
		FinishRun(false, TEXT("Se perdio el PlayerController local o la secuencia."));
		return;
	}

	RunElapsed += DeltaTime;
	RefreshTrackedActors();
	UpdateLookCalibration();

	if (ActiveSequence->GlobalTimeout > 0.f && RunElapsed >= ActiveSequence->GlobalTimeout)
	{
		if (!bPendingStepStart && GetCurrentStep())
		{
			EndStep(false, TEXT("GlobalTimeout de la secuencia."));
			if (!bRunning)
			{
				return;
			}
		}
		FinishRun(false, FString::Printf(TEXT("GlobalTimeout (%.1f s) vencido."), ActiveSequence->GlobalTimeout));
		return;
	}

	// El paso siguiente arranca un tick despues del anterior: asi una accion Bool soltada se procesa
	// como Completed antes de volver a pulsarse (Started).
	if (bPendingStepStart)
	{
		BeginStep(CurrentStepIndex);
		if (!bRunning)
		{
			return;
		}
	}

	TickStep(DeltaTime);
}

const FAVBotStep* UAVBotRunnerSubsystem::GetCurrentStep() const
{
	if (ActiveSequence && ActiveSequence->Steps.IsValidIndex(CurrentStepIndex))
	{
		return &ActiveSequence->Steps[CurrentStepIndex];
	}
	return nullptr;
}

void UAVBotRunnerSubsystem::BeginStep(int32 StepIndex)
{
	bPendingStepStart = false;
	CurrentStepIndex = StepIndex;
	StepElapsed = 0.f;
	bActionComplete = false;
	bPulseActive = false;
	bPulseDone = false;
	PulseElapsed = 0.f;
	PulseFrames = 0;
	RouteIndex = 0;
	SmoothedSteer = 0.f;
	StuckTimer = 0.f;
	StepNote.Reset();

	const FAVBotStep* Step = GetCurrentStep();
	if (!Step)
	{
		FinishRun(!bAnyStepFailed, bAnyStepFailed ? FirstFailureMessage : FString());
		return;
	}

	if (Step->bReleaseHeldInputs)
	{
		ReleaseHeldInputs();
	}

	const UAVBotSettings* Settings = UAVBotSettings::Get();
	if (!Settings || Settings->bLogEachStep)
	{
		UE_LOG(LogAVBot, Log, TEXT("[Bot] %s: paso %d '%s' (%s)"), *CurrentResult.SequenceName, StepIndex, *Step->Name, *AVBotPrivate::ActionName(Step->Action));
	}

	// Acciones instantaneas al empezar.
	if (Step->Action == EAVBotAction::ConsoleCommand)
	{
		if (APlayerController* PC = PlayerControllerWeak.Get())
		{
			if (!Step->Command.IsEmpty())
			{
				const FString Output = PC->ConsoleCommand(Step->Command, true);
				StepNote = FString::Printf(TEXT("Comando '%s' ejecutado."), *Step->Command);
				if (!Output.IsEmpty())
				{
					UE_LOG(LogAVBot, Verbose, TEXT("[Bot] Salida de '%s': %s"), *Step->Command, *Output);
				}
			}
		}
		bActionComplete = true;
	}
}

void UAVBotRunnerSubsystem::TickStep(float DeltaTime)
{
	const FAVBotStep* StepPtr = GetCurrentStep();
	if (!StepPtr)
	{
		FinishRun(!bAnyStepFailed, bAnyStepFailed ? FirstFailureMessage : FString());
		return;
	}
	// Referencia (sin copia por frame): tras EndStep siempre se retorna, asi que no se usa con el indice avanzado.
	const FAVBotStep& Step = *StepPtr;

	StepElapsed += DeltaTime;

	// 1) Accion (inyeccion de entrada)
	FString ActionError;
	if (!UpdateAction(Step, DeltaTime, ActionError))
	{
		EndStep(false, ActionError);
		return;
	}

	// 2) Condiciones de falla
	for (const FAVBotConditionSpec& Fail : Step.FailConditions)
	{
		if (EvaluateCondition(Fail))
		{
			const UEnum* Enum = StaticEnum<EAVBotCondition>();
			const FString CondName = Enum ? Enum->GetNameStringByValue(static_cast<int64>(Fail.Condition)) : TEXT("?");
			EndStep(false, FString::Printf(TEXT("Condicion de falla %s%s verdadera."), Fail.bNegate ? TEXT("!") : TEXT(""), *CondName));
			return;
		}
	}

	// 3) Exito
	bool bSuccess = false;
	if (Step.SuccessConditions.Num() > 0)
	{
		bSuccess = true;
		for (const FAVBotConditionSpec& Cond : Step.SuccessConditions)
		{
			if (!EvaluateCondition(Cond))
			{
				bSuccess = false;
				break;
			}
		}
		// Una pulsacion no se corta a la mitad: se espera a soltarla.
		if (bSuccess && bPulseActive)
		{
			bSuccess = false;
		}
	}
	else
	{
		bSuccess = bActionComplete;
	}

	if (bSuccess)
	{
		EndStep(true, StepNote.IsEmpty() ? TEXT("OK") : StepNote);
		return;
	}

	// 4) Timeout. Sin condiciones de exito, el timeout nunca corta una accion temporizada antes de su Duration.
	float EffectiveTimeout = Step.Timeout;
	if (EffectiveTimeout > 0.f && Step.SuccessConditions.Num() == 0 && Step.Duration > 0.f)
	{
		EffectiveTimeout = FMath::Max(EffectiveTimeout, Step.Duration + 1.f);
	}
	if (EffectiveTimeout > 0.f && StepElapsed >= EffectiveTimeout)
	{
		EndStep(false, FString::Printf(TEXT("Timeout (%.1f s).%s%s"), EffectiveTimeout, StepNote.IsEmpty() ? TEXT("") : TEXT(" "), *StepNote));
	}
}

void UAVBotRunnerSubsystem::EndStep(bool bSuccess, const FString& Message)
{
	const FAVBotStep* StepPtr = GetCurrentStep();
	const FString StepName = StepPtr ? StepPtr->Name : FString();
	const bool bContinueOnFailure = StepPtr ? StepPtr->bContinueOnFailure : false;
	const bool bHold = StepPtr ? StepPtr->bHoldAfterStep : false;

	FAVBotStepResult StepResult;
	StepResult.StepIndex = CurrentStepIndex;
	StepResult.StepName = StepName;
	StepResult.bSuccess = bSuccess;
	StepResult.DurationSeconds = StepElapsed;
	StepResult.Message = Message;
	CurrentResult.Steps.Add(StepResult);

	// Si fallo nunca se mantiene nada.
	ReleaseStepInputs(bSuccess && bHold);

	const UAVBotSettings* Settings = UAVBotSettings::Get();
	if (!bSuccess)
	{
		UE_LOG(LogAVBot, Warning, TEXT("[Bot] %s: paso %d '%s' FALLO en %.2f s: %s"), *CurrentResult.SequenceName, CurrentStepIndex, *StepName, StepElapsed, *Message);
	}
	else if (!Settings || Settings->bLogEachStep)
	{
		UE_LOG(LogAVBot, Log, TEXT("[Bot] %s: paso %d '%s' OK en %.2f s: %s"), *CurrentResult.SequenceName, CurrentStepIndex, *StepName, StepElapsed, *Message);
	}

	if (!bSuccess)
	{
		const FString FailMsg = FString::Printf(TEXT("Paso %d '%s': %s"), CurrentStepIndex, *StepName, *Message);
		if (!bAnyStepFailed)
		{
			FirstFailureMessage = FailMsg;
		}
		bAnyStepFailed = true;
		if (!bContinueOnFailure)
		{
			FinishRun(false, FailMsg);
			return;
		}
	}

	const int32 NextIndex = CurrentStepIndex + 1;
	if (!ActiveSequence || !ActiveSequence->Steps.IsValidIndex(NextIndex))
	{
		FinishRun(!bAnyStepFailed, bAnyStepFailed ? FirstFailureMessage : FString());
		return;
	}

	CurrentStepIndex = NextIndex;
	bPendingStepStart = true;
}

void UAVBotRunnerSubsystem::FinishRun(bool bSuccess, const FString& FailureReason)
{
	if (!bRunning)
	{
		return;
	}

	ReleaseAllInputs();

	bRunning = false;
	bPendingStepStart = false;
	CurrentResult.bFinished = true;
	CurrentResult.bSuccess = bSuccess;
	CurrentResult.TotalSeconds = RunElapsed;
	CurrentResult.FailureReason = bSuccess ? FString() : FailureReason;
	LastResult = CurrentResult;

	if (bSuccess)
	{
		UE_LOG(LogAVBot, Log, TEXT("[Bot] '%s' TERMINO OK en %.2f s (%d pasos)."), *LastResult.SequenceName, LastResult.TotalSeconds, LastResult.Steps.Num());
	}
	else
	{
		UE_LOG(LogAVBot, Warning, TEXT("[Bot] '%s' FALLO en %.2f s: %s"), *LastResult.SequenceName, LastResult.TotalSeconds, *LastResult.FailureReason);
	}

	WriteResultFile(LastResult);

	ActiveSequence = nullptr;
	PinnedInputConfigs.Reset();
	CurrentStepIndex = INDEX_NONE;

	// Copia: un listener puede arrancar otra secuencia.
	const FAVBotRunResult Finished = LastResult;
	OnSequenceFinished.Broadcast(Finished);
}

void UAVBotRunnerSubsystem::WriteResultFile(const FAVBotRunResult& Result) const
{
	const UAVBotSettings* Settings = UAVBotSettings::Get();
	if (Settings && !Settings->bWriteResultFiles)
	{
		return;
	}

	const FString SubDir = (Settings && !Settings->ResultDirectory.IsEmpty()) ? Settings->ResultDirectory : FString(TEXT("AVBot"));
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), SubDir);
	IFileManager::Get().MakeDirectory(*Dir, true);

	FString SafeName = FPaths::MakeValidFileName(Result.SequenceName, TEXT('_'));
	SafeName.ReplaceInline(TEXT(" "), TEXT("_"));
	if (SafeName.IsEmpty())
	{
		SafeName = TEXT("Sequence");
	}

	const FString FileName = FString::Printf(TEXT("%s_%s.json"), *SafeName, *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	const FString FullPath = FPaths::Combine(Dir, FileName);

	if (FFileHelper::SaveStringToFile(Result.ToJsonString(), *FullPath))
	{
		UE_LOG(LogAVBot, Log, TEXT("[Bot] Resultado guardado en %s"), *FullPath);
	}
	else
	{
		UE_LOG(LogAVBot, Warning, TEXT("[Bot] No se pudo escribir %s"), *FullPath);
	}
}

// ------------------------------------------------------------------------------------------------
// Acciones
// ------------------------------------------------------------------------------------------------

bool UAVBotRunnerSubsystem::UpdateAction(const FAVBotStep& Step, float DeltaTime, FString& OutError)
{
	using namespace AVBotPrivate;

	// Una vez terminada la accion no se inyecta mas (salvo lo que quede mantenido hasta el fin del paso).
	if (bActionComplete)
	{
		return true;
	}

	const bool bTimedWithDuration = Step.Duration > 0.f;
	const bool bHasSuccess = Step.SuccessConditions.Num() > 0;

	// Acciones temporizadas genericas: inyectan Value mientras dura; sin Duration y sin condiciones terminan en el acto
	// (util con bHoldAfterStep para dejar la entrada mantenida).
	auto RunTimed = [&](EAVInputAction Id, const FVector& Value) -> bool
	{
		if (bTimedWithDuration && StepElapsed >= Step.Duration)
		{
			if (!Step.bHoldAfterStep)
			{
				ReleaseInput(Id);
			}
			bActionComplete = true;
			return true;
		}
		if (!SetInput(Id, Value))
		{
			OutError = FString::Printf(TEXT("La accion %s no esta configurada en UAVInputConfig."), *InputName(Id));
			return false;
		}
		if (!bTimedWithDuration && !bHasSuccess)
		{
			bActionComplete = true;
		}
		return true;
	};

	auto RunPulse = [&](EAVInputAction Id, float HoldSeconds) -> bool
	{
		if (!ResolveAction(Id))
		{
			OutError = FString::Printf(TEXT("La accion %s no esta configurada en UAVInputConfig."), *InputName(Id));
			return false;
		}
		// Si la inyeccion no pudo empezar (sin subsistema), se reintenta el proximo tick hasta el timeout.
		UpdatePulse(Id, HoldSeconds, DeltaTime);
		return true;
	};

	switch (Step.Action)
	{
	case EAVBotAction::Wait:
		if (!bTimedWithDuration || StepElapsed >= Step.Duration)
		{
			bActionComplete = true;
		}
		return true;

	case EAVBotAction::Move:
		return RunTimed(EAVInputAction::Move, FVector(Step.Axis.X, Step.Axis.Y, 0.f));

	case EAVBotAction::Look:
	{
		// Axis en grados/s (X yaw derecha, Y pitch arriba) convertido a unidades de entrada por frame.
		const bool bVehicleLook = Cast<IAVVehicleInterface>(GetControlledPawn()) != nullptr;
		const EAVInputAction LookId = bVehicleLook ? EAVInputAction::VehicleLook : EAVInputAction::Look;
		const FVector2D PerFrame(
			Step.Axis.X * DeltaTime / LookDegPerUnit.X,
			Step.Axis.Y * DeltaTime / LookDegPerUnit.Y);
		const bool bOk = RunTimed(LookId, FVector(PerFrame.X, PerFrame.Y, 0.f));
		if (bOk && !bActionComplete)
		{
			LastInjectedLook = PerFrame;
		}
		return bOk;
	}

	case EAVBotAction::Sprint:
		return RunTimed(EAVInputAction::Sprint, FVector(1.f, 0.f, 0.f));

	case EAVBotAction::Throttle:
		return RunTimed(EAVInputAction::VehicleThrottle, FVector(FMath::Clamp(Step.Value, 0.f, 1.f), 0.f, 0.f));

	case EAVBotAction::Brake:
		return RunTimed(EAVInputAction::VehicleBrake, FVector(FMath::Clamp(Step.Value, 0.f, 1.f), 0.f, 0.f));

	case EAVBotAction::Steer:
		return RunTimed(EAVInputAction::VehicleSteer, FVector(FMath::Clamp(Step.Value, -1.f, 1.f), 0.f, 0.f));

	case EAVBotAction::Handbrake:
		return RunTimed(EAVInputAction::VehicleHandbrake, FVector(1.f, 0.f, 0.f));

	case EAVBotAction::Jump:
	{
		const float Hold = bTimedWithDuration ? Step.Duration : Tuning.PulseSeconds;
		if (!RunPulse(EAVInputAction::Jump, Hold)) { return false; }
		bActionComplete = bPulseDone;
		return true;
	}

	case EAVBotAction::Crouch:
		if (!RunPulse(EAVInputAction::Crouch, Tuning.PulseSeconds)) { return false; }
		bActionComplete = bPulseDone;
		return true;

	case EAVBotAction::Interact:
		if (!RunPulse(EAVInputAction::Interact, Tuning.PulseSeconds)) { return false; }
		bActionComplete = bPulseDone;
		return true;

	case EAVBotAction::ExitVehicle:
	{
		if (!bPulseActive && !bPulseDone && !IsInVehicle())
		{
			StepNote = TEXT("Ya estaba a pie.");
			bActionComplete = true;
			return true;
		}
		if (!RunPulse(EAVInputAction::VehicleExit, Tuning.PulseSeconds)) { return false; }
		if (bPulseDone)
		{
			StepNote = TEXT("Esperando estar a pie.");
			bActionComplete = IsOnFoot();
			if (bActionComplete)
			{
				StepNote = TEXT("A pie.");
			}
		}
		return true;
	}

	case EAVBotAction::MoveToLocation:
		UpdateMoveToLocation(Step, DeltaTime);
		if (Tuning.StuckSeconds > 0.f && StuckTimer >= Tuning.StuckSeconds)
		{
			OutError = FString::Printf(TEXT("Vehiculo atascado (%.1f s bajo %.1f km/h)."), StuckTimer, Tuning.StuckSpeedKmh);
			return false;
		}
		return true;

	case EAVBotAction::LookAtLocation:
	{
		APlayerController* PC = PlayerControllerWeak.Get();
		if (!PC)
		{
			OutError = TEXT("Sin PlayerController.");
			return false;
		}
		FVector ViewLocation = FVector::ZeroVector;
		if (PC->PlayerCameraManager)
		{
			ViewLocation = PC->PlayerCameraManager->GetCameraLocation();
		}
		else if (APawn* Pawn = GetControlledPawn())
		{
			ViewLocation = Pawn->GetPawnViewLocation();
		}
		const FRotator Desired = (Step.Location - ViewLocation).Rotation();
		const float Tolerance = Step.Value > 0.f ? Step.Value : Tuning.LookToleranceDeg;
		if (UpdateLookTowards(Desired, Tolerance, DeltaTime, true))
		{
			bActionComplete = true;
			ReleaseInput(Cast<IAVVehicleInterface>(GetControlledPawn()) ? EAVInputAction::VehicleLook : EAVInputAction::Look);
		}
		return true;
	}

	case EAVBotAction::DriveRoute:
	{
		if (Step.Route.Num() == 0)
		{
			OutError = TEXT("DriveRoute sin puntos en Route.");
			return false;
		}
		const float TargetSpeed = Step.Value > 0.f ? Step.Value : Tuning.DefaultRouteSpeedKmh;
		RouteIndex = FMath::Clamp(RouteIndex, 0, Step.Route.Num() - 1);
		const bool bFinal = RouteIndex == Step.Route.Num() - 1;

		FVector Local = FVector::ZeroVector;
		const float Dist = UpdateDriveTowards(Step.Route[RouteIndex], TargetSpeed, bFinal, DeltaTime, &Local);
		if (Dist < 0.f)
		{
			StepNote = TEXT("Esperando ser conductor.");
			return true;
		}
		StepNote = FString::Printf(TEXT("Punto %d/%d, %.0f m."), RouteIndex + 1, Step.Route.Num(), Dist / 100.f);

		if (bFinal)
		{
			if (Dist <= Tuning.FinalWaypointRadius)
			{
				// Llegada: soltar acelerador; el frenado lo decide el paso siguiente (StopVehicle).
				SetInput(EAVInputAction::VehicleThrottle, FVector::ZeroVector);
				SetInput(EAVInputAction::VehicleBrake, FVector::ZeroVector);
				SetInput(EAVInputAction::VehicleSteer, FVector::ZeroVector);
				StepNote = FString::Printf(TEXT("Ruta completa (%d puntos)."), Step.Route.Num());
				bActionComplete = true;
			}
		}
		else
		{
			// Avanza al llegar al radio, o si el punto quedo atras y cerca (paso de largo).
			const bool bReached = Dist <= Tuning.WaypointRadius;
			const bool bPassed = Local.X < 0.f && Dist <= Tuning.WaypointRadius * 2.f;
			if (bReached || bPassed)
			{
				++RouteIndex;
			}
		}

		if (Tuning.StuckSeconds > 0.f && StuckTimer >= Tuning.StuckSeconds)
		{
			OutError = FString::Printf(TEXT("Vehiculo atascado en el punto %d (%.1f s bajo %.1f km/h)."), RouteIndex + 1, StuckTimer, Tuning.StuckSpeedKmh);
			return false;
		}
		return true;
	}

	case EAVBotAction::StopVehicle:
	{
		if (!IsInVehicle())
		{
			StepNote = TEXT("No esta en un vehiculo.");
			bActionComplete = true;
			return true;
		}
		if (!IsDriver())
		{
			StepNote = TEXT("Esperando ser conductor.");
			return true;
		}
		const float Threshold = Step.Value > 0.f ? Step.Value : Tuning.StopSpeedKmh;
		const float Forward = GetVehicleForwardSpeedKmh();
		bool bOk = true;
		if (FMath::Abs(Forward) <= Threshold)
		{
			// Detenido: soltar todo para que el freno no se convierta en reversa.
			bOk = SetInput(EAVInputAction::VehicleBrake, FVector::ZeroVector) && bOk;
			bOk = SetInput(EAVInputAction::VehicleThrottle, FVector::ZeroVector) && bOk;
			StepNote = FString::Printf(TEXT("Detenido (%.1f km/h)."), Forward);
			bActionComplete = true;
		}
		else if (Forward > 0.f)
		{
			bOk = SetInput(EAVInputAction::VehicleThrottle, FVector::ZeroVector) && bOk;
			bOk = SetInput(EAVInputAction::VehicleBrake, FVector(1.f, 0.f, 0.f)) && bOk;
			bOk = SetInput(EAVInputAction::VehicleSteer, FVector::ZeroVector) && bOk;
		}
		else
		{
			// Yendo marcha atras: el acelerador frena la reversa.
			bOk = SetInput(EAVInputAction::VehicleBrake, FVector::ZeroVector) && bOk;
			bOk = SetInput(EAVInputAction::VehicleThrottle, FVector(1.f, 0.f, 0.f)) && bOk;
			bOk = SetInput(EAVInputAction::VehicleSteer, FVector::ZeroVector) && bOk;
		}
		if (!bOk)
		{
			OutError = TEXT("Acciones de vehiculo (Throttle/Brake/Steer) no configuradas en UAVInputConfig.");
			return false;
		}
		return true;
	}

	case EAVBotAction::ConsoleCommand:
		// Se ejecuto en BeginStep.
		bActionComplete = true;
		return true;

	default:
		OutError = FString::Printf(TEXT("Accion %s no soportada."), *ActionName(Step.Action));
		return false;
	}
}

void UAVBotRunnerSubsystem::UpdateMoveToLocation(const FAVBotStep& Step, float DeltaTime)
{
	// En vehiculo: manejar hasta el punto.
	if (Cast<IAVVehicleInterface>(GetControlledPawn()))
	{
		const float Radius = Step.Value > 0.f ? Step.Value : Tuning.FinalWaypointRadius;
		const float Dist = UpdateDriveTowards(Step.Location, Tuning.DefaultRouteSpeedKmh, true, DeltaTime);
		if (Dist >= 0.f)
		{
			StepNote = FString::Printf(TEXT("Manejando, faltan %.0f m."), Dist / 100.f);
			if (Dist <= Radius)
			{
				SetInput(EAVInputAction::VehicleThrottle, FVector::ZeroVector);
				SetInput(EAVInputAction::VehicleSteer, FVector::ZeroVector);
				bActionComplete = true;
			}
		}
		return;
	}

	APawn* Pawn = GetControlledPawn();
	APlayerController* PC = PlayerControllerWeak.Get();
	if (!Pawn || !PC)
	{
		StepNote = TEXT("Sin pawn.");
		return;
	}

	const float Radius = Step.Value > 0.f ? Step.Value : Tuning.ArriveRadius;
	FVector ToTarget = Step.Location - Pawn->GetActorLocation();
	ToTarget.Z = 0.f;
	const float Dist = ToTarget.Size();
	StepNote = FString::Printf(TEXT("Caminando, faltan %.1f m."), Dist / 100.f);

	if (Dist <= Radius)
	{
		SetInput(EAVInputAction::Move, FVector::ZeroVector);
		if (StepInputs.Contains(EAVInputAction::Look))
		{
			// Frenar el giro de camara (la inyeccion continua mantendria el ultimo valor).
			SetInput(EAVInputAction::Look, FVector::ZeroVector);
		}
		bActionComplete = true;
		return;
	}

	const FVector Dir = ToTarget / Dist;
	const FRotator ControlRot = PC->GetControlRotation();
	const FRotator YawRot(0.f, ControlRot.Yaw, 0.f);
	const FVector Forward = YawRot.Vector();
	const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);

	float Scale = 1.f;
	if (Tuning.MoveSlowRadius > UE_KINDA_SMALL_NUMBER)
	{
		Scale = FMath::Clamp(Dist / Tuning.MoveSlowRadius, Tuning.MinMoveScale, 1.f);
	}

	FVector2D Axis(FVector::DotProduct(Dir, Right), FVector::DotProduct(Dir, Forward));
	Axis = Axis.GetSafeNormal() * Scale;
	SetInput(EAVInputAction::Move, FVector(Axis.X, Axis.Y, 0.f));

	// Como un jugador: girar la camara hacia donde camina (solo yaw).
	if (Tuning.bTurnCameraWhenMoving)
	{
		const FRotator Desired(ControlRot.Pitch, Dir.Rotation().Yaw, 0.f);
		UpdateLookTowards(Desired, Tuning.LookToleranceDeg, DeltaTime, false);
	}
}

bool UAVBotRunnerSubsystem::UpdateLookTowards(const FRotator& DesiredRotation, float ToleranceDeg, float DeltaTime, bool bControlPitch)
{
	APlayerController* PC = PlayerControllerWeak.Get();
	if (!PC)
	{
		return false;
	}

	const EAVInputAction LookId = Cast<IAVVehicleInterface>(GetControlledPawn()) ? EAVInputAction::VehicleLook : EAVInputAction::Look;
	const FRotator Current = PC->GetControlRotation();

	const float YawError = FMath::FindDeltaAngleDegrees(Current.Yaw, DesiredRotation.Yaw);
	const float PitchError = bControlPitch ? FMath::FindDeltaAngleDegrees(Current.Pitch, DesiredRotation.Pitch) : 0.f;

	if (FMath::Abs(YawError) <= ToleranceDeg && FMath::Abs(PitchError) <= ToleranceDeg)
	{
		SetInput(LookId, FVector::ZeroVector);
		LastInjectedLook = FVector2D::ZeroVector;
		return true;
	}

	// Control proporcional limitado por tasa maxima y sin pasarse del error.
	auto StepFor = [this, DeltaTime](float Error) -> float
	{
		const float Rate = FMath::Clamp(Error * Tuning.LookResponsiveness, -Tuning.LookMaxRateDegPerSec, Tuning.LookMaxRateDegPerSec);
		float Delta = Rate * DeltaTime;
		if (FMath::Abs(Delta) > FMath::Abs(Error))
		{
			Delta = Error;
		}
		return Delta;
	};

	const float DeltaYaw = FMath::Abs(YawError) > ToleranceDeg * 0.5f ? StepFor(YawError) : 0.f;
	const float DeltaPitch = FMath::Abs(PitchError) > ToleranceDeg * 0.5f ? StepFor(PitchError) : 0.f;

	const FVector2D Value(DeltaYaw / LookDegPerUnit.X, DeltaPitch / LookDegPerUnit.Y);
	if (SetInput(LookId, FVector(Value.X, Value.Y, 0.f)))
	{
		LastInjectedLook = Value;
	}
	return false;
}

float UAVBotRunnerSubsystem::UpdateDriveTowards(const FVector& Target, float TargetSpeedKmh, bool bIsFinalPoint, float DeltaTime, FVector* OutLocalTarget)
{
	AActor* VehicleActor = GetCurrentVehicleActor();
	if (!VehicleActor || !IsDriver() || !Cast<IAVVehicleInterface>(GetControlledPawn()))
	{
		StuckTimer = 0.f;
		return -1.f;
	}

	const FVector Local = VehicleActor->GetActorTransform().InverseTransformPosition(Target);
	if (OutLocalTarget)
	{
		*OutLocalTarget = Local;
	}
	const float Dist = FVector2D(Local.X, Local.Y).Size();
	const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));

	// Volante proporcional al angulo, con limite de velocidad de giro.
	const float DesiredSteer = FMath::Clamp(AngleDeg / Tuning.FullSteerAngleDeg, -1.f, 1.f);
	SmoothedSteer = FMath::FInterpConstantTo(SmoothedSteer, DesiredSteer, DeltaTime, Tuning.SteerRatePerSec);

	// Velocidad objetivo: reduccion en curva y aproximacion final (v = sqrt(2 a d)).
	const float CornerAlpha = FMath::Clamp(FMath::Abs(AngleDeg) / Tuning.CornerSlowdownAngleDeg, 0.f, 1.f);
	float Target_Kmh = TargetSpeedKmh * FMath::Lerp(1.f, Tuning.CornerSpeedFactor, CornerAlpha);
	if (bIsFinalPoint)
	{
		const float DistMeters = FMath::Max(0.f, (Dist - Tuning.FinalWaypointRadius) / 100.f);
		const float ApproachKmh = FMath::Sqrt(2.f * Tuning.ApproachDecelMps2 * DistMeters) * 3.6f;
		Target_Kmh = FMath::Min(Target_Kmh, FMath::Max(ApproachKmh, Tuning.StopSpeedKmh * 3.f));
	}

	const float Speed = GetVehicleForwardSpeedKmh();
	const float Error = Target_Kmh - Speed;

	float Throttle = 0.f;
	float Brake = 0.f;
	if (Error > 0.f)
	{
		Throttle = FMath::Clamp(Error * Tuning.ThrottleGain, 0.f, 1.f);
	}
	else if (-Error > Tuning.SpeedDeadbandKmh && Speed > Tuning.StopSpeedKmh)
	{
		// Solo se frena yendo hacia adelante: con el auto detenido el freno es reversa.
		Brake = FMath::Clamp((-Error - Tuning.SpeedDeadbandKmh) * Tuning.BrakeGain, 0.f, 1.f);
	}

	SetInput(EAVInputAction::VehicleSteer, FVector(SmoothedSteer, 0.f, 0.f));
	SetInput(EAVInputAction::VehicleThrottle, FVector(Throttle, 0.f, 0.f));
	SetInput(EAVInputAction::VehicleBrake, FVector(Brake, 0.f, 0.f));

	// Deteccion de atasco (queriendo avanzar sin moverse).
	if (Target_Kmh > Tuning.StuckSpeedKmh * 2.f && FMath::Abs(Speed) < Tuning.StuckSpeedKmh)
	{
		StuckTimer += DeltaTime;
	}
	else
	{
		StuckTimer = 0.f;
	}

	return Dist;
}

void UAVBotRunnerSubsystem::UpdateLookCalibration()
{
	APlayerController* PC = PlayerControllerWeak.Get();
	if (!PC)
	{
		bHasLookSample = false;
		return;
	}

	const FRotator Current = PC->GetControlRotation();

	if (Tuning.bAutoCalibrateLook && bHasLookSample)
	{
		// La entrada inyectada se aplica en el input del PlayerController 1-2 frames despues (orden de tickables):
		// solo se calibra con valores estables en los dos ultimos ticks, asi la latencia no distorsiona la medida.
		const float ObservedYaw = FMath::FindDeltaAngleDegrees(LastControlRotation.Yaw, Current.Yaw);
		const float ObservedPitch = FMath::FindDeltaAngleDegrees(LastControlRotation.Pitch, Current.Pitch);

		auto Calibrate = [](double& Gain, float InitialGain, float Injected, float PrevInjected, float Observed)
		{
			// Muestras claras y estables (evita topes de pitch, ruido y transitorios).
			if (FMath::Abs(Injected) < 1.e-3f || FMath::Abs(Observed) < 0.05f)
			{
				return;
			}
			if (FMath::Sign(Injected) != FMath::Sign(PrevInjected))
			{
				return;
			}
			const float Ratio = PrevInjected / Injected;
			if (Ratio < 0.7f || Ratio > 1.4f)
			{
				return;
			}

			// Limites relativos a la estimacion inicial (0.1x .. 10x), el signo es libre.
			const float BaseMag = FMath::Max(FMath::Abs(InitialGain), 0.01f);
			const float Measured = Observed / Injected;
			const float MeasuredMag = FMath::Clamp(FMath::Abs(Measured), BaseMag * 0.1f, BaseMag * 10.f);
			const float Bounded = FMath::Sign(Measured) * MeasuredMag;

			if (FMath::Sign(Bounded) != FMath::Sign(static_cast<float>(Gain)))
			{
				Gain = Bounded; // signo invertido (ej. escalas legacy negativas de pitch)
			}
			else
			{
				Gain = FMath::Lerp(static_cast<float>(Gain), Bounded, 0.25f);
			}
		};

		Calibrate(LookDegPerUnit.X, static_cast<float>(Tuning.LookDegreesPerUnit.X), static_cast<float>(LastInjectedLook.X), static_cast<float>(PrevInjectedLook.X), ObservedYaw);
		Calibrate(LookDegPerUnit.Y, static_cast<float>(Tuning.LookDegreesPerUnit.Y), static_cast<float>(LastInjectedLook.Y), static_cast<float>(PrevInjectedLook.Y), ObservedPitch);
	}

	LastControlRotation = Current;
	bHasLookSample = true;
	PrevInjectedLook = LastInjectedLook;
	LastInjectedLook = FVector2D::ZeroVector;
}

// ------------------------------------------------------------------------------------------------
// Entrada (Enhanced Input)
// ------------------------------------------------------------------------------------------------

UEnhancedInputLocalPlayerSubsystem* UAVBotRunnerSubsystem::GetInputSubsystem() const
{
	const APlayerController* PC = PlayerControllerWeak.Get();
	const ULocalPlayer* LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	return LocalPlayer ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer) : nullptr;
}

const UAVInputConfig* UAVBotRunnerSubsystem::ResolveInputConfig()
{
	// La misma config que bindea el pawn controlado (P10 personaje / P03 vehiculo).
	const UAVInputConfig* Config = nullptr;
	APawn* Pawn = GetControlledPawn();
	if (const AAVCharacter* Character = Cast<AAVCharacter>(Pawn))
	{
		Config = Character->GetInputConfig();
	}
	else if (const AAVVehicleBase* Vehicle = Cast<AAVVehicleBase>(Pawn))
	{
		Config = UAVInputConfig::Resolve(Vehicle->InputConfig.Get());
	}
	if (!Config)
	{
		Config = UAVInputConfig::Resolve(nullptr);
	}

	if (Config)
	{
		UAVInputConfig* Mutable = const_cast<UAVInputConfig*>(Config);
		PinnedInputConfigs.AddUnique(Mutable);
	}
	return Config;
}

UInputAction* UAVBotRunnerSubsystem::ResolveAction(EAVInputAction Id)
{
	const UAVInputConfig* Config = ResolveInputConfig();
	UInputAction* Action = Config ? Config->FindAction(Id) : nullptr;
	if (!Action && !WarnedMissingActions.Contains(Id))
	{
		WarnedMissingActions.Add(Id);
		UE_LOG(LogAVBot, Warning, TEXT("[Bot] La accion %s no esta configurada en %s."), *AVBotPrivate::InputName(Id), Config ? *Config->GetName() : TEXT("<sin UAVInputConfig>"));
	}
	return Action;
}

bool UAVBotRunnerSubsystem::SetInput(EAVInputAction Id, const FVector& Value)
{
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetInputSubsystem();
	UInputAction* Action = ResolveAction(Id);
	if (!InputSubsystem || !Action)
	{
		return false;
	}

	// Si la accion logica estaba inyectada con otro UInputAction (cambio de pawn/config), soltar el anterior.
	if (const TWeakObjectPtr<const UInputAction>* Previous = InjectedActions.Find(Id))
	{
		const UInputAction* PreviousAction = Previous->Get();
		if (PreviousAction && PreviousAction != Action)
		{
			InputSubsystem->StopContinuousInputInjectionForAction(PreviousAction);
		}
	}

	const FInputActionValue InputValue(Action->ValueType, Value);
	if (InputSubsystem->HasContinuousInputInjectionForAction(Action))
	{
		InputSubsystem->UpdateValueOfContinuousInputInjectionForAction(Action, InputValue);
	}
	else
	{
		InputSubsystem->StartContinuousInputInjectionForAction(Action, InputValue, TArray<UInputModifier*>(), TArray<UInputTrigger*>());
	}

	InjectedActions.Add(Id, Action);
	HeldInputs.Remove(Id);
	StepInputs.Add(Id);
	return true;
}

void UAVBotRunnerSubsystem::ReleaseInput(EAVInputAction Id)
{
	if (const TWeakObjectPtr<const UInputAction>* Injected = InjectedActions.Find(Id))
	{
		const UInputAction* Action = Injected->Get();
		UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetInputSubsystem();
		if (Action && InputSubsystem)
		{
			InputSubsystem->StopContinuousInputInjectionForAction(Action);
		}
		InjectedActions.Remove(Id);
	}
	StepInputs.Remove(Id);
	HeldInputs.Remove(Id);
}

void UAVBotRunnerSubsystem::ReleaseStepInputs(bool bKeepHeld)
{
	const TArray<EAVInputAction> Inputs = StepInputs.Array();
	for (const EAVInputAction Id : Inputs)
	{
		// La camara nunca queda mantenida (giraria sin fin).
		const bool bIsLook = Id == EAVInputAction::Look || Id == EAVInputAction::VehicleLook;
		if (bKeepHeld && !bIsLook)
		{
			StepInputs.Remove(Id);
			HeldInputs.Add(Id);
		}
		else
		{
			ReleaseInput(Id);
		}
	}
	StepInputs.Reset();
	bPulseActive = false;
}

void UAVBotRunnerSubsystem::ReleaseHeldInputs()
{
	const TArray<EAVInputAction> Inputs = HeldInputs.Array();
	for (const EAVInputAction Id : Inputs)
	{
		ReleaseInput(Id);
	}
	HeldInputs.Reset();
}

void UAVBotRunnerSubsystem::ReleaseAllInputs()
{
	TArray<EAVInputAction> Ids;
	InjectedActions.GetKeys(Ids);
	for (const EAVInputAction Id : Ids)
	{
		ReleaseInput(Id);
	}
	InjectedActions.Reset();
	StepInputs.Reset();
	HeldInputs.Reset();
	bPulseActive = false;
	LastInjectedLook = FVector2D::ZeroVector;
	PrevInjectedLook = FVector2D::ZeroVector;
}

bool UAVBotRunnerSubsystem::UpdatePulse(EAVInputAction Id, float HoldSeconds, float DeltaTime)
{
	if (bPulseDone)
	{
		return true;
	}

	if (!bPulseActive)
	{
		if (!SetInput(Id, FVector(1.f, 0.f, 0.f)))
		{
			return false;
		}
		bPulseActive = true;
		PulseElapsed = 0.f;
		PulseFrames = 0;
		return false;
	}

	PulseElapsed += DeltaTime;
	++PulseFrames;
	// Al menos 2 frames apretado para que Enhanced Input vea Started/Triggered.
	if (PulseElapsed >= HoldSeconds && PulseFrames >= 2)
	{
		ReleaseInput(Id);
		bPulseActive = false;
		bPulseDone = true;
	}
	return bPulseDone;
}

// ------------------------------------------------------------------------------------------------
// Lectura de estado (solo interfaces / clases base del motor)
// ------------------------------------------------------------------------------------------------

APawn* UAVBotRunnerSubsystem::GetControlledPawn() const
{
	const APlayerController* PC = PlayerControllerWeak.Get();
	return PC ? PC->GetPawn() : nullptr;
}

void UAVBotRunnerSubsystem::RefreshTrackedActors()
{
	APawn* Pawn = GetControlledPawn();
	if (!Pawn)
	{
		return;
	}

	IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(Pawn);
	if (!Vehicle)
	{
		TrackedCharacter = Pawn;
		return;
	}

	// Poseyendo un vehiculo: el personaje es el conductor.
	if (!TrackedCharacter.IsValid())
	{
		if (APawn* Driver = Vehicle->GetSeatOccupant(Vehicle->GetDriverSeatIndex()))
		{
			TrackedCharacter = Driver;
		}
	}
}

AActor* UAVBotRunnerSubsystem::GetCurrentVehicleActor() const
{
	APawn* Pawn = GetControlledPawn();
	if (Pawn && Cast<IAVVehicleInterface>(Pawn))
	{
		return Pawn;
	}
	if (const APawn* Character = TrackedCharacter.Get())
	{
		if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character))
		{
			if (Occupant->IsInVehicle())
			{
				return Occupant->GetCurrentVehicle();
			}
		}
	}
	return nullptr;
}

IAVVehicleInterface* UAVBotRunnerSubsystem::GetCurrentVehicle() const
{
	return Cast<IAVVehicleInterface>(GetCurrentVehicleActor());
}

bool UAVBotRunnerSubsystem::IsInVehicle() const
{
	if (Cast<IAVVehicleInterface>(GetControlledPawn()))
	{
		return true;
	}
	if (const APawn* Character = TrackedCharacter.Get())
	{
		if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character))
		{
			return Occupant->IsInVehicle();
		}
	}
	return false;
}

bool UAVBotRunnerSubsystem::IsDriver() const
{
	if (Cast<IAVVehicleInterface>(GetControlledPawn()))
	{
		return true;
	}
	const APawn* Character = TrackedCharacter.Get();
	IAVVehicleInterface* Vehicle = GetCurrentVehicle();
	if (!Character || !Vehicle)
	{
		return false;
	}
	const int32 DriverSeat = Vehicle->GetDriverSeatIndex();
	return DriverSeat != INDEX_NONE && Vehicle->FindSeatIndexForPawn(Character) == DriverSeat;
}

bool UAVBotRunnerSubsystem::IsOnFoot() const
{
	APawn* Pawn = GetControlledPawn();
	if (!Pawn || Cast<IAVVehicleInterface>(Pawn))
	{
		return false;
	}
	if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Pawn))
	{
		return !Occupant->IsInVehicle() && Occupant->GetVehicleState() == EAVCharacterVehicleState::None;
	}
	return true;
}

float UAVBotRunnerSubsystem::GetCurrentSpeedKmh() const
{
	if (IsInVehicle())
	{
		AActor* VehicleActor = GetCurrentVehicleActor();
		return AVBotPrivate::ReadVehicle(VehicleActor, Cast<IAVVehicleInterface>(VehicleActor)).SpeedKmh;
	}
	if (const APawn* Character = TrackedCharacter.Get())
	{
		return Character->GetVelocity().Size() * AVBotPrivate::CmPerSecToKmh;
	}
	return 0.f;
}

float UAVBotRunnerSubsystem::GetVehicleForwardSpeedKmh() const
{
	AActor* VehicleActor = GetCurrentVehicleActor();
	return AVBotPrivate::ReadVehicle(VehicleActor, Cast<IAVVehicleInterface>(VehicleActor)).ForwardSpeedKmh;
}

FVector UAVBotRunnerSubsystem::GetBodyLocation() const
{
	if (const AActor* VehicleActor = GetCurrentVehicleActor())
	{
		return VehicleActor->GetActorLocation();
	}
	if (const APawn* Character = TrackedCharacter.Get())
	{
		return Character->GetActorLocation();
	}
	if (const APawn* Pawn = GetControlledPawn())
	{
		return Pawn->GetActorLocation();
	}
	return FVector::ZeroVector;
}

bool UAVBotRunnerSubsystem::EvaluateCondition(const FAVBotConditionSpec& Spec) const
{
	const bool bRaw = EvaluateConditionRaw(Spec);
	return Spec.bNegate ? !bRaw : bRaw;
}

bool UAVBotRunnerSubsystem::EvaluateConditionRaw(const FAVBotConditionSpec& Spec) const
{
	using namespace AVBotPrivate;

	switch (Spec.Condition)
	{
	case EAVBotCondition::None:
		return true;

	case EAVBotCondition::Elapsed:
		return StepElapsed >= Spec.Value;

	case EAVBotCondition::IsOnFoot:
		return IsOnFoot();

	case EAVBotCondition::IsInVehicle:
		return IsInVehicle();

	case EAVBotCondition::IsDriver:
		return IsInVehicle() && IsDriver();

	case EAVBotCondition::SpeedAboveKmh:
		return GetCurrentSpeedKmh() > Spec.Value;

	case EAVBotCondition::SpeedBelowKmh:
		return GetCurrentSpeedKmh() < Spec.Value;

	case EAVBotCondition::NearLocation:
		return FVector::DistSquared(GetBodyLocation(), Spec.Location) <= FMath::Square(Spec.Radius);

	case EAVBotCondition::IsRagdoll:
	{
		const APawn* Character = TrackedCharacter.Get();
		if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Character))
		{
			const EAVRagdollState State = Ragdoll->GetRagdollState();
			return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious || State == EAVRagdollState::Dead;
		}
		return false;
	}

	case EAVBotCondition::IsGrounded:
	case EAVBotCondition::IsInAir:
	{
		const bool bWantGrounded = Spec.Condition == EAVBotCondition::IsGrounded;
		if (IsInVehicle())
		{
			AActor* VehicleActor = GetCurrentVehicleActor();
			const FVehicleReading Reading = ReadVehicle(VehicleActor, Cast<IAVVehicleInterface>(VehicleActor));
			return bWantGrounded ? Reading.bGrounded : Reading.bInAir;
		}
		if (const ACharacter* Character = Cast<ACharacter>(TrackedCharacter.Get()))
		{
			if (const UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
			{
				return bWantGrounded ? Movement->IsMovingOnGround() : Movement->IsFalling();
			}
		}
		return false;
	}

	case EAVBotCondition::VehicleUpright:
	case EAVBotCondition::VehicleUpsideDown:
	{
		AActor* VehicleActor = GetCurrentVehicleActor();
		IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(VehicleActor);
		if (!Vehicle)
		{
			return false;
		}
		const bool bUpsideDown = ReadVehicle(VehicleActor, Vehicle).bUpsideDown;
		return Spec.Condition == EAVBotCondition::VehicleUpsideDown ? bUpsideDown : !bUpsideDown;
	}

	default:
		return false;
	}
}
