// American Vice - P18: ajustes del servidor de comandos local y de la consola de trucos.
// Project Settings > Game > American Vice Dev Tools. Todo dato vive aca (puertos, alias, limites), nada fijo en codigo.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVDevToolsSettings.generated.h"

class APawn;
class UWorld;
class UAVBotSequence;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Dev Tools"))
class AVTESTING_API UAVDevToolsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVDevToolsSettings();

	// ---------------- Servidor de comandos ----------------

	/** Habilita el servidor HTTP local de comandos (solo builds no-shipping). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server")
	bool bEnableCommandServer = true;

	/** Puerto base. Se escucha solo en loopback (ini: [HTTPServer.Listeners] DefaultBindAddress=127.0.0.1). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server", meta = (ClampMin = "1024", ClampMax = "65535"))
	int32 CommandServerPort = 30080;

	/** Si el puerto esta ocupado (ej. varias instancias PIE), probar Port+1 .. Port+N-1. */
	UPROPERTY(config, EditAnywhere, Category = "Command Server", meta = (ClampMin = "1", ClampMax = "32"))
	int32 MaxPortAttempts = 4;

	/** Arrancar tambien en Play In Editor. */
	UPROPERTY(config, EditAnywhere, Category = "Command Server")
	bool bStartInPIE = true;

	/** Rechaza pedidos con cabecera Origin o Host no-loopback (protege contra paginas web y DNS rebinding). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Security")
	bool bRejectBrowserRequests = true;

	/** Token opcional: si no esta vacio, cada pedido debe traer la cabecera X-AV-Token con este valor. */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Security")
	FString AuthToken;

	/** Permite el comando "exec" (consola arbitraria). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Security")
	bool bAllowExecCommand = true;

	/** Tamanio maximo del cuerpo de un pedido (bytes). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Limits", meta = (ClampMin = "1024"))
	int32 MaxRequestBodyBytes = 65536;

	/** Pedidos simultaneos esperando respuesta (los demas se rechazan con 429). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Limits", meta = (ClampMin = "1"))
	int32 MaxPendingRequests = 32;

	/** Segundos maximos para que un comando responda (las operaciones largas devuelven un job). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Limits", meta = (ClampMin = "1.0"))
	float CommandTimeoutSeconds = 30.f;

	/** Jobs terminados que se guardan para job_status. */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Limits", meta = (ClampMin = "1"))
	int32 MaxJobHistory = 32;

	/** Tiempo maximo de una carga de mapa antes de marcar el job como fallido. */
	UPROPERTY(config, EditAnywhere, Category = "Command Server|Limits", meta = (ClampMin = "5.0"))
	float MapLoadTimeoutSeconds = 120.f;

	/** Escribe Saved/AVCommandServer/Server_<Port>.json con el puerto real (para que los agentes lo descubran). */
	UPROPERTY(config, EditAnywhere, Category = "Command Server")
	bool bWriteServerInfoFile = true;

	// ---------------- Datos de pruebas ----------------

	/** Id -> clase de vehiculo para spawn_vehicle / AVSpawnVehicle. "base" = AAVVehicleBase puro si no esta en el mapa. */
	UPROPERTY(config, EditAnywhere, Category = "Data")
	TMap<FName, TSoftClassPtr<APawn>> VehicleClasses;

	/** Id -> secuencia de bot (P17) para run_bot / AVRunBot. */
	UPROPERTY(config, EditAnywhere, Category = "Data")
	TMap<FName, TSoftObjectPtr<UAVBotSequence>> BotSequences;

	/** Alias -> mapa para load_map. */
	UPROPERTY(config, EditAnywhere, Category = "Data")
	TMap<FName, TSoftObjectPtr<UWorld>> MapAliases;

	// ---------------- Capturas ----------------

	/** Carpeta de capturas: relativa a Saved/ o absoluta. */
	UPROPERTY(config, EditAnywhere, Category = "Screenshots")
	FString ScreenshotDirectory = TEXT("AVScreenshots");

	/** Lado maximo permitido al redimensionar una captura. */
	UPROPERTY(config, EditAnywhere, Category = "Screenshots", meta = (ClampMin = "64", ClampMax = "8192"))
	int32 MaxScreenshotDimension = 4096;

	/** Segundos maximos esperando que el viewport procese la captura. */
	UPROPERTY(config, EditAnywhere, Category = "Screenshots", meta = (ClampMin = "1.0"))
	float ScreenshotTimeoutSeconds = 10.f;

	/** Capturas en cola como maximo. */
	UPROPERTY(config, EditAnywhere, Category = "Screenshots", meta = (ClampMin = "1"))
	int32 MaxQueuedScreenshots = 4;

	// ---------------- Spawn de vehiculos ----------------

	/** Vehiculos de debug vivos por mundo; al pasar el limite se destruye el mas viejo (PC modesta). */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles", meta = (ClampMin = "1"))
	int32 MaxDevSpawnedVehicles = 8;

	/** Distancia delante del jugador cuando no se pasa ubicacion (cm). */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles", meta = (ClampMin = "100.0"))
	float VehicleSpawnDistance = 600.f;

	/** Altura sobre el piso al spawnear (cm). */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles", meta = (ClampMin = "0.0"))
	float VehicleSpawnHeightOffset = 60.f;

	/** Distancia del trace vertical para apoyar el vehiculo en el piso (cm). */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles", meta = (ClampMin = "100.0"))
	float VehicleSpawnTraceDistance = 3000.f;

	/** Radio para buscar un vehiculo cercano cuando el jugador va a pie (repair/explode/assist), cm. */
	UPROPERTY(config, EditAnywhere, Category = "Vehicles", meta = (ClampMin = "0.0"))
	float NearbyVehicleRadius = 1500.f;

	// ---------------- Trucos ----------------

	/** Habilita el cheat manager del jugador local automaticamente (PIE, standalone, cliente). */
	UPROPERTY(config, EditAnywhere, Category = "Cheats")
	bool bAutoEnableCheats = true;

	/** En servidores de desarrollo, habilita cheats tambien para jugadores remotos (necesario para reenviar trucos al servidor). */
	UPROPERTY(config, EditAnywhere, Category = "Cheats")
	bool bAutoEnableCheatsForRemotePlayers = false;

	/** Danio que aplica AVImpact (0 = solo reaccion fisica). */
	UPROPERTY(config, EditAnywhere, Category = "Cheats", meta = (ClampMin = "0.0"))
	float CheatImpactDamage = 0.f;

	/** Suavizado exponencial del FPS reportado (0..1, mas alto = mas reactivo). */
	UPROPERTY(config, EditAnywhere, Category = "Stats", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float FpsSmoothingFactor = 0.1f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVDevToolsSettings* Get() { return GetDefault<UAVDevToolsSettings>(); }
};
