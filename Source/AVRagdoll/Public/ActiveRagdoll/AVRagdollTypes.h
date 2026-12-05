// American Vice - tipos del ragdoll activo (P05).
// Fuerzas por cadena de huesos, perfiles por estado y estado replicado.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVCoreTypes.h"
#include "AVRagdollTypes.generated.h"

/**
 * Fuerza "muscular" de una cadena de huesos. Se traduce a FPhysicalAnimationData (UPhysicalAnimationComponent).
 * Los motores llevan el cuerpo fisico hacia la pose animada: mas fuerza = sigue mas a la animacion.
 */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVRagdollChainStrength
{
	GENERATED_BODY()

	/** Correccion de orientacion hacia la pose animada. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float OrientationStrength = 0.f;

	/** Correccion de velocidad angular. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float AngularVelocityStrength = 0.f;

	/** Correccion de posicion (solo si bIsLocalSimulation = false). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float PositionStrength = 0.f;

	/** Correccion de velocidad lineal (solo si bIsLocalSimulation = false). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float VelocityStrength = 0.f;

	/** Fuerza lineal maxima (0 = sin limite). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float MaxLinearForce = 0.f;

	/** Fuerza angular maxima (0 = sin limite). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float MaxAngularForce = 0.f;

	/** Peso de mezcla fisica de la cadena en ragdoll PARCIAL [0..1]. 0 = la cadena no se simula. En ragdoll completo se ignora (todo 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0", ClampMax = "1"))
	float PhysicsBlendWeight = 1.f;

	/** true = motores en espacio local (relativos al padre, recomendado); false = espacio mundo (usa Position/Velocity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	bool bIsLocalSimulation = true;

	FAVRagdollChainStrength() = default;

	FAVRagdollChainStrength(float InOrientation, float InAngularVelocity, float InBlendWeight, float InMaxAngularForce = 0.f)
		: OrientationStrength(InOrientation)
		, AngularVelocityStrength(InAngularVelocity)
		, MaxAngularForce(InMaxAngularForce)
		, PhysicsBlendWeight(InBlendWeight)
	{
	}
};

/** Perfil de un estado del ragdoll (normal, golpeado, cayendo, inconsciente, muerto...). */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVRagdollStateProfile
{
	GENERATED_BODY()

	/** Fuerza por cadena. Cadena ausente = sin motores (floja) y, en parcial, sin simular. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	TMap<EAVBodyChain, FAVRagdollChainStrength> Chains;

	/** Segundos para pasar de animacion a fisica. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float BlendInTime = 0.1f;

	/** Segundos para volver de fisica a animacion (si no lo hace P07 con su snapshot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float BlendOutTime = 0.25f;

	/** Duracion por defecto del estado (<0 = indefinido; en Falling/Unconscious al vencer se pide recuperacion). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	float DefaultDuration = -1.f;

	/** true = ragdoll completo (pelvis incluida); false = parcial (solo las cadenas con peso > 0, pelvis animada). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	bool bSimulateFullBody = false;

	/** Auto-proteccion: llevar las manos hacia adelante/abajo en la direccion de la caida. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	bool bProtectiveArms = false;

	/** Balance basico: torque hacia la vertical en el cuerpo de equilibrio (pelvis si simula, si no la raiz del torso). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	bool bBalance = false;

	/** Rigidez del balance (aceleracion angular por radian de inclinacion). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0", EditCondition = "bBalance"))
	float BalanceStrength = 0.f;

	/** Segundos en que la fuerza muscular cae a 0 (fatiga). 0 = sin desvanecer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll", meta = (ClampMin = "0"))
	float StrengthFadeTime = 0.f;
};

/** Lista de huesos (raices de una cadena). */
USTRUCT(BlueprintType)
struct AVRAGDOLL_API FAVBoneList
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ragdoll")
	TArray<FName> Bones;

	FAVBoneList() = default;
	FAVBoneList(std::initializer_list<FName> InBones) : Bones(InBones) {}
};

/** Estado persistente replicado (el servidor decide). HitReaction no viaja por aca: es local. */
USTRUCT()
struct AVRAGDOLL_API FAVRagdollNetState
{
	GENERATED_BODY()

	UPROPERTY()
	EAVRagdollState State = EAVRagdollState::Normal;

	/** Velocidad inicial del ragdoll completo (cm/s). */
	UPROPERTY()
	FVector_NetQuantize10 InheritedVelocity = FVector_NetQuantize10(FVector::ZeroVector);

	/** Se incrementa en cada cambio para que re-entrar al mismo estado tambien replique. */
	UPROPERTY()
	uint8 Counter = 0;
};
