// American Vice - ajustes globales del pawn de vehiculo (P03). Project Settings > Game > American Vice Vehicles.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVVehicleSettings.generated.h"

class UAVVehicleDefinition;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Vehicles"))
class AVVEHICLES_API UAVVehicleSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVVehicleSettings();

	/** Definicion usada por vehiculos sin VehicleDefinition. Si tambien falta, se usa UAVVehicleDefinition::GetCodeDefault(). */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles")
	TSoftObjectPtr<UAVVehicleDefinition> DefaultVehicleDefinition;

	/** Intervalo de tick (s) de vehiculos que nadie conduce localmente y sin puertas en movimiento. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float IdleVehicleTickInterval = 0.1f;

	/** Velocidad (km/h) por debajo de la cual un vehiculo sin conductor se considera quieto (tick lento). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0"))
	float IdleSpeedThresholdKmh = 2.f;

	/** Tiempo minimo (s) entre pedidos de salida del conductor (anti-spam del RPC). */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float ExitRequestCooldown = 0.3f;

	/** Tiempo minimo (s) entre cambios de bocina pedidos por el cliente. */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0", UIMax = "1.0"))
	float HornRequestCooldown = 0.05f;

	/** Con la entrada bloqueada (sin conductor / destruido), frenar si se mueve hacia adelante por encima de esta velocidad (km/h). */
	UPROPERTY(config, EditAnywhere, Category = "Driving", meta = (ClampMin = "0.0"))
	float BlockedInputBrakeAboveKmh = 3.f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVVehicleSettings* Get() { return GetDefault<UAVVehicleSettings>(); }
};
