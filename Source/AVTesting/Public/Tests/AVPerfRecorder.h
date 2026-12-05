// American Vice - registro de rendimiento por prueba (P19).
// Acumula estadisticas por frame sin guardar muestras (cero allocs por frame) y escribe
// Saved/AVTests/Perf/<TestName>_<fecha>.json + una fila en Saved/AVTests/Perf/history.csv.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "AVPerfRecorder.generated.h"

class UWorld;

/** Resultado de rendimiento de una prueba. */
USTRUCT(BlueprintType)
struct AVTESTING_API FAVPerfSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	FString TestName;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float AvgFps = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float MinFps = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float AvgFrameMs = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float MaxFrameMs = 0.f;

	/** Tiempo de game thread (GGameThreadTime). 0 si no hay viewport que lo mida (RHI nulo). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float AvgGameThreadMs = 0.f;

	/** Memoria fisica usada al terminar (MB). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float MemoryUsedMB = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float DurationSeconds = 0.f;

	// ---- Extras ----

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float AvgRenderThreadMs = 0.f;

	/** Pico de memoria fisica muestreada durante la prueba (MB). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	float PeakMemoryUsedMB = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	int32 NumFrames = 0;

	/** Frames por encima de UAVTestSettings::HitchThresholdMs. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	int32 NumHitches = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	FString MapName;

	/** Fecha local yyyy-mm-dd hh:mm:ss. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	FString Timestamp;

	/** Resultado de la prueba (Succeeded/Failed/Skipped...). Lo completa quien llama a WriteReport. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	FString Result;

	/** Metricas propias de la prueba (distancia de frenado, rol maximo, tiempo de recuperacion...). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Tests|Perf")
	TMap<FString, float> Metrics;

	/** JSON completo (lo que escribe WriteReport). */
	FString ToJsonString() const;
};

/**
 * Medidor de rendimiento. Uso: Start(World, Nombre) -> Tick(Delta) cada frame -> Stop() -> WriteReport(Sample).
 * No es UObject: se guarda por valor dentro del test (o en un spec).
 */
class AVTESTING_API FAVPerfRecorder
{
public:
	/** Empieza a medir (reinicia todo). */
	void Start(UWorld* World, const FString& TestName);

	/** Registrar un frame. DeltaSeconds = tiempo real del frame (FApp::GetDeltaTime). */
	void Tick(float DeltaSeconds);

	/** Termina y devuelve el resumen (las metricas agregadas con AddMetric se incluyen). */
	FAVPerfSample Stop();

	/** Escribe JSON + fila CSV (si UAVTestSettings::bWritePerfReports). */
	static void WriteReport(const FAVPerfSample& Sample);

	// ---- Extras ----

	bool IsRecording() const { return bRecording; }

	/** Metrica propia de la prueba (se sobreescribe si ya existe). */
	void AddMetric(const FString& Name, float Value);

	/** Carpeta absoluta de reportes (Saved/<PerfReportDirectory>/). */
	static FString GetReportDirectory();

	/** Ruta del ultimo JSON escrito por WriteReport (vacio si no se escribio). */
	static FString GetLastReportPath();

private:
	void SampleMemory();

	TWeakObjectPtr<UWorld> WorldPtr;
	FString CurrentTestName;
	TMap<FString, float> PendingMetrics;

	double StartRealTime = 0.0;
	double SumFrameSeconds = 0.0;
	double SumGameThreadMs = 0.0;
	double SumRenderThreadMs = 0.0;
	double MaxFrameSeconds = 0.0;
	double MemorySampleAccumulator = 0.0;
	float LastMemoryUsedMB = 0.f;
	float PeakMemoryUsedMB = 0.f;
	float HitchThresholdSeconds = 0.05f;
	float MemorySampleInterval = 0.5f;
	int32 WarmupFramesLeft = 0;
	int32 NumFrames = 0;
	int32 NumGameThreadSamples = 0;
	int32 NumRenderThreadSamples = 0;
	int32 NumHitches = 0;
	bool bRecording = false;
};
