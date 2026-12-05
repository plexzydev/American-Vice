// American Vice - P07 Recuperacion: tipos compartidos (facing y estado replicado de la recuperacion).

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVRecoveryTypes.generated.h"

/** Orientacion del cuerpo en el piso al empezar a levantarse. */
UENUM(BlueprintType)
enum class EAVRagdollFacing : uint8
{
	FaceUp,    // boca arriba (pecho hacia el cielo)
	FaceDown   // boca abajo (pecho hacia el piso)
};

/**
 * Estado de recuperacion que decide el servidor y replica a todos.
 * Cada inicio incrementa Counter, asi los clientes detectan una recuperacion nueva aunque los demas campos coincidan.
 */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVRecoveryNetState
{
	GENERATED_BODY()

	/** true mientras el personaje se esta levantando. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	bool bRecovering = false;

	/** Boca arriba / abajo (elige el montaje). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	EAVRagdollFacing Facing = EAVRagdollFacing::FaceUp;

	/** Ubicacion final de la capsula (centro) calculada por el servidor. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	FVector_NetQuantize10 FinalLocation = FVector_NetQuantize10(0.0, 0.0, 0.0);

	/** Yaw final del actor (grados). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	float FinalYaw = 0.f;

	/** Se incrementa en cada recuperacion iniciada por el servidor. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	uint8 Counter = 0;

	/** Tiempo de servidor en que empezo (para que quien entra tarde salte a la posicion correcta del montaje). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Recovery")
	float StartServerTime = 0.f;
};
