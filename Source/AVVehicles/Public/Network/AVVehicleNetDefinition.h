// American Vice - P04 Red de vehiculos: definicion de red por vehiculo (DataAsset).
// Todo el tuning de replicacion de un vehiculo vive aca; si falta el asset se usan los defaults del CDO.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "AVVehicleNetDefinition.generated.h"

class UNetworkPhysicsSettingsDataAsset;

/**
 * Parametros de red de un vehiculo.
 * - Modo de replicacion fisica (servidor / conductor local / proxies).
 * - Frecuencia de red adaptativa por distancia al jugador mas cercano y velocidad.
 * - Relevancia por distancia (NetCullDistanceSquared estandar: compatible con Replication Graph / Iris).
 * - Suavizado y correccion de proxies simulados.
 */
UCLASS(BlueprintType)
class AVVEHICLES_API UAVVehicleNetDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVVehicleNetDefinition();

	// ---------------- Modo de replicacion fisica ----------------

	/**
	 * Modo de replicacion fisica del vehiculo (servidor y base para clientes).
	 * Resimulation requiere Project Settings > Physics > Physics Prediction activado; si no lo esta se usa PredictiveInterpolation.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Replication")
	EPhysicsReplicationMode ReplicationMode = EPhysicsReplicationMode::PredictiveInterpolation;

	/**
	 * Modo usado por el cliente que CONDUCE el vehiculo (proxy autonomo) cuando ReplicationMode no es Resimulation.
	 * Default = simula localmente con su propia entrada (prediccion) y recibe correcciones suaves del servidor.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Replication")
	EPhysicsReplicationMode AutonomousProxyReplicationMode = EPhysicsReplicationMode::Default;

	/** Si true, los proxies simulados usan SimulatedProxyReplicationMode en vez de ReplicationMode. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Replication")
	bool bOverrideSimulatedProxyMode = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Replication", meta = (EditCondition = "bOverrideSimulatedProxyMode"))
	EPhysicsReplicationMode SimulatedProxyReplicationMode = EPhysicsReplicationMode::PredictiveInterpolation;

	/**
	 * Ajustes finos opcionales de la replicacion fisica del motor (tiempos de correccion, softsnap, resim...).
	 * Si se asigna y el actor no tiene ya un UNetworkPhysicsSettingsComponent, P04 lo crea en runtime con este asset.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Replication")
	TObjectPtr<UNetworkPhysicsSettingsDataAsset> PhysicsNetworkSettings = nullptr;

	// ---------------- Frecuencia adaptativa (servidor) ----------------

	/** Frecuencia minima (Hz) para vehiculos en movimiento lejos de todos los jugadores. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.5", UIMin = "0.5"))
	float MinNetUpdateFrequency = 5.f;

	/** Frecuencia maxima (Hz) cerca de jugadores / a alta velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "1.0", UIMin = "1.0"))
	float MaxNetUpdateFrequency = 30.f;

	/** Hasta esta distancia (cm) al jugador mas cercano se usa la frecuencia maxima. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.0", Units = "cm"))
	float FullRateDistance = 3000.f;

	/** Desde esta distancia (cm) se usa la frecuencia minima. Entre ambas se interpola linealmente. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.0", Units = "cm"))
	float MinRateDistance = 15000.f;

	/** Frecuencia (Hz) de un vehiculo quieto y sin jugadores a bordo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.1", UIMin = "0.1"))
	float IdleNetUpdateFrequency = 2.f;

	/** Velocidad (cm/s) por debajo de la cual un vehiculo sin jugadores se considera quieto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.0"))
	float IdleSpeedThreshold = 50.f;

	/** Velocidad (km/h) a partir de la cual no se reduce la frecuencia por velocidad baja. 0 = sin efecto de velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.0"))
	float SpeedForFullRateKmh = 60.f;

	/** Escala de frecuencia a velocidad muy baja (se interpola hasta 1 en SpeedForFullRateKmh). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float LowSpeedRateScale = 0.5f;

	/** Piso de frecuencia (Hz) si un jugador va a bordo (sus correcciones necesitan tasa alta). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.0"))
	float OccupiedMinNetUpdateFrequency = 20.f;

	/** Prioridad de red del actor (NetPriority). Mayor = mas probable que entre en un frame saturado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Frequency", meta = (ClampMin = "0.1"))
	float NetPriority = 2.f;

	// ---------------- Relevancia ----------------

	/** Distancia (cm) maxima de relevancia (se aplica como NetCullDistanceSquared del actor). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Relevancy", meta = (ClampMin = "1000.0", Units = "cm"))
	float RelevancyDistance = 25000.f;

	/** El vehiculo siempre es relevante para sus ocupantes, aunque la regla por defecto diga que no. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Relevancy")
	bool bAlwaysRelevantToOccupants = true;

	// ---------------- Proxies simulados (clientes) ----------------

	/**
	 * Si true, los proxies simulados desactivan la replicacion fisica del motor (modo None) y P04 los corrige
	 * con un suavizado exponencial propio hacia el estado replicado extrapolado (barato y estable con tasas bajas).
	 * Si false, la correccion la hace el motor con el modo elegido y P04 solo mide el error y aplica snap duro.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy")
	bool bUseAVProxySmoothing = false;

	/** Velocidad (1/s) del suavizado propio. Mayor = converge mas rapido (y se nota mas). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy", meta = (ClampMin = "0.1", UIMin = "0.1"))
	float ProxySmoothingSpeed = 8.f;

	/** Error (cm) a partir del cual el proxy se teletransporta al estado del servidor en vez de suavizar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy", meta = (ClampMin = "10.0", Units = "cm"))
	float MaxSmoothingCorrection = 500.f;

	/** Aplicar snap duro a proxies con error > MaxSmoothingCorrection tambien cuando corrige el motor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy")
	bool bHardSnapLargeProxyErrors = true;

	/** Tiempo maximo (s) que se extrapola el ultimo estado recibido con su velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy", meta = (ClampMin = "0.0", ClampMax = "1.0", Units = "s"))
	float ProxyMaxExtrapolationTime = 0.25f;

	/** Error (cm) por debajo del cual el suavizado propio no toca el cuerpo (evita despertar cuerpos dormidos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Net|Proxy", meta = (ClampMin = "0.0", Units = "cm"))
	float ProxySmoothingDeadZone = 2.f;
};
