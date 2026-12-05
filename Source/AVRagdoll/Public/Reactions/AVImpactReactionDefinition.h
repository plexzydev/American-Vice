// American Vice - P06 Reacciones a impactos: DataAsset de tuning por tipo de personaje.
// El constructor llena defaults utiles para todos los calibres/zonas: el CDO sirve de fallback si falta el asset.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVCoreTypes.h"
#include "Reactions/AVImpactReactionTypes.h"
#include "AVImpactReactionDefinition.generated.h"

class UAnimMontage;

UCLASS(BlueprintType)
class AVRAGDOLL_API UAVImpactReactionDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVImpactReactionDefinition();

	// ---- Balas ----

	/** Reaccion por calibre. Si falta un calibre se usa DefaultBullet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets")
	TMap<EAVCaliber, FAVBulletReactionConfig> Bullets;

	/** Reaccion para calibres sin entrada (y EAVCaliber::None). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets")
	FAVBulletReactionConfig DefaultBullet;

	/** Multiplicador de impulso por zona del cuerpo (default 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets")
	TMap<EAVBodyZone, float> ZoneImpulseMultiplier;

	/** Multiplicador de las probabilidades de tropezar/caer por zona (piernas mas alto). Default 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets")
	TMap<EAVBodyZone, float> ZoneReactionChanceMultiplier;

	/** Acumulacion de impulso de balas: si supera este valor el personaje cae (rafagas). 0 = desactivado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets", meta = (ClampMin = "0.0"))
	float BulletStaggerFallThreshold = 22000.f;

	/** Desde esta fraccion del umbral de acumulacion, tropieza. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BulletStaggerStumbleFraction = 0.6f;

	/** Cuanto impulso acumulado se pierde por segundo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bullets", meta = (ClampMin = "0.0"))
	float BulletStaggerDecayPerSecond = 12000.f;

	// ---- Huesos / zonas ----

	/** Overrides de hueso -> zona (si el esqueleto no es SK_Mannequin). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	TMap<FName, EAVBodyZone> BoneZoneOverrides;

	/** Hueso usado cuando el evento no trae HitBone (explosion, atropello) y raiz para impulsos de cuerpo entero. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName DefaultImpulseBone = TEXT("pelvis");

	/** Masa asumida del cuerpo (kg) para convertir impulso de explosion en velocidad de lanzamiento. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones", meta = (ClampMin = "1.0"))
	float AssumedBodyMassKg = 80.f;

	// ---- Atropellos / explosiones ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VehicleHit")
	FAVVehicleHitReactionConfig VehicleHit;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion")
	FAVExplosionReactionConfig Explosion;

	// ---- Golpes cuerpo a cuerpo ----

	/** Impulso de golpe desde el cual tropieza (kg*cm/s). Debajo: Flinch. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Melee", meta = (ClampMin = "0.0"))
	float MeleeStumbleImpulse = 8000.f;

	/** Impulso de golpe desde el cual cae (bate, golpe cargado). 0 = nunca cae por impulso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Melee", meta = (ClampMin = "0.0"))
	float MeleeFallImpulse = 25000.f;

	/** Duracion de la hit reaction de golpes (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Melee", meta = (ClampMin = "0.0"))
	float MeleeHitReactionDuration = 0.35f;

	/** Impulso usado si el golpe trae Impulse <= 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Melee", meta = (ClampMin = "0.0"))
	float MeleeBaseImpulse = 5000.f;

	// ---- Caidas / choques genericos (cm/s) ----

	/** Velocidad de aterrizaje/choque desde la cual tropieza. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fall", meta = (ClampMin = "0.0"))
	float FallLandingStumbleSpeed = 700.f;

	/** Velocidad de aterrizaje/choque desde la cual cae en ragdoll. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fall", meta = (ClampMin = "0.0"))
	float FallLandingRagdollSpeed = 1100.f;

	// ---- Tropiezo ----

	/** Montajes de tropiezo (slot FullBody). Direccion = hacia donde empuja el impacto, en espacio del personaje. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble")
	TSoftObjectPtr<UAnimMontage> StumbleForward;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble")
	TSoftObjectPtr<UAnimMontage> StumbleBackward;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble")
	TSoftObjectPtr<UAnimMontage> StumbleLeft;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble")
	TSoftObjectPtr<UAnimMontage> StumbleRight;

	/** Velocidad de empuje de la capsula al tropezar (cm/s, servidor + duenio). 0 = sin empuje. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble", meta = (ClampMin = "0.0"))
	float StumblePushSpeed = 250.f;

	/** Multiplicador de fuerza de piernas durante el tropiezo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StumbleLegStrength = 0.3f;

	/** Duracion del tropiezo fisico (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble", meta = (ClampMin = "0.0"))
	float StumbleDuration = 0.8f;

	/** Multiplicador del impulso del hit reaction durante el tropiezo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stumble", meta = (ClampMin = "0.0"))
	float StumbleImpulseScale = 1.5f;

	// ---- Estados persistentes ----

	/** Duracion de Falling antes de recuperarse (<0 = la del perfil de P05). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States")
	float FallStateDuration = -1.f;

	/** Duracion de Unconscious (<0 = la del perfil de P05). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States")
	float KnockoutStateDuration = -1.f;

	// ---- Red / rendimiento ----

	/** Limite de reacciones cosmeticas (Flinch/Stumble) replicadas por segundo y personaje. Fall/Launched/Knockout siempre pasan. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Network", meta = (ClampMin = "0.0"))
	float MaxReactionsPerSecond = 8.f;

	/** Busca la config de bala del calibre (o DefaultBullet). */
	const FAVBulletReactionConfig& GetBulletConfig(EAVCaliber Caliber) const;

	float GetZoneImpulseMultiplier(EAVBodyZone Zone) const;
	float GetZoneReactionChanceMultiplier(EAVBodyZone Zone) const;

	/** Montaje de tropiezo para una direccion de empuje LOCAL del personaje (puede devolver la ruta sin cargar). */
	const TSoftObjectPtr<UAnimMontage>& GetStumbleMontageForLocalDirection(const FVector& LocalPushDirection) const;
};
