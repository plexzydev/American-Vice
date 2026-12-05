// American Vice - base de functional tests (P19).

#include "Tests/AVFunctionalTestBase.h"
#include "Tests/AVTestHelpers.h"
#include "Tests/AVTestSettings.h"
#include "Base/AVVehicleBase.h"
#include "Character/AVCharacter.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "Misc/App.h"

AAVFunctionalTestBase::AAVFunctionalTestBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Author = TEXT("AV Pruebas (P19)");
	TimeLimit = 60.f;
	PreparationTimeLimit = 15.f;
	TimesUpResult = EFunctionalTestResult::Failed;
}

FString AAVFunctionalTestBase::GetPerfTestName() const
{
	if (!TestLabel.IsEmpty())
	{
		return TestLabel;
	}
	return GetClass()->GetName();
}

void AAVFunctionalTestBase::PrepareTest()
{
	Super::PrepareTest();

	bAVTestStarted = false;
	bSkipped = false;
	bFinishing = false;
	PendingSkipReason.Reset();
	ElapsedTestTime = 0.f;
	LastPerfSample = FAVPerfSample();
}

void AAVFunctionalTestBase::StartTest()
{
	Super::StartTest();

	bAVTestStarted = true;
	ElapsedTestTime = 0.f;

	// Las pruebas mueven actores con autoridad (servidor o standalone).
	if (!HasAuthority())
	{
		SkipTest(TEXT("la prueba requiere autoridad (correr en standalone o servidor)"));
		return;
	}

	if (bRecordPerformance)
	{
		PerfRecorder.Start(GetWorld(), GetPerfTestName());
	}

	OnAVTestStart();
}

void AAVFunctionalTestBase::Tick(float DeltaSeconds)
{
	// El padre maneja preparacion, StartTest y timeouts.
	Super::Tick(DeltaSeconds);

	if (!IsRunning() || !bAVTestStarted)
	{
		return;
	}

	// Omision diferida: FinishTest fuera de RunTest/StartTest para no reentrar en el manager.
	if (!PendingSkipReason.IsEmpty())
	{
		const FString Reason = PendingSkipReason;
		PendingSkipReason.Reset();
		bSkipped = true;

		const UAVTestSettings* Settings = UAVTestSettings::Get();
		if (!Settings || Settings->bSkipWhenContentMissing)
		{
			AddWarning(FString::Printf(TEXT("OMITIDA: %s"), *Reason));
			FinishTest(EFunctionalTestResult::Succeeded, FString::Printf(TEXT("Omitida: %s"), *Reason));
		}
		else
		{
			FinishTest(EFunctionalTestResult::Failed, FString::Printf(TEXT("Falta contenido: %s"), *Reason));
		}
		return;
	}

	ElapsedTestTime += DeltaSeconds;
	if (bRecordPerformance)
	{
		// Tiempo real del frame (sin dilatacion de tiempo).
		PerfRecorder.Tick(static_cast<float>(FApp::GetDeltaTime()));
	}

	TickTest(DeltaSeconds);
}

void AAVFunctionalTestBase::FinishTest(EFunctionalTestResult TestResult, const FString& Message)
{
	if (!IsRunning() || bFinishing)
	{
		Super::FinishTest(TestResult, Message);
		return;
	}
	bFinishing = true;

	if (PerfRecorder.IsRecording())
	{
		LastPerfSample = PerfRecorder.Stop();
		LastPerfSample.Result = bSkipped ? FString(TEXT("Skipped")) : LexToString(TestResult);

		if (!bSkipped)
		{
			FAVPerfRecorder::WriteReport(LastPerfSample);
			AddInfo(FString::Printf(TEXT("[Perf] %.1f fps prom, %.1f fps min, frame max %.2f ms, GT %.2f ms, mem %.0f MB, tirones %d"),
				LastPerfSample.AvgFps, LastPerfSample.MinFps, LastPerfSample.MaxFrameMs, LastPerfSample.AvgGameThreadMs,
				LastPerfSample.MemoryUsedMB, LastPerfSample.NumHitches));

			const UAVTestSettings* Settings = UAVTestSettings::Get();
			const float FpsWarn = WarnBelowAvgFps >= 0.f ? WarnBelowAvgFps : (Settings ? Settings->WarnBelowAvgFps : 0.f);
			if (FpsWarn > 0.f && LastPerfSample.NumFrames > 0 && LastPerfSample.AvgFps < FpsWarn)
			{
				AddWarning(FString::Printf(TEXT("[Perf] FPS promedio %.1f por debajo de %.1f"), LastPerfSample.AvgFps, FpsWarn));
			}
		}
	}

	OnAVTestFinished(TestResult);
	bAVTestStarted = false;

	UE_LOG(LogAVTests, Log, TEXT("Prueba '%s' terminada: %s. %s"), *GetPerfTestName(), bSkipped ? TEXT("Skipped") : *LexToString(TestResult), *Message);

	Super::FinishTest(TestResult, Message);
	bFinishing = false;
}

void AAVFunctionalTestBase::CleanUp()
{
	Super::CleanUp();
	PendingSkipReason.Reset();
	bAVTestStarted = false;
}

void AAVFunctionalTestBase::SkipTest(const FString& Reason)
{
	if (PendingSkipReason.IsEmpty())
	{
		PendingSkipReason = Reason.IsEmpty() ? FString(TEXT("sin motivo")) : Reason;
	}
}

void AAVFunctionalTestBase::RecordMetric(const FString& Name, float Value)
{
	PerfRecorder.AddMetric(Name, Value);
	LastPerfSample.Metrics.Add(Name, Value);
}

AAVVehicleBase* AAVFunctionalTestBase::SpawnTestVehicle(const FTransform& Transform, bool bSpawnAIController)
{
	AAVVehicleBase* Vehicle = FAVTestHelpers::SpawnTestVehicle(GetWorld(), Transform, bSpawnAIController);
	if (Vehicle)
	{
		RegisterAutoDestroyActor(Vehicle);
	}
	return Vehicle;
}

AAVCharacter* AAVFunctionalTestBase::SpawnTestCharacter(const FTransform& Transform, bool bSpawnAIController)
{
	AAVCharacter* Character = FAVTestHelpers::SpawnTestCharacter(GetWorld(), Transform, bSpawnAIController);
	if (Character)
	{
		RegisterAutoDestroyActor(Character);
	}
	return Character;
}
