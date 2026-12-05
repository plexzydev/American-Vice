// American Vice - P06 Reacciones a impactos: tipos compartidos.
// Todo valor de tuning vive en UAVImpactReactionDefinition (DataAsset); aca solo estructuras con defaults razonables.

#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "AVImpactReactionTypes.generated.h"

/** Resultado de la reaccion fisica decidido por el servidor y replicado a todos. */
UENUM(BlueprintType)
enum class EAVImpactReactionResult : uint8
{
	None,       // sin reaccion visible
	Flinch,     // sacudida parcial (hit reaction local del ragdoll activo)
	Stumble,    // tropiezo: montaje (si hay) + piernas debiles + empuje de capsula
	Fall,       // cae al piso: ragdoll completo
	Launched,   // lanzado (auto/explosion): ragdoll completo con velocidad heredada
	Knockout    // desmayo: ragdoll flojo (Unconscious)
};

/** Reaccion a balas por calibre. */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVBulletReactionConfig
{
	GENERATED_BODY()

	/** Multiplica el impulso del evento (o BaseImpulse si el evento trae 0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0"))
	float ImpulseMultiplier = 1.f;

	/** Duracion de la hit reaction parcial (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0"))
	float HitReactionDuration = 0.3f;

	/** Probabilidad base [0..1] de tropezar (se escala por zona). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StumbleChance = 0.05f;

	/** Probabilidad base [0..1] de caer (se escala por zona). Se evalua antes que StumbleChance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FallChance = 0.f;

	/** Impulso usado si el evento trae Impulse <= 0 (kg*cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0"))
	float BaseImpulse = 3000.f;

	/** Multiplicador temporal de fuerza muscular de la cadena golpeada (1 = sin cambio). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ChainWeakenMultiplier = 0.5f;

	/** Duracion del debilitamiento de la cadena (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bullet", meta = (ClampMin = "0.0"))
	float ChainWeakenDuration = 0.4f;
};

/** Reaccion a atropellos (eventos VehicleHit generados por P08). Velocidades en km/h. */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVVehicleHitReactionConfig
{
	GENERATED_BODY()

	/** Debajo: Flinch. Desde aca: Stumble. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float StumbleSpeedKmh = 8.f;

	/** Desde aca: Fall (ragdoll completo con parte de la velocidad del auto). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float FallSpeedKmh = 18.f;

	/** Desde aca: Launched (lanzado por encima del auto). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float LaunchSpeedKmh = 35.f;

	/** Velocidad de lanzamiento = RelativeSpeed * LaunchImpulseScale (cm/s), limitada por MaxLaunchSpeed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float LaunchImpulseScale = 1.f;

	/** Angulo hacia arriba del lanzamiento (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0", ClampMax = "89.0"))
	float LaunchUpAngleDeg = 25.f;

	/** Velocidad maxima de lanzamiento (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float MaxLaunchSpeed = 2500.f;

	/** En Fall: fraccion de la velocidad relativa que hereda el ragdoll. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float FallVelocityScale = 0.6f;

	/** En Fall: angulo hacia arriba de la velocidad heredada (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0", ClampMax = "89.0"))
	float FallUpAngleDeg = 10.f;

	/** Impulso local extra sobre el hueso golpeado (kg*cm/s por km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VehicleHit", meta = (ClampMin = "0.0"))
	float BoneImpulsePerKmh = 150.f;
};

/** Reaccion a explosiones. Impulsos en kg*cm/s. */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVExplosionReactionConfig
{
	GENERATED_BODY()

	FAVExplosionReactionConfig()
	{
		// Caida lineal: 1 en el centro, 0 en el borde del radio.
		if (FRichCurve* Curve = FalloffByDistance.GetRichCurve())
		{
			Curve->AddKey(0.f, 1.f);
			Curve->AddKey(1.f, 0.f);
		}
	}

	/** Impulso efectivo (tras caida) desde el cual el personaje sale lanzado en ragdoll. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Explosion", meta = (ClampMin = "0.0"))
	float RagdollImpulseThreshold = 20000.f;

	/** Sesgo hacia arriba sumado a la direccion horizontal (0 = horizontal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Explosion", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float UpwardBias = 0.6f;

	/** Multiplicador por distancia. X = distancia / radio (0..1), Y = multiplicador del impulso. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Explosion")
	FRuntimeFloatCurve FalloffByDistance;

	/** Impulso efectivo desde el cual tropieza (debajo: Flinch). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Explosion", meta = (ClampMin = "0.0"))
	float StumbleImpulseThreshold = 6000.f;

	/** Velocidad maxima de lanzamiento (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Explosion", meta = (ClampMin = "0.0"))
	float MaxLaunchSpeed = 2200.f;
};
