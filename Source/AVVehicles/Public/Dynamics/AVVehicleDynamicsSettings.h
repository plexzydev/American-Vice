// American Vice - P02: ajustes globales de dinamica de vehiculos (Project Settings > Game > American Vice Vehicle Dynamics).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVVehicleDynamicsSettings.generated.h"

class UAVVehicleDynamicsDefinition;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Vehicle Dynamics"))
class AVVEHICLES_API UAVVehicleDynamicsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVVehicleDynamicsSettings();

	/** Definicion usada cuando el vehiculo no trae una. Si tambien falta, se usan los defaults de codigo. */
	UPROPERTY(config, EditAnywhere, Category = "Dynamics")
	TSoftObjectPtr<UAVVehicleDynamicsDefinition> DefaultDynamicsDefinition;

	/** Intervalo de tick (s) donde se simula (servidor y conductor local). 0 = cada frame (recomendado). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float ActiveTickInterval = 0.f;

	/** Intervalo de tick (s) en proxies simulados: solo estado (volcado, ruedas en piso), sin fuerzas. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.02"))
	float SimulatedProxyTickInterval = 0.25f;

	/** Intervalo de tick (s) con el cuerpo dormido y derecho (autos estacionados). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.05"))
	float SleepingTickInterval = 0.5f;

	/** Permitir que el conductor (cliente) active/desactive el auto-enderezado de su vehiculo via RPC. */
	UPROPERTY(config, EditAnywhere, Category = "Network")
	bool bAllowClientAutoRightToggle = true;

	/** Permitir que el conductor (cliente) pida enderezar via RPC (con cooldown de la definicion). */
	UPROPERTY(config, EditAnywhere, Category = "Network")
	bool bAllowClientAutoRightRequest = true;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVVehicleDynamicsSettings* Get() { return GetDefault<UAVVehicleDynamicsSettings>(); }
};
