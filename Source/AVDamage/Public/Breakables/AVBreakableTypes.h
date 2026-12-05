// American Vice - tipos compartidos de objetos rompibles (P09).

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVBreakableTypes.generated.h"

/** Como se rompe un objeto: liviano (piezas de malla estatica) o con Chaos Destruction (Geometry Collection). */
UENUM(BlueprintType)
enum class EAVBreakableMode : uint8
{
	Simple,
	GeometryCollection
};

/**
 * Estado replicado de ruptura. Es lo UNICO que replica un rompible.
 * Las piezas se simulan localmente en cada maquina a partir de estos datos.
 */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVBreakState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	bool bBroken = false;

	/** Punto de impacto que causo la ruptura (mundo). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	FVector_NetQuantize ImpactLocation = FVector_NetQuantize(0.0, 0.0, 0.0);

	/** Direccion normalizada del empuje sobre las piezas. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	FVector_NetQuantizeNormal ImpulseDirection = FVector_NetQuantizeNormal(0.0, 0.0, 1.0);

	/** Magnitud del impulso de la causa (kg*cm/s). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	float ImpulseStrength = 0.f;

	/** Cambia en cada ruptura/reset: permite detectar ciclos romper-reset-romper entre dos actualizaciones. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	uint8 Counter = 0;

	/** Tiempo de servidor del ultimo cambio. Los clientes que llegan tarde (o entran en relevancia) no reproducen FX ni piezas viejas. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Breakable")
	float ServerTime = 0.f;
};
