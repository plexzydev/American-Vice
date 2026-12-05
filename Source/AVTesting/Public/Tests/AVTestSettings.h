// American Vice - ajustes de pruebas automaticas (P19). Project Settings > Game > American Vice Tests.
// Todo lo que las pruebas necesitan de contenido se resuelve por aqui (si falta, la prueba se omite con mensaje claro).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVTestSettings.generated.h"

class AAVCharacter;
class AAVVehicleBase;
class UAnimInstance;
class USkeletalMesh;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Tests"))
class AVTESTING_API UAVTestSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVTestSettings();

	// ---- Contenido de prueba ----

	/** Personaje de prueba (BP hijo de AAVCharacter con malla y AnimBP). Vacio = AAVCharacter + malla de respaldo. */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	TSoftClassPtr<AAVCharacter> TestCharacterClass;

	/** Malla usada si el personaje de prueba no tiene malla (necesita PhysicsAsset para ragdoll). */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	TSoftObjectPtr<USkeletalMesh> FallbackCharacterMesh;

	/** AnimInstance usada si la malla no tiene una que derive de UAVCharacterAnimInstance. Vacio = UAVCharacterAnimInstance nativo. */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	TSoftClassPtr<UAnimInstance> FallbackAnimInstanceClass;

	/** Vehiculo de prueba. Vacio = UAVDevToolsSettings::VehicleClasses[DevToolsVehicleId] y si no AAVVehicleBase. */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	TSoftClassPtr<AAVVehicleBase> TestVehicleClass;

	/** Id del vehiculo en UAVDevToolsSettings::VehicleClasses (P18). */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	FName DevToolsVehicleId = TEXT("testcar");

	/** Si falta contenido (vehiculo con malla, PhysicsAsset...), la prueba se marca omitida (aviso) en vez de fallar. */
	UPROPERTY(config, EditAnywhere, Category = "Content")
	bool bSkipWhenContentMissing = true;

	// ---- Rendimiento ----

	UPROPERTY(config, EditAnywhere, Category = "Performance")
	bool bWritePerfReports = true;

	/** Subcarpeta de Saved/ para reportes. */
	UPROPERTY(config, EditAnywhere, Category = "Performance")
	FString PerfReportDirectory = TEXT("AVTests/Perf");

	/** Frame mas largo que esto cuenta como tiron (ms). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1.0"))
	float HitchThresholdMs = 50.f;

	/** Frames iniciales ignorados (spawn, carga de shaders). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0"))
	int32 WarmupFrames = 5;

	/** Cada cuanto se lee la memoria del proceso (s). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.05"))
	float MemorySampleInterval = 0.5f;

	/** Aviso si el FPS promedio de una prueba queda por debajo (0 = sin aviso). PC objetivo: GPU integrada. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0"))
	float WarnBelowAvgFps = 30.f;

	// ---- Mundo de prueba de los specs ----

	/** Paso fijo de los specs que tickean un mundo propio (s). */
	UPROPERTY(config, EditAnywhere, Category = "Specs", meta = (ClampMin = "0.005", ClampMax = "0.05"))
	float SpecWorldTickSeconds = 1.f / 60.f;

	/** Malla del piso que crean los specs. */
	UPROPERTY(config, EditAnywhere, Category = "Specs")
	FSoftObjectPath SpecFloorMesh;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVTestSettings* Get() { return GetDefault<UAVTestSettings>(); }
};
