// American Vice - Automation Specs sin mundo (P19): registro de rendimiento, clasificacion de paso (P10)
// y ajustes de pruebas. "AmericanVice.Tests.*" y "AmericanVice.Animation.*".

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AVPerfRecorder.h"
#include "Tests/AVTestSettings.h"
#include "Tests/AVTestHelpers.h"
#include "Locomotion/AVLocomotionConfig.h"
#include "AVCoreTypes.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// ---------------------------------------------------------------------------------------------
// FAVPerfRecorder
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVPerfRecorderSpec, "AmericanVice.Tests.PerfRecorder", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
	FAVPerfRecorder Recorder;
	int32 WarmupFrames = 0;

	/** Alimenta los frames de calentamiento (ignorados) + los frames medidos. */
	void FeedFrames(int32 Count, float DeltaSeconds)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Recorder.Tick(DeltaSeconds);
		}
	}
END_DEFINE_SPEC(FAVPerfRecorderSpec)

void FAVPerfRecorderSpec::Define()
{
	BeforeEach([this]()
	{
		const UAVTestSettings* Settings = UAVTestSettings::Get();
		WarmupFrames = Settings ? FMath::Max(0, Settings->WarmupFrames) : 5;
		Recorder = FAVPerfRecorder();
	});

	It(TEXT("calcula promedios, maximos y tirones"), [this]()
	{
		Recorder.Start(nullptr, TEXT("Spec_PerfRecorder"));
		TestTrue(TEXT("IsRecording tras Start"), Recorder.IsRecording());

		// Calentamiento con frames enormes: no deben contar.
		FeedFrames(WarmupFrames, 1.f);
		FeedFrames(10, 1.f / 50.f);   // 20 ms
		FeedFrames(1, 0.25f);         // 250 ms: tiron
		Recorder.AddMetric(TEXT("SpecMetric"), 42.f);

		const FAVPerfSample Sample = Recorder.Stop();
		TestFalse(TEXT("IsRecording tras Stop"), Recorder.IsRecording());
		TestEqual(TEXT("NumFrames"), Sample.NumFrames, 11);
		TestEqual(TEXT("MaxFrameMs"), Sample.MaxFrameMs, 250.f, 0.01f);
		TestEqual(TEXT("MinFps"), Sample.MinFps, 4.f, 0.01f);

		const float ExpectedAvgMs = (10.f * 20.f + 250.f) / 11.f;
		TestEqual(TEXT("AvgFrameMs"), Sample.AvgFrameMs, ExpectedAvgMs, 0.01f);
		TestEqual(TEXT("AvgFps"), Sample.AvgFps, 1000.f / ExpectedAvgMs, 0.05f);

		const UAVTestSettings* Settings = UAVTestSettings::Get();
		if (Settings && Settings->HitchThresholdMs < 250.f && Settings->HitchThresholdMs >= 20.f)
		{
			TestEqual(TEXT("NumHitches"), Sample.NumHitches, 1);
		}
		TestTrue(TEXT("Memoria medida"), Sample.MemoryUsedMB > 0.f);
		TestTrue(TEXT("Metrica propia incluida"), Sample.Metrics.Contains(TEXT("SpecMetric")));
		TestEqual(TEXT("TestName"), Sample.TestName, FString(TEXT("Spec_PerfRecorder")));
	});

	It(TEXT("ignora ticks fuera de grabacion y deltas invalidos"), [this]()
	{
		Recorder.Tick(0.016f);
		Recorder.Start(nullptr, TEXT("Spec_PerfRecorder_Idle"));
		FeedFrames(WarmupFrames, 0.016f);
		Recorder.Tick(0.f);
		Recorder.Tick(-1.f);
		const FAVPerfSample Sample = Recorder.Stop();
		TestEqual(TEXT("NumFrames"), Sample.NumFrames, 0);
		TestEqual(TEXT("AvgFps sin frames"), Sample.AvgFps, 0.f, 0.0001f);

		// Stop doble no rompe.
		const FAVPerfSample Again = Recorder.Stop();
		TestEqual(TEXT("NumFrames tras Stop doble"), Again.NumFrames, 0);
	});

	It(TEXT("serializa a JSON con metricas"), [this]()
	{
		FAVPerfSample Sample;
		Sample.TestName = TEXT("Spec_Json");
		Sample.AvgFps = 60.f;
		Sample.NumFrames = 120;
		Sample.Metrics.Add(TEXT("BrakingDistanceMeters"), 38.5f);

		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Sample.ToJsonString());
		if (!TestTrue(TEXT("JSON valido"), FJsonSerializer::Deserialize(Reader, Parsed) && Parsed.IsValid()))
		{
			return;
		}
		TestEqual(TEXT("testName"), Parsed->GetStringField(TEXT("testName")), FString(TEXT("Spec_Json")));
		TestEqual(TEXT("avgFps"), Parsed->GetNumberField(TEXT("avgFps")), 60.0, 0.001);
		TestEqual(TEXT("numFrames"), Parsed->GetNumberField(TEXT("numFrames")), 120.0, 0.001);

		const TSharedPtr<FJsonObject>* Metrics = nullptr;
		if (TestTrue(TEXT("metrics"), Parsed->TryGetObjectField(TEXT("metrics"), Metrics) && Metrics && Metrics->IsValid()))
		{
			TestEqual(TEXT("metrics.BrakingDistanceMeters"), (*Metrics)->GetNumberField(TEXT("BrakingDistanceMeters")), 38.5, 0.001);
		}
	});

	It(TEXT("escribe el reporte en Saved/"), [this]()
	{
		const UAVTestSettings* Settings = UAVTestSettings::Get();
		if (Settings && !Settings->bWritePerfReports)
		{
			AddWarning(TEXT("bWritePerfReports=false: no se verifica la escritura."));
			return;
		}

		FAVPerfSample Sample;
		Sample.TestName = TEXT("Spec_WriteReport");
		Sample.Result = TEXT("Succeeded");
		FAVPerfRecorder::WriteReport(Sample);

		const FString JsonPath = FAVPerfRecorder::GetLastReportPath();
		TestTrue(TEXT("Ruta del ultimo reporte"), JsonPath.Contains(TEXT("Spec_WriteReport")));
		TestTrue(TEXT("JSON escrito"), FPaths::FileExists(JsonPath));
		TestTrue(TEXT("history.csv escrito"), FPaths::FileExists(FPaths::Combine(FAVPerfRecorder::GetReportDirectory(), TEXT("history.csv"))));
	});
}

