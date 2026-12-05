// American Vice - ajustes globales del danio de vehiculos (Project Settings > Game > American Vice Vehicle Damage). P08.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVVehicleDamageSettings.generated.h"

class UAVVehicleDamageDefinition;
class AAVDetachedPartActor;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Vehicle Damage"))
class AVDAMAGE_API UAVVehicleDamageSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVVehicleDamageSettings();

	/** Maximo de partes sueltas simultaneas por mundo (se destruye la mas vieja). */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "0"))
	int32 MaxDetachedParts = 12;

	/** Vida por defecto (s) de una parte suelta. */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "1.0"))
	float DefaultPartLifetime = 20.f;

	/** Maximo de vehiculos con humo/fuego visibles a la vez en esta maquina. */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "0"))
	int32 MaxActiveVehicleFX = 16;

	/** Maximo de actores afectados por una explosion. */
	UPROPERTY(config, EditAnywhere, Category = "Limits", meta = (ClampMin = "1"))
	int32 MaxExplosionTargets = 32;

	/** Cooldown (s) entre danios por choque del mismo vehiculo. */
	UPROPERTY(config, EditAnywhere, Category = "Collision", meta = (ClampMin = "0.0"))
	float CollisionDamageCooldown = 0.2f;

	/** Cooldown (s) por actor para reenviar VehicleHit (atropellos). */
	UPROPERTY(config, EditAnywhere, Category = "Collision", meta = (ClampMin = "0.0"))
	float ImpactForwardCooldownPerActor = 0.5f;

	/** Tambien detecta atropellos por overlap (si la capsula del Pawn solapa el canal Vehicle). Activa overlaps en la malla (servidor). */
	UPROPERTY(config, EditAnywhere, Category = "Collision")
	bool bDetectPedestrianOverlaps = true;

	/** Intervalo (s) de muestreo de velocidad en servidor (velocidad previa al choque). */
	UPROPERTY(config, EditAnywhere, Category = "Collision", meta = (ClampMin = "0.0"))
	float ServerVelocitySampleInterval = 0.033f;

	/** Definicion usada cuando el vehiculo no tiene una. */
	UPROPERTY(config, EditAnywhere, Category = "Defaults")
	TSoftObjectPtr<UAVVehicleDamageDefinition> DefaultDamageDefinition;

	/** Clase de parte suelta (vacio = AAVDetachedPartActor). Permite un BP con sonido/efectos. */
	UPROPERTY(config, EditAnywhere, Category = "Defaults")
	TSoftClassPtr<AAVDetachedPartActor> DetachedPartClass;

	/** Distancia (cm) maxima al espectador local para soltar partes fisicas (mas lejos solo se ocultan). */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic", meta = (ClampMin = "0.0"))
	float DetachedPartSpawnMaxDistance = 7000.f;

	/** Distancia (cm) maxima al espectador local para humo/fuego/vidrios/explosion. 0 = sin limite. */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic", meta = (ClampMin = "0.0"))
	float FXCullDistance = 12000.f;

	/** Las partes sueltas chocan con vehiculos (mas caro y puede trabar autos). */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic")
	bool bDetachedPartsCollideWithVehicles = false;

	/** Intervalo (s) del tick visual (interpolacion de deformacion). */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic", meta = (ClampMin = "0.0"))
	float VisualTickInterval = 0.05f;

	/** Intervalo (s) de chequeo de distancia de FX. */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic", meta = (ClampMin = "0.05"))
	float FXCullCheckInterval = 0.5f;

	/** Antiguedad maxima (s) de la explosion para mostrar su FX (evita explosiones al entrar en relevancia). */
	UPROPERTY(config, EditAnywhere, Category = "Cosmetic", meta = (ClampMin = "0.0"))
	float ExplosionFXMaxAge = 2.f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVVehicleDamageSettings* Get() { return GetDefault<UAVVehicleDamageSettings>(); }
};
