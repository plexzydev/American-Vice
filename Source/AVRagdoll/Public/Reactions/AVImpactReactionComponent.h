// American Vice - P06 Reacciones fisicas a impactos (balas por calibre/zona, golpes, explosiones, atropellos).
// Red: el SERVIDOR recibe el impacto (UAVImpactLibrary::ApplyImpactToActor -> ReceiveImpact), decide el resultado,
// aplica los estados persistentes via P05 (RequestRagdollState / StartFullRagdoll, que replican) y manda
// MulticastImpactReaction (unreliable). Cada maquina simula el impulso/flinch/tropiezo localmente.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Interfaces/AVImpactReceiver.h"
#include "AVImpactTypes.h"
#include "Reactions/AVImpactReactionTypes.h"
#include "AVImpactReactionComponent.generated.h"

class UAVImpactReactionDefinition;
class UAVActiveRagdollComponent;
class UAVHealthComponent;
class UAnimMontage;
class USkeletalMeshComponent;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnImpactReaction, const FAVImpactEvent&, Event, EAVImpactReactionResult, Result);

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVRAGDOLL_API UAVImpactReactionComponent : public UActorComponent, public IAVImpactReceiver
{
	GENERATED_BODY()

public:
	UAVImpactReactionComponent();

	// ---- IAVImpactReceiver ----
	/** [Servidor] Decide la reaccion, aplica estados persistentes y replica el evento. */
	virtual void ReceiveImpact(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult) override;
	/** false dentro de un vehiculo (IAVVehicleOccupantInterface::GetVehicleState()==InVehicle) o si esta desactivado. */
	virtual bool CanReactToImpact(const FAVImpactEvent& Event) const override;

	/**
	 * Decide y simula un impacto en ESTA maquina (pruebas/cheats). En autoridad tambien aplica los estados
	 * persistentes (que replican); no envia el multicast.
	 */
	UFUNCTION(BlueprintCallable, Category = "AV|Impact Reaction")
	EAVImpactReactionResult SimulateImpactLocal(const FAVImpactEvent& Event);

	/** Zona del cuerpo de un hueso: overrides de la definicion o heuristica de AVCore. */
	UFUNCTION(BlueprintPure, Category = "AV|Impact Reaction")
	EAVBodyZone ResolveBodyZone(FName BoneName) const;

	/** Activa/desactiva las reacciones (cinematicas, etc). Solo afecta a esta maquina; en servidor corta todo. */
	UFUNCTION(BlueprintCallable, Category = "AV|Impact Reaction")
	void SetReactionsEnabled(bool bEnabled) { bReactionsEnabled = bEnabled; }

	UFUNCTION(BlueprintPure, Category = "AV|Impact Reaction")
	bool AreReactionsEnabled() const { return bReactionsEnabled; }

	/** Definicion efectiva (propia, settings o defaults de codigo). Nunca nula. */
	const UAVImpactReactionDefinition* GetEffectiveDefinition() const;

	/** Ultimo resultado simulado en esta maquina (debug / pruebas). */
	UFUNCTION(BlueprintPure, Category = "AV|Impact Reaction")
	EAVImpactReactionResult GetLastReactionResult() const { return LastResult; }

	/** Se dispara en CADA maquina al simular una reaccion (servidor incluido). */
	UPROPERTY(BlueprintAssignable, Category = "AV|Impact Reaction")
	FAVOnImpactReaction OnImpactReaction;

	/** Tuning de este personaje. Si es nulo: UAVImpactReactionSettings::DefaultDefinition, y si no, defaults de codigo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Impact Reaction")
	TObjectPtr<UAVImpactReactionDefinition> Definition;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Evento replicado a todas las maquinas relevantes; cada una simula localmente. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastImpactReaction(const FAVImpactEvent& Event, EAVImpactReactionResult Result);

private:
	/** Datos derivados del evento (deterministas: cada maquina los recalcula igual). */
	struct FReactionParams
	{
		EAVBodyZone Zone = EAVBodyZone::None;
		FName Bone = NAME_None;
		FVector BoneImpulse = FVector::ZeroVector;      // impulso local sobre el hueso (kg*cm/s)
		FVector LaunchVelocity = FVector::ZeroVector;   // velocidad heredada para Fall/Launched (cm/s)
		FVector PushDirection = FVector::ForwardVector; // direccion horizontal del empuje (mundo)
		float Magnitude = 0.f;                          // magnitud para decidir: impulso efectivo, km/h o cm/s segun tipo
		float HitReactionDuration = 0.3f;
		float ChainWeakenMultiplier = 1.f;
		float ChainWeakenDuration = 0.f;
	};

	/** Impulso pendiente hasta que el ragdoll completo este activo en esta maquina. */
	struct FPendingImpulse
	{
		FName Bone = NAME_None;
		FVector Impulse = FVector::ZeroVector;
		FVector DeadLaunchVelocity = FVector::ZeroVector;  // solo si el cuerpo esta muerto (P05 no hereda velocidad en Dead)
		double ExpireTime = 0.0;
	};

	/** Limpia/recorta valores absurdos del evento. */
	FAVImpactEvent SanitizeEvent(const FAVImpactEvent& Event) const;
	/** Calcula zona, hueso, impulsos y velocidades (sin azar). */
	FReactionParams ComputeParams(const FAVImpactEvent& Event, const UAVImpactReactionDefinition& Def) const;
	/** [Autoridad] Decide el resultado (puede usar azar y acumulacion de balas). */
	EAVImpactReactionResult DecideResult(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult, const FReactionParams& Params,
		const UAVImpactReactionDefinition& Def);
	/** [Autoridad] Estados persistentes via P05 (replican por si mismos). */
	void ApplyAuthorityState(EAVImpactReactionResult Result, const FReactionParams& Params, bool bKilled, const UAVImpactReactionDefinition& Def);
	/** Simulacion local (cada maquina). */
	void SimulateReactionLocal(const FAVImpactEvent& Event, EAVImpactReactionResult Result);

	void PlayFlinch(const FReactionParams& Params);
	void PlayStumble(const FAVImpactEvent& Event, const FReactionParams& Params, const UAVImpactReactionDefinition& Def, bool bCosmetic);
	void QueueFullRagdollImpulse(EAVImpactReactionResult Result, const FReactionParams& Params);
	bool TryApplyPendingImpulse();

	bool ShouldSimulateCosmetics(float MaxDistance) const;
	bool IsOwnerDead() const;
	bool IsFullRagdollResult(EAVImpactReactionResult Result) const;
	/** Consume un cupo de reaccion cosmetica replicada (limite MaxReactionsPerSecond). */
	bool ConsumeReactionBudget(const UAVImpactReactionDefinition& Def);

	void CacheComponents();
	void RequestMontageLoad(const UAVImpactReactionDefinition& Def);
	USkeletalMeshComponent* GetOwnerMesh() const;
	double GetWorldTime() const;

	UPROPERTY(Transient)
	TObjectPtr<UAVImpactReactionDefinition> ResolvedSettingsDefinition;

	TWeakObjectPtr<UAVActiveRagdollComponent> CachedRagdoll;
	TWeakObjectPtr<UAVHealthComponent> CachedHealth;
	TSharedPtr<FStreamableHandle> MontageLoadHandle;

	TOptional<FPendingImpulse> PendingImpulse;

	/** Acumulacion de impulso de balas (solo autoridad). */
	float BulletStaggerAccumulator = 0.f;
	double LastStaggerUpdateTime = 0.0;

	/** Ventana del limitador de reacciones (solo autoridad). */
	double ReactionWindowStart = 0.0;
	int32 ReactionsInWindow = 0;

	EAVImpactReactionResult LastResult = EAVImpactReactionResult::None;
	bool bReactionsEnabled = true;
	mutable bool bWarnedMissingDefinition = false;
};
