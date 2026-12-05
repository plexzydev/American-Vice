// American Vice - ajustes globales de AVCore (Project Settings > Game > American Vice Core). Propiedad: arquitecto.
// Cada paquete tiene SUS PROPIOS UDeveloperSettings para sus limites (ej. UAVRagdollSettings de P05).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVCoreTypes.h"
#include "AVCoreSettings.generated.h"

class UAVInputConfig;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Core"))
class AVCORE_API UAVCoreSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVCoreSettings();

	/** Config de entrada usada por personaje, vehiculos y bot cuando el actor no tiene una propia. */
	UPROPERTY(config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UAVInputConfig> DefaultInputConfig;

	/** Si no hay asset, construir uno en codigo (recomendado para pruebas y bots). */
	UPROPERTY(config, EditAnywhere, Category = "Input")
	bool bUseCodeDefaultInputWhenMissing = true;

	/** Humedad de superficie [0..1] por clima (la leen los neumaticos P01). */
	UPROPERTY(config, EditAnywhere, Category = "Environment")
	TMap<EAVWeather, float> WeatherSurfaceWetness;

	/** Hora inicial del dia [0..24). */
	UPROPERTY(config, EditAnywhere, Category = "Environment", meta = (ClampMin = "0.0", ClampMax = "23.99"))
	float DefaultTimeOfDayHours = 12.f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVCoreSettings* Get() { return GetDefault<UAVCoreSettings>(); }
};
