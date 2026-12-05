// American Vice - registro de rendimiento por prueba (P19).

#include "Tests/AVPerfRecorder.h"
#include "Tests/AVTestSettings.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace AVPerfRecorderPrivate
{
	static FString GLastReportPath;

	static float BytesToMB(uint64 Bytes)
	{
		return static_cast<float>(static_cast<double>(Bytes) / (1024.0 * 1024.0));
	}

	/** Escapa un campo para CSV (comillas dobles). */
	static FString CsvField(const FString& Value)
	{
		if (Value.Contains(TEXT(",")) || Value.Contains(TEXT("\"")) || Value.Contains(TEXT("\n")))
		{
			return FString::Printf(TEXT("\"%s\""), *Value.Replace(TEXT("\""), TEXT("\"\"")));
		}
		return Value;
	}
}

// ---------------------------------------------------------------------------------------------
// FAVPerfSample
// ---------------------------------------------------------------------------------------------

FString FAVPerfSample::ToJsonString() const
{
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("testName"), TestName);
	Root->SetStringField(TEXT("map"), MapName);
	Root->SetStringField(TEXT("timestamp"), Timestamp);
	Root->SetStringField(TEXT("result"), Result);
	Root->SetNumberField(TEXT("durationSeconds"), DurationSeconds);
	Root->SetNumberField(TEXT("numFrames"), NumFrames);
	Root->SetNumberField(TEXT("avgFps"), AvgFps);
	Root->SetNumberField(TEXT("minFps"), MinFps);
	Root->SetNumberField(TEXT("avgFrameMs"), AvgFrameMs);
	Root->SetNumberField(TEXT("maxFrameMs"), MaxFrameMs);
	Root->SetNumberField(TEXT("avgGameThreadMs"), AvgGameThreadMs);
	Root->SetNumberField(TEXT("avgRenderThreadMs"), AvgRenderThreadMs);
	Root->SetNumberField(TEXT("memoryUsedMB"), MemoryUsedMB);
	Root->SetNumberField(TEXT("peakMemoryUsedMB"), PeakMemoryUsedMB);
	Root->SetNumberField(TEXT("numHitches"), NumHitches);

	TSharedPtr<FJsonObject> MetricsObject = MakeShared<FJsonObject>();
	for (const TPair<FString, float>& Pair : Metrics)
	{
		MetricsObject->SetNumberField(Pair.Key, Pair.Value);
	}
	Root->SetObjectField(TEXT("metrics"), MetricsObject);

	FString Output;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	FJsonSerializer::Serialize(Root, Writer);
	return Output;
}

// ---------------------------------------------------------------------------------------------
// FAVPerfRecorder
// ---------------------------------------------------------------------------------------------

void FAVPerfRecorder::Start(UWorld* World, const FString& TestName)
{
	const UAVTestSettings* Settings = UAVTestSettings::Get();

	WorldPtr = World;
	CurrentTestName = TestName;
	PendingMetrics.Reset();

	StartRealTime = FPlatformTime::Seconds();
	SumFrameSeconds = 0.0;
	SumGameThreadMs = 0.0;
	SumRenderThreadMs = 0.0;
	MaxFrameSeconds = 0.0;
	MemorySampleAccumulator = 0.0;
	NumFrames = 0;
	NumGameThreadSamples = 0;
	NumRenderThreadSamples = 0;
	NumHitches = 0;

	HitchThresholdSeconds = Settings ? FMath::Max(0.001f, Settings->HitchThresholdMs * 0.001f) : 0.05f;
	MemorySampleInterval = Settings ? FMath::Max(0.05f, Settings->MemorySampleInterval) : 0.5f;
	WarmupFramesLeft = Settings ? FMath::Max(0, Settings->WarmupFrames) : 5;

	LastMemoryUsedMB = 0.f;
	PeakMemoryUsedMB = 0.f;
	SampleMemory();

	bRecording = true;
}

void FAVPerfRecorder::Tick(float DeltaSeconds)
{
	if (!bRecording || DeltaSeconds <= 0.f)
	{
		return;
	}

	// Los primeros frames (spawn, compilacion de shaders) distorsionan el promedio.
	if (WarmupFramesLeft > 0)
	{
		--WarmupFramesLeft;
		return;
	}

	++NumFrames;
	SumFrameSeconds += DeltaSeconds;
	MaxFrameSeconds = FMath::Max(MaxFrameSeconds, static_cast<double>(DeltaSeconds));
	if (DeltaSeconds > HitchThresholdSeconds)
	{
		++NumHitches;
	}

	// Tiempos de hilo (ciclos medidos en FViewport::Draw; 0 si no hay viewport).
	if (GGameThreadTime > 0)
	{
		SumGameThreadMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
		++NumGameThreadSamples;
	}
	if (GRenderThreadTime > 0)
	{
		SumRenderThreadMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		++NumRenderThreadSamples;
	}

	MemorySampleAccumulator += DeltaSeconds;
	if (MemorySampleAccumulator >= MemorySampleInterval)
	{
		MemorySampleAccumulator = 0.0;
		SampleMemory();
	}
}

void FAVPerfRecorder::SampleMemory()
{
	const FPlatformMemoryStats Stats = FPlatformMemory::GetStats();
	LastMemoryUsedMB = AVPerfRecorderPrivate::BytesToMB(Stats.UsedPhysical);
	PeakMemoryUsedMB = FMath::Max(PeakMemoryUsedMB, LastMemoryUsedMB);
}

void FAVPerfRecorder::AddMetric(const FString& Name, float Value)
{
	PendingMetrics.Add(Name, Value);
}

