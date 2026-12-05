// American Vice - P04 Red de vehiculos: ajustes globales (Project Settings > Game > American Vice Vehicle Network).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVVehicleNetSettings.generated.h"

class UAVVehicleNetDefinition;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Vehicle Network"))
class AVVEHICLES_API UAVVehicleNetSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVVehicleNetSettings();

	/** Definicion usada por vehiculos sin NetDefinition propia. Si falta, se usan los defaults de codigo. */
	UPROPERTY(config, EditAnywhere, Category = "Definition")
	TSoftObjectPtr<UAVVehicleNetDefinition> DefaultNetDefinition;

	// ---- Frecuencia adaptativa / relevancia (servidor) ----

	/** Cada cuanto (s) el servidor recalcula la frecuencia de red de cada vehiculo. */
	UPROPERTY(config, EditAnywhere, Category = "Server", meta = (ClampMin = "0.05", Units = "s"))
	float AdaptiveUpdateInterval = 0.5f;

	/** Apagar si un Replication Graph / Iris maneja la frecuencia por conexion. */
	UPROPERTY(config, EditAnywhere, Category = "Server")
	bool bEnableAdaptiveFrequency = true;

	/** Aplicar RelevancyDistance como NetCullDistanceSquared del actor. */
	UPROPERTY(config, EditAnywhere, Category = "Server")
	bool bApplyRelevancyDistance = true;

	/** Intervalo (s) del chequeo barato de "despertar" (vehiculo quieto que empieza a moverse -> ForceNetUpdate). */
	UPROPERTY(config, EditAnywhere, Category = "Server", meta = (ClampMin = "0.02", Units = "s"))
	float ServerWakeCheckInterval = 0.1f;

	// ---- Clientes ----

	/** Intervalo (s) de medicion de error / snap de proxies simulados cuando corrige el motor. */
	UPROPERTY(config, EditAnywhere, Category = "Client", meta = (ClampMin = "0.0", Units = "s"))
	float ProxyCheckInterval = 0.05f;

	/** Intervalo (s) de medicion de error del vehiculo que conduce el jugador local. */
	UPROPERTY(config, EditAnywhere, Category = "Client", meta = (ClampMin = "0.0", Units = "s"))
	float AutonomousCheckInterval = 0.1f;

	// ---- Entrada del conductor (modo sin Physics Prediction) ----

	/**
	 * Chaos envia ServerUpdateState (RPC reliable) en CADA tick del cliente que conduce si Physics Prediction esta apagado.
	 * Con esto P04 lo limita: solo se envia si la entrada cambio (con tasa maxima) o como keep-alive.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Input")
	bool bRateLimitLegacyInputRPC = true;

	/** Tasa maxima (Hz) de envio de entrada al servidor. */
	UPROPERTY(config, EditAnywhere, Category = "Input", meta = (ClampMin = "5.0", ClampMax = "120.0"))
	float MaxInputSendRateHz = 30.f;

	/** Cambio minimo de un eje para considerar que la entrada cambio. */
	UPROPERTY(config, EditAnywhere, Category = "Input", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float InputSendThreshold = 0.02f;

	/** Reenvio forzado (s) aunque la entrada no cambie. */
	UPROPERTY(config, EditAnywhere, Category = "Input", meta = (ClampMin = "0.05", Units = "s"))
	float InputKeepAliveInterval = 0.5f;

	/** El servidor rechaza (desconecta) entradas con |valor| mayor a esto o no finitas: solo valores absurdos. */
	UPROPERTY(config, EditAnywhere, Category = "Input", meta = (ClampMin = "1.0"))
	float InputValidationTolerance = 1.5f;

	/** Marcha maxima absoluta aceptada desde el cliente. */
	UPROPERTY(config, EditAnywhere, Category = "Input", meta = (ClampMin = "1"))
	int32 MaxAbsGear = 16;

	/** Logs Verbose de cambios de frecuencia/modo (LogAVVehicleNet). */
	UPROPERTY(config, EditAnywhere, Category = "Debug")
	bool bLogNetChanges = false;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVVehicleNetSettings* Get() { return GetDefault<UAVVehicleNetSettings>(); }
};
