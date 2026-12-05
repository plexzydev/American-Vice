// American Vice - ajustes globales de rompibles (Project Settings > Game > American Vice Breakables). P09.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVBreakableSettings.generated.h"

class UAVBreakableDefinition;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Breakables"))
class AVDAMAGE_API UAVBreakableSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVBreakableSettings();

	// ---- Limites (por maquina; las piezas son locales) ----

	/** Maximo de piezas fisicas activas a la vez (piezas simples + objetos enteros dinamicos). */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "0"))
	int32 MaxActivePieces = 150;

	/** Maximo de Geometry Collections rotas simulando a la vez. Pasado el limite se oculta sin simular. */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "0"))
	int32 MaxActiveGeometryCollections = 6;

	/** Maximo de piezas por ruptura individual. */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "0"))
	int32 MaxPiecesPerBreak = 12;

	/** Si se llega al limite, se eliminan las piezas mas viejas para dejar lugar a las nuevas. */
	UPROPERTY(config, EditAnywhere, Category = "Limits")
	bool bEvictOldestWhenFull = true;

	// ---- Limpieza ----

	/** Vida por defecto de las piezas (s) cuando la definicion no la indica. */
	UPROPERTY(config, EditAnywhere, Category = "Cleanup", meta = (ClampMin = "0.5"))
	float DefaultDebrisLifetime = 15.f;

	/** Distancia (cm) desde la camara local mas alla de la cual no se crean piezas/FX y se borran las existentes. */
	UPROPERTY(config, EditAnywhere, Category = "Cleanup", meta = (ClampMin = "0.0"))
	float DebrisCullDistance = 8000.f;

	/** Intervalo (s) del barrido de limpieza del subsistema. */
	UPROPERTY(config, EditAnywhere, Category = "Cleanup", meta = (ClampMin = "0.05"))
	float CleanupInterval = 0.25f;

	// ---- Colision de piezas (cosmeticas: por defecto no afectan gameplay) ----

	UPROPERTY(config, EditAnywhere, Category = "Debris")
	bool bDebrisCollidesWithPawns = false;

	UPROPERTY(config, EditAnywhere, Category = "Debris")
	bool bDebrisCollidesWithVehicles = false;

	UPROPERTY(config, EditAnywhere, Category = "Debris")
	bool bDebrisCastShadows = false;

	// ---- Red ----

	/** Cambios mas viejos que esto (s) al llegar a un cliente no reproducen FX ni piezas (late join / relevancia). */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0"))
	float LateJoinEffectsWindowSeconds = 2.f;

	/** Distancia de relevancia de red (cm) de los rompibles. */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "1000.0"))
	float NetCullDistance = 15000.f;

	/** Frecuencia de red (Hz). Son dormidos: solo importa en el envio puntual tras romper/reponer. */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.1"))
	float NetUpdateFrequency = 2.f;

	// ---- Datos ----

	/** Definicion usada por actores sin Definition. Si falta, se usan los defaults de codigo de UAVBreakableDefinition. */
	UPROPERTY(config, EditAnywhere, Category = "Data")
	TSoftObjectPtr<UAVBreakableDefinition> DefaultDefinition;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVBreakableSettings* Get() { return GetDefault<UAVBreakableSettings>(); }
};