FAVPerfSample FAVPerfRecorder::Stop()
{
	FAVPerfSample Sample;
	Sample.TestName = CurrentTestName;
	Sample.Timestamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"));
	Sample.DurationSeconds = static_cast<float>(FPlatformTime::Seconds() - StartRealTime);
	Sample.Metrics = PendingMetrics;

	if (const UWorld* World = WorldPtr.Get())
	{
		Sample.MapName = World->GetMapName();
	}

	if (!bRecording)
	{
		return Sample;
	}
	bRecording = false;

	SampleMemory();
	Sample.MemoryUsedMB = LastMemoryUsedMB;
	Sample.PeakMemoryUsedMB = PeakMemoryUsedMB;
	Sample.NumFrames = NumFrames;
	Sample.NumHitches = NumHitches;

	if (NumFrames > 0 && SumFrameSeconds > 0.0)
	{
		const double AvgFrameSeconds = SumFrameSeconds / NumFrames;
		Sample.AvgFrameMs = static_cast<float>(AvgFrameSeconds * 1000.0);
		Sample.MaxFrameMs = static_cast<float>(MaxFrameSeconds * 1000.0);
		Sample.AvgFps = static_cast<float>(1.0 / AvgFrameSeconds);
		Sample.MinFps = MaxFrameSeconds > 0.0 ? static_cast<float>(1.0 / MaxFrameSeconds) : Sample.AvgFps;
	}
	if (NumGameThreadSamples > 0)
	{
		Sample.AvgGameThreadMs = static_cast<float>(SumGameThreadMs / NumGameThreadSamples);
	}
	if (NumRenderThreadSamples > 0)
	{
		Sample.AvgRenderThreadMs = static_cast<float>(SumRenderThreadMs / NumRenderThreadSamples);
	}

	return Sample;
}

FString FAVPerfRecorder::GetReportDirectory()
{
	const UAVTestSettings* Settings = UAVTestSettings::Get();
	const FString SubDir = (Settings && !Settings->PerfReportDirectory.IsEmpty()) ? Settings->PerfReportDirectory : FString(TEXT("AVTests/Perf"));
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), SubDir));
}

FString FAVPerfRecorder::GetLastReportPath()
{
	return AVPerfRecorderPrivate::GLastReportPath;
}

void FAVPerfRecorder::WriteReport(const FAVPerfSample& Sample)
{
	using namespace AVPerfRecorderPrivate;

	const UAVTestSettings* Settings = UAVTestSettings::Get();
	if (Settings && !Settings->bWritePerfReports)
	{
		return;
	}

	const FString Directory = GetReportDirectory();
	IFileManager::Get().MakeDirectory(*Directory, true);

	const FString SafeName = FPaths::MakeValidFileName(Sample.TestName.IsEmpty() ? FString(TEXT("UnnamedTest")) : Sample.TestName, TEXT('_'));
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString JsonPath = FPaths::Combine(Directory, FString::Printf(TEXT("%s_%s.json"), *SafeName, *Stamp));

	if (FFileHelper::SaveStringToFile(Sample.ToJsonString(), *JsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		GLastReportPath = JsonPath;
	}
	else
	{
		UE_LOG(LogAVTests, Warning, TEXT("FAVPerfRecorder: no se pudo escribir '%s'."), *JsonPath);
	}

	// Historial: una fila por prueba (cabecera si el archivo es nuevo).
	const FString CsvPath = FPaths::Combine(Directory, TEXT("history.csv"));
	FString Row;
	if (!FPaths::FileExists(CsvPath))
	{
		Row += TEXT("Timestamp,TestName,Map,Result,DurationSeconds,NumFrames,AvgFps,MinFps,AvgFrameMs,MaxFrameMs,AvgGameThreadMs,AvgRenderThreadMs,MemoryUsedMB,PeakMemoryUsedMB,NumHitches,Metrics\n");
	}

	FString MetricsText;
	for (const TPair<FString, float>& Pair : Sample.Metrics)
	{
		if (!MetricsText.IsEmpty())
		{
			MetricsText += TEXT(";");
		}
		MetricsText += FString::Printf(TEXT("%s=%.3f"), *Pair.Key, Pair.Value);
	}

	Row += FString::Printf(TEXT("%s,%s,%s,%s,%.3f,%d,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f,%.1f,%.1f,%d,%s\n"),
		*CsvField(Sample.Timestamp), *CsvField(Sample.TestName), *CsvField(Sample.MapName), *CsvField(Sample.Result),
		Sample.DurationSeconds, Sample.NumFrames, Sample.AvgFps, Sample.MinFps, Sample.AvgFrameMs, Sample.MaxFrameMs,
		Sample.AvgGameThreadMs, Sample.AvgRenderThreadMs, Sample.MemoryUsedMB, Sample.PeakMemoryUsedMB, Sample.NumHitches,
		*CsvField(MetricsText));

	if (!FFileHelper::SaveStringToFile(Row, *CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append))
	{
		UE_LOG(LogAVTests, Warning, TEXT("FAVPerfRecorder: no se pudo agregar la fila a '%s'."), *CsvPath);
	}

	UE_LOG(LogAVTests, Log, TEXT("[Perf] %s: %.1f fps prom (min %.1f), frame %.2f ms (max %.2f), GT %.2f ms, mem %.0f MB, tirones %d -> %s"),
		*Sample.TestName, Sample.AvgFps, Sample.MinFps, Sample.AvgFrameMs, Sample.MaxFrameMs, Sample.AvgGameThreadMs,
		Sample.MemoryUsedMB, Sample.NumHitches, *JsonPath);
}