// ---------------------------------------------------------------------------------------------
// Clasificacion de paso (P10): la locomocion debe cambiar con la velocidad
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVGaitClassificationSpec, "AmericanVice.Animation.GaitClassification", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVGaitClassificationSpec)

void FAVGaitClassificationSpec::Define()
{
	It(TEXT("las velocidades del config estan ordenadas"), [this]()
	{
		const UAVLocomotionConfig* Config = UAVLocomotionConfig::GetFallbackConfig();
		if (!TestNotNull(TEXT("GetFallbackConfig"), Config))
		{
			return;
		}
		TestTrue(TEXT("Walk < Jog"), Config->WalkSpeed < Config->JogSpeed);
		TestTrue(TEXT("Jog < Sprint"), Config->JogSpeed < Config->SprintSpeed);
		TestEqual(TEXT("GetGaitSpeed(Walk)"), Config->GetGaitSpeed(EAVGait::Walk), Config->WalkSpeed, 0.001f);
		TestEqual(TEXT("GetGaitSpeed(Sprint)"), Config->GetGaitSpeed(EAVGait::Sprint), Config->SprintSpeed, 0.001f);
	});

	It(TEXT("clasifica cada velocidad objetivo en su paso"), [this]()
	{
		const UAVLocomotionConfig* Config = UAVLocomotionConfig::GetFallbackConfig();
		if (!TestNotNull(TEXT("GetFallbackConfig"), Config))
		{
			return;
		}
		TestTrue(TEXT("0 cm/s -> Walk"), Config->ClassifyGait(0.f) == EAVGait::Walk);
		TestTrue(TEXT("WalkSpeed -> Walk"), Config->ClassifyGait(Config->WalkSpeed) == EAVGait::Walk);
		TestTrue(TEXT("JogSpeed -> Jog"), Config->ClassifyGait(Config->JogSpeed) == EAVGait::Jog);
		TestTrue(TEXT("SprintSpeed -> Sprint"), Config->ClassifyGait(Config->SprintSpeed) == EAVGait::Sprint);
		TestTrue(TEXT("Mas que sprint -> Sprint"), Config->ClassifyGait(Config->SprintSpeed * 2.f) == EAVGait::Sprint);
	});

	It(TEXT("el paso es monotono con la velocidad"), [this]()
	{
		const UAVLocomotionConfig* Config = UAVLocomotionConfig::GetFallbackConfig();
		if (!TestNotNull(TEXT("GetFallbackConfig"), Config))
		{
			return;
		}
		uint8 Previous = 0;
		const float MaxSpeed = Config->SprintSpeed * 1.5f;
		for (float Speed = 0.f; Speed <= MaxSpeed; Speed += 10.f)
		{
			const uint8 Current = static_cast<uint8>(Config->ClassifyGait(Speed));
			if (!TestTrue(FString::Printf(TEXT("Paso no baja al subir la velocidad (%.0f cm/s)"), Speed), Current >= Previous))
			{
				break;
			}
			Previous = Current;
		}
	});
}

