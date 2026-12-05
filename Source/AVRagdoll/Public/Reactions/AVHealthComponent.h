// American Vice - P06 Salud del personaje (IAVDamageable). Solo el servidor modifica la salud; se replica a todos.
// Al morir: IAVRagdollInterface::RequestRagdollState(Dead). Knockout (un golpe >= umbral) lo resuelve
// UAVImpactReactionComponent si existe; si no, este componente pide Unconscious.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Interfaces/AVDamageable.h"
#include "AVCoreTypes.h"
#include "AVImpactTypes.h"
#include "AVHealthComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnHealthChanged, float, NewHealth, float, Delta);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnDeath, AActor*, Killer);

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVRAGDOLL_API UAVHealthComponent : public UActorComponent, public IAVDamageable
{
	GENERATED_BODY()

public:
	UAVHealthComponent();

	// ---- IAVDamageable (solo servidor) ----
	virtual FAVDamageResult ApplyImpact(const FAVImpactEvent& Event) override;
	virtual float GetHealth() const override { return Health; }
	virtual float GetMaxHealth() const override { return MaxHealth; }
	virtual bool IsDestroyedOrDead() const override { return Health <= 0.f; }
	virtual bool CanReceiveDamage() const override;

	UFUNCTION(BlueprintPure, Category = "AV|Health")
	float GetHealthNormalized() const;

	/** Vivo y por debajo de WoundedThresholdNormalized. */
	UFUNCTION(BlueprintPure, Category = "AV|Health")
	bool IsWounded() const;

	/** 0 sano .. 1 casi muerto (P10/P11). 0 por encima del umbral de herido, 1 muerto. */
	UFUNCTION(BlueprintPure, Category = "AV|Health")
	float GetWoundedAmount() const;

	UFUNCTION(BlueprintPure, Category = "AV|Health")
	bool IsDead() const { return Health <= 0.f; }

	UFUNCTION(BlueprintPure, Category = "AV|Health")
	bool IsInvulnerable() const { return bInvulnerable; }

	/** [Autoridad] Fija la salud (<=0 mata, >0 desde muerto revive). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Health")
	void SetHealth(float NewHealth);

	/** [Autoridad] Salud completa y pide levantarse al ragdoll (P05 -> P07). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Health")
	void Revive();

	/** [Autoridad] Cheat god (P18). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Health")
	void SetInvulnerable(bool bInInvulnerable);

	/** true si un golpe con este danio aplicado provoca knockout (umbral > 0). */
	UFUNCTION(BlueprintPure, Category = "AV|Health")
	bool IsKnockoutDamage(float AppliedDamage) const;

	/** Multiplicador de danio de una zona (default 1). */
	UFUNCTION(BlueprintPure, Category = "AV|Health")
	float GetZoneDamageMultiplier(EAVBodyZone Zone) const;

	/** Quien dio el golpe final (replicado). */
	UFUNCTION(BlueprintPure, Category = "AV|Health")
	AActor* GetLastKiller() const { return LastKiller; }

	UPROPERTY(BlueprintAssignable, Category = "AV|Health")
	FAVOnHealthChanged OnHealthChanged;

	/** En servidor al morir y en clientes al replicar la muerte. */
	UPROPERTY(BlueprintAssignable, Category = "AV|Health")
	FAVOnDeath OnDeath;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "AV|Health", meta = (ClampMin = "1.0"))
	float MaxHealth = 100.f;

	/** Multiplicador de danio por zona (balas y golpes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health")
	TMap<EAVBodyZone, float> ZoneDamageMultiplier;

	/** Multiplicador de danio por tipo de impacto (default 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health")
	TMap<EAVImpactType, float> ImpactTypeDamageMultiplier;

	/** Danio aplicado en un solo golpe desde el cual queda inconsciente. 0 = sin knockout. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health", meta = (ClampMin = "0.0"))
	float KnockoutDamageThreshold = 45.f;

	/** Tipos que pueden provocar knockout (las balas normalmente no). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health")
	TArray<EAVImpactType> KnockoutImpactTypes;

	/** Debajo de esta salud normalizada el personaje esta herido. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float WoundedThresholdNormalized = 0.4f;

	/** Atropello sin danio en el evento: danio por km/h sobre VehicleHitMinSpeedKmh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback", meta = (ClampMin = "0.0"))
	float VehicleHitDamagePerKmh = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback", meta = (ClampMin = "0.0"))
	float VehicleHitMinSpeedKmh = 10.f;

	/** Caida/choque sin danio en el evento: danio por cm/s sobre FallDamageMinSpeed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback", meta = (ClampMin = "0.0"))
	float FallDamagePerSpeed = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback", meta = (ClampMin = "0.0"))
	float FallDamageMinSpeed = 1000.f;

	/** Atenua el danio de explosion por distancia al centro (lineal hasta el radio). Desactivar si el emisor ya atenua. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback")
	bool bApplyExplosionFalloff = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health|Fallback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplosionMinDamageFraction = 0.1f;

	/** Danio maximo aceptado por evento (validacion de servidor). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Health", meta = (ClampMin = "0.0"))
	float MaxDamagePerEvent = 10000.f;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Health(float OldHealth);

	UPROPERTY(ReplicatedUsing = OnRep_Health, VisibleInstanceOnly, Category = "AV|Health")
	float Health = 100.f;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "AV|Health")
	bool bInvulnerable = false;

	UPROPERTY(Replicated)
	TObjectPtr<AActor> LastKiller;

private:
	float ComputeDamage(const FAVImpactEvent& Event, EAVBodyZone Zone) const;
	/** [Autoridad] Cambia la salud, dispara eventos y estados de ragdoll. */
	void SetHealthInternal(float NewHealth, AActor* Killer);
	void HandleDeath(AActor* Killer);
	void HandleRevive();
};
