// American Vice - ajustes globales del ragdoll activo (Project Settings > Game > American Vice Ragdoll).
// Limites de presupuesto (cuantos ragdolls a la vez), distancias y prioridades.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVRagdollSettings.generated.h"

class UAVRagdollProfile;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Ragdoll"))
class AVRAGDOLL_API UAVRagdollSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVRagdollSettings();

	/** Ragdolls completos simultaneos por maquina (cliente / listen server). 0 = desactivados. */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxFullRagdolls = 6;

	/** Ragdolls parciales (hit reactions fisicas) simultaneos por maquina. 0 = desactivados. */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxPartialRagdolls = 10;

	/** Ragdolls completos simultaneos en servidor dedicado (los usa para que la capsula siga a la pelvis). */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxFullRagdollsDedicatedServer = 24;

	/** Distancia maxima (cm) a la vista local para simular ragdolls de otros (proxies). 0 = sin limite. */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	float MaxSimulationDistance = 6000.f;

	/** Segundos muerto antes de congelar el ragdoll (duerme los cuerpos y libera el cupo). 0 = nunca. */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	float DeadFreezeTime = 8.f;

	/** Si un ragdoll pierde su cupo en movimiento, se congela al quedar en reposo o tras estos segundos. */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	float RevokedFreezeGraceTime = 1.f;

	/** Perfil usado cuando el componente no tiene uno asignado. Si falta, se usan los defaults de codigo. */
	UPROPERTY(config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UAVRagdollProfile> DefaultProfile;

	// ---- Prioridades de presupuesto (mayor = mas importante) ----

	/** Pawn controlado localmente (el jugador de esta maquina). */
	UPROPERTY(config, EditAnywhere, Category = "Priority")
	int32 LocallyControlledPriority = 200;

	/** Pawn de otro jugador. */
	UPROPERTY(config, EditAnywhere, Category = "Priority")
	int32 PlayerPriority = 100;

	/** NPC / sin jugador. */
	UPROPERTY(config, EditAnywhere, Category = "Priority")
	int32 NpcPriority = 0;

	/** Se resta a la prioridad si esta muerto. */
	UPROPERTY(config, EditAnywhere, Category = "Priority", meta = (ClampMin = "0"))
	int32 DeadPriorityPenalty = 50;

	// ---- Tiempos ----

	/** Intervalo de tick del componente mientras hay ragdoll (0 = cada frame; las fuerzas de proteccion/balance lo prefieren). */
	UPROPERTY(config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0"))
	float ActiveTickInterval = 0.f;

	/** Duracion de la hit reaction si nadie la especifica y el perfil tampoco. */
	UPROPERTY(config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0"))
	float FallbackHitReactionDuration = 0.35f;

	/** Cada cuanto el servidor reintenta pedir la recuperacion a P07 si todavia no puede (s). */
	UPROPERTY(config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0.05"))
	float RecoveryRetryInterval = 0.25f;

	/** En Recovering, si P07 no apago la simulacion en este tiempo, se apaga sola (s). */
	UPROPERTY(config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0"))
	float RecoveryStopTimeout = 2.f;

	/** Tiempo que un impulso que llego antes del ragdoll (por red) se guarda para aplicarlo al empezar (s). */
	UPROPERTY(config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0"))
	float PendingImpulseLifetime = 0.35f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVRagdollSettings* Get() { return GetDefault<UAVRagdollSettings>(); }
};
