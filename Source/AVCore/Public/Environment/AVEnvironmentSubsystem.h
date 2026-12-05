// American Vice - estado global de entorno (hora, clima, humedad). Propiedad: arquitecto.
// Lectores: neumaticos P01 (GetSurfaceWetness). Escritores: comandos/cheats P18 (SetTimeOfDayHours, SetWeather).
// Red: el estado es local al mundo. En multijugador SOLO el servidor llama Set*; la replicacion a clientes la hara
// un actor replicado futuro (GameState) que invoque Set* en OnRep. La parte visual (sol, niebla, lluvia) NO esta aca.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AVCoreTypes.h"
#include "AVEnvironmentSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAVOnEnvironmentChanged);

UCLASS()
class AVCORE_API UAVEnvironmentSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintPure, Category = "AV|Environment")
	float GetTimeOfDayHours() const { return TimeOfDayHours; }

	/** Normaliza a [0..24). */
	UFUNCTION(BlueprintCallable, Category = "AV|Environment")
	void SetTimeOfDayHours(float NewHours);

	UFUNCTION(BlueprintPure, Category = "AV|Environment")
	EAVWeather GetWeather() const { return Weather; }

	/** Cambia el clima y la humedad de superficie segun UAVCoreSettings::WeatherSurfaceWetness (salvo override). */
	UFUNCTION(BlueprintCallable, Category = "AV|Environment")
	void SetWeather(EAVWeather NewWeather);

	/** Humedad de superficie [0..1]: 0 seco, 1 empapado. */
	UFUNCTION(BlueprintPure, Category = "AV|Environment")
	float GetSurfaceWetness() const;

	/** Fuerza la humedad (<0 = quitar override). */
	UFUNCTION(BlueprintCallable, Category = "AV|Environment")
	void SetSurfaceWetnessOverride(float Wetness);

	UPROPERTY(BlueprintAssignable, Category = "AV|Environment")
	FAVOnEnvironmentChanged OnEnvironmentChanged;

	/** Atajo C++: nullptr si no hay mundo. */
	static UAVEnvironmentSubsystem* Get(const UObject* WorldContext);

private:
	float TimeOfDayHours = 12.f;
	EAVWeather Weather = EAVWeather::Clear;
	float WeatherWetness = 0.f;
	float WetnessOverride = -1.f;
};
