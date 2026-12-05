// American Vice - tipos de traversal (P12): resultado de deteccion, configuracion por accion y estado replicado.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVCoreTypes.h"
#include "AVTraversalTypes.generated.h"

class UAnimMontage;

/**
 * Resultado de detectar un obstaculo delante del personaje.
 * Todas las posiciones en espacio mundo y a nivel de pies (lo que espera el motion warping en la raiz).
 * Viaja por red (cliente -> servidor y servidor -> proxies), por eso usa vectores cuantizados.
 */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVTraversalCheckResult
{
	GENERATED_BODY()

	/** Accion elegida (None = no hay traversal posible). */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	EAVTraversalType Type = EAVTraversalType::None;

	/** Borde superior frontal del obstaculo (en DropDown: el borde del piso desde donde se baja). */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	FVector_NetQuantize FrontLedgeLocation = FVector_NetQuantize(FVector::ZeroVector);

	/** Normal horizontal de la cara frontal (apunta hacia el personaje). */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	FVector_NetQuantizeNormal FrontLedgeNormal = FVector_NetQuantizeNormal(FVector::ZeroVector);

	/** Borde superior trasero (solo si bHasBackLedge). */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	FVector_NetQuantize BackLedgeLocation = FVector_NetQuantize(FVector::ZeroVector);

	/** Piso detras del obstaculo / piso de abajo en DropDown (solo si bHasBackFloor). */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	FVector_NetQuantize BackFloorLocation = FVector_NetQuantize(FVector::ZeroVector);

	/** Altura del obstaculo sobre los pies (en DropDown: altura de la caida). cm. */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	float ObstacleHeight = 0.f;

	/** Profundidad del obstaculo (sin borde trasero = distancia de sondeo maxima). cm. */
	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	float ObstacleDepth = 0.f;

	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	bool bHasBackLedge = false;

	UPROPERTY(BlueprintReadWrite, Category = "AV|Traversal")
	bool bHasBackFloor = false;

	bool IsValid() const;

	/** Direccion de avance horizontal (opuesta a la normal frontal). */
	FVector GetTraversalForward() const;
};

/** Configuracion de una accion de traversal (fila del UAVTraversalDefinition). */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVTraversalActionConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	EAVTraversalType Type = EAVTraversalType::None;

	/** Rango de altura del obstaculo (DropDown: altura de caida). cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MinHeight = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MaxHeight = 125.f;

	/** Rango de profundidad. Para trepar a algo "profundo" (muro/plataforma) usar MaxDepth grande. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MinDepth = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MaxDepth = 100000.f;

	/** Distancia maxima entre la superficie de la capsula y el borde frontal. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MaxApproachDistance = 75.f;

	/** Velocidad horizontal minima para permitir la accion (0 = parado vale). cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0"))
	float MinApproachSpeed = 0.f;

	/** Exige piso detras (saltar valla) o abajo (DropDown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	bool bRequiresBackFloor = false;

	/** Se permite en el aire (ej. agarrarse a un muro alto al caer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	bool bAllowedInAir = false;

	/** Montaje con root motion y ventanas de Motion Warping (TraversalBegin / TraversalMiddle / TraversalLand), slot FullBody. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	TSoftObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0.1"))
	float PlayRate = 1.f;

	/** Duracion del movimiento procedural (root motion source) si no hay montaje. s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal", meta = (ClampMin = "0.05"))
	float FallbackDuration = 0.6f;
};

/** Estado replicado: el contador cambia en cada traversal nuevo para que los proxies lo reproduzcan una vez. */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVTraversalNetState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AV|Traversal")
	FAVTraversalCheckResult Result;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Traversal")
	uint8 Counter = 0;
};