// ---------------------------------------------------------------------------------------------
// Ajustes y resolucion de contenido de prueba
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVTestSettingsSpec, "AmericanVice.Tests.Settings", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVTestSettingsSpec)

void FAVTestSettingsSpec::Define()
{
	It(TEXT("tiene valores por defecto razonables"), [this]()
	{
		const UAVTestSettings* Settings = UAVTestSettings::Get();
		if (!TestNotNull(TEXT("UAVTestSettings"), Settings))
		{
			return;
		}
		TestTrue(TEXT("HitchThresholdMs > 0"), Settings->HitchThresholdMs > 0.f);
		TestTrue(TEXT("SpecWorldTickSeconds en rango"), Settings->SpecWorldTickSeconds > 0.f && Settings->SpecWorldTickSeconds <= 0.05f);
		TestFalse(TEXT("PerfReportDirectory"), Settings->PerfReportDirectory.IsEmpty());
	});

	It(TEXT("resuelve siempre clases de personaje y vehiculo"), [this]()
	{
		TestNotNull(TEXT("ResolveTestCharacterClass"), FAVTestHelpers::ResolveTestCharacterClass());
		TestNotNull(TEXT("ResolveTestVehicleClass"), FAVTestHelpers::ResolveTestVehicleClass());
	});

	It(TEXT("controladores de manejo acotan la salida"), [this]()
	{
		float Throttle = 0.f;
		float Brake = 0.f;
		FAVTestHelpers::ComputeSpeedControl(0.f, 100.f, 0.15f, Throttle, Brake);
		TestTrue(TEXT("Acelera a fondo lejos del objetivo"), FMath::IsNearlyEqual(Throttle, 1.f) && Brake == 0.f);

		FAVTestHelpers::ComputeSpeedControl(120.f, 60.f, 0.15f, Throttle, Brake);
		TestTrue(TEXT("Frena muy por encima del objetivo"), Throttle == 0.f && Brake > 0.f && Brake <= 1.f);

		TestEqual(TEXT("CmPerSecToKmh(1000)"), FAVTestHelpers::CmPerSecToKmh(1000.f), 36.f, 0.001f);
		TestEqual(TEXT("ComputeSteeringToward(nullptr)"), FAVTestHelpers::ComputeSteeringToward(nullptr, FVector::ZeroVector, 30.f), 0.f, 0.0001f);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
