// American Vice - definicion de danio por vehiculo (P08). Un asset por modelo: /Game/AV/Vehicles/<Nombre>/DA_AV_<Nombre>_Damage.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Curves/CurveFloat.h"
#include "AVCoreTypes.h"
#include "VehicleDamage/AVVehicleDamageTypes.h"
#include "AVVehicleDamageDefinition.generated.h"

class UNiagaraSystem;
class UMaterialInterface;

UCLASS(BlueprintType)
class AVDAMAGE_API UAVVehicleDamageDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVVehicleDamageDefinition();

	// ---- Salud y zonas ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health")
	EAVDeformationMode DeformationMode = EAVDeformationMode::MorphTargets;

	/** Salud global. En 0 el vehiculo se prende fuego (o explota si bBurnWhenHealthDepleted=false). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "1.0"))
	float MaxHealth = 1000.f;

	/** Config por zona. Zonas faltantes usan FAVZoneDamageConfig por defecto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health")
	TMap<EAVVehicleZone, FAVZoneDamageConfig> Zones;

	/** Escala del danio de zona que ademas se resta a la salud global. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "0.0"))
	float GlobalDamageScale = 1.f;

	/** Multiplicador por tipo de impacto (tipo faltante = 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health")
	TMap<EAVImpactType, float> ImpactTypeDamageScale;

	/** Umbral de Z (direccion local normalizada) para considerar techo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RoofDotThreshold = 0.7f;

	/** Fraccion del danio de explosion que reciben las zonas no enfrentadas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplosionSecondaryZoneFraction = 0.4f;

	// ---- Partes, vidrios, ruedas ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Parts")
	TArray<FAVDetachablePartConfig> Parts;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	TArray<FAVGlassConfig> Glass;

	/** Material roto por defecto para todos los vidrios. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	TSoftObjectPtr<UMaterialInterface> BrokenGlassMaterial;

	/** FX local al romperse un vidrio (opcional). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	TSoftObjectPtr<UNiagaraSystem> GlassShatterFX;

	/** Probabilidad de que una bala en la zona rompa un vidrio sin hueso asignado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BulletGlassBreakChance = 0.5f;

	/** Distancia (cm) del impacto al hueso del vidrio para considerarlo golpeado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass", meta = (ClampMin = "0.0"))
	float GlassHitRadius = 60.f;

	/** Ruedas pinchables. Vacio = wheel_fl, wheel_fr, wheel_rl, wheel_rr (defaults de P03) hasta InNumWheels. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	TArray<FAVWheelDamageConfig> Wheels;

	/** Distancia (cm) del impacto al hueso de la rueda para considerarla golpeada. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels", meta = (ClampMin = "0.0"))
	float WheelHitRadius = 45.f;

	/** Probabilidad de pinchazo de cada rueda dentro del radio de una explosion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplosionPunctureChance = 0.5f;

	// ---- Motor ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Engine")
	EAVVehicleZone EngineZone = EAVVehicleZone::Front;

	/** X = salud normalizada de la zona motor [0..1], Y = multiplicador de potencia [0..1]. Vacia = fallback lineal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Engine")
	FRuntimeFloatCurve EnginePowerByHealth;

	/** Fallback sin curva: potencia = Lerp(MinEnginePowerFallback, 1, clamp(salud*2)). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Engine", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinEnginePowerFallback = 0.3f;

	// ---- Choques ----

	/** Velocidad de cierre minima (cm/s) para que un choque haga danio. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float MinImpactSpeedForDamage = 300.f;

	/** X = velocidad de cierre (km/h), Y = danio. Vacia = (kmh - minimo) * CollisionDamagePerKmhFallback. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision")
	FRuntimeFloatCurve CollisionDamageBySpeed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float CollisionDamagePerKmhFallback = 3.f;

	/** Velocidad relativa minima (cm/s) para generar VehicleHit contra algo que no es vehiculo (peatones, rompibles). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float PedestrianHitMinSpeed = 150.f;

	/** X = velocidad relativa (km/h), Y = danio que recibe el atropellado. Vacia = kmh * PedestrianDamagePerKmhFallback. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision")
	FRuntimeFloatCurve PedestrianDamageBySpeed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float PedestrianDamagePerKmhFallback = 1.5f;

	/** Impulso del VehicleHit = velocidad relativa (cm/s) * esta masa (kg). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float PedestrianImpulseMassKg = 80.f;

	/** Escala del danio propio al chocar contra un Pawn (atropello). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision", meta = (ClampMin = "0.0"))
	float PedestrianSelfDamageScale = 0.1f;

	// ---- Deformacion ----

	/** Velocidad de interpolacion visual de la deformacion (0 = instantaneo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deformation", meta = (ClampMin = "0.0"))
	float DeformInterpSpeed = 8.f;

	// ---- Humo / fuego / explosion ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	TSoftObjectPtr<UNiagaraSystem> SmokeFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	TSoftObjectPtr<UNiagaraSystem> FireFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	TSoftObjectPtr<UNiagaraSystem> ExplosionFX;

	/** Socket/hueso del motor para humo/fuego. Si no existe se usa EngineFXOffset relativo a la malla. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	FName EngineFXSocket = TEXT("engine_fx");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	FVector EngineFXOffset = FVector(160.f, 0.f, 70.f);

	/** Material aplicado a todos los slots al explotar (chatarra quemada). Vacio = sin cambio. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	TSoftObjectPtr<UMaterialInterface> DestroyedMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SmokeBelowEngineHealth = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FireBelowEngineHealth = 0.15f;

	/** Segundos en llamas antes de explotar (<=0 explota de inmediato). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	float FireTimeToExplode = 8.f;

	/** Con salud global en 0: true = se prende fuego, false = explota en el acto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX")
	bool bBurnWhenHealthDepleted = true;

	/** Segundos que la chatarra sigue en llamas tras explotar (despues solo humo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FX", meta = (ClampMin = "0.0"))
	float WreckFireDuration = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0"))
	float ExplosionDamage = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0"))
	float ExplosionRadius = 800.f;

	/** Impulso (kg*cm/s) en el centro; cae lineal con la distancia. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0"))
	float ExplosionImpulse = 250000.f;

	/** Atenuacion minima por distancia dentro del radio. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplosionMinFalloff = 0.15f;

	/** Un trace por objetivo: si hay algo en el medio se escala por ExplosionOccludedScale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion")
	bool bExplosionChecksLineOfSight = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplosionOccludedScale = 0.35f;

	/** Cambio de velocidad hacia arriba (cm/s) del propio vehiculo al explotar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0"))
	float ExplosionSelfLaunchSpeed = 450.f;

	/** Giro aleatorio maximo (grados/s) del propio vehiculo al explotar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Explosion", meta = (ClampMin = "0.0"))
	float ExplosionSelfSpinDeg = 60.f;

	// ---- Helpers ----

	/** Config de zona (default estatico si falta). */
	const FAVZoneDamageConfig& GetZoneConfig(EAVVehicleZone Zone) const;

	float GetImpactTypeScale(EAVImpactType Type) const;
};
