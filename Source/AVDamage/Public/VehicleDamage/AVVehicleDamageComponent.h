// American Vice - danio de vehiculos por zonas (P08).
// Servidor: recibe impactos (IAVDamageable), detecta choques de la malla y es el UNICO generador de eventos VehicleHit.
// Red: un solo struct replicado (FAVVehicleDamageNetState). Cada maquina aplica visuales localmente (morphs/huesos,
// vidrios, partes sueltas como AAVDetachedPartActor locales, humo/fuego/explosion). No depende de Chaos Vehicles.
// Los delegados se disparan en servidor y clientes (los clientes desde el OnRep); quien escuche y cambie estado de
// gameplay debe chequear autoridad.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "Engine/TimerHandle.h"
#include "Interfaces/AVDamageable.h"
#include "VehicleDamage/AVVehicleDamageTypes.h"
#include "AVVehicleDamageComponent.generated.h"

class AActor;
class UPrimitiveComponent;
class USkeletalMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UMaterialInterface;
class UAVVehicleDamageDefinition;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehiclePartDetached, FName, PartId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnWheelPunctured, int32, WheelIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnVehicleZoneDamaged, EAVVehicleZone, Zone, float, HealthNormalized);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleDestroyed, AActor*, Vehicle);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnVehicleRepaired, AActor*, Vehicle);

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVDAMAGE_API UAVVehicleDamageComponent : public UActorComponent, public IAVDamageable
{
	GENERATED_BODY()

public:
	UAVVehicleDamageComponent();

	/**
	 * Inicializa (o reinicializa) con la definicion, la malla del vehiculo y la cantidad de ruedas de Chaos.
	 * Definicion nula -> UAVVehicleDamageSettings::DefaultDamageDefinition -> defaults de codigo.
	 * Llamar en todas las maquinas (P03 lo hace en BeginPlay). En servidor reinicia la salud si cambia la definicion.
	 */
	void InitializeDamage(const UAVVehicleDamageDefinition* InDefinition, USkeletalMeshComponent* InMesh, int32 InNumWheels);

	// ---- IAVDamageable (solo servidor) ----
	virtual FAVDamageResult ApplyImpact(const FAVImpactEvent& Event) override;
	virtual float GetHealth() const override;
	virtual float GetMaxHealth() const override;
	virtual bool IsDestroyedOrDead() const override;
	virtual bool CanReceiveDamage() const override;

	// ---- Consultas (todas las maquinas) ----
	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	float GetHealthNormalized() const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	float GetZoneHealthNormalized(EAVVehicleZone Zone) const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	float GetEngineHealthNormalized() const;

	/** [0..1] P03 lo aplica a SetMaxEngineTorque. 0 si esta destruido. */
	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	float GetEnginePowerMultiplier() const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	bool IsWheelPunctured(int32 WheelIndex) const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	bool IsPartDetached(FName PartId) const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	bool IsGlassBroken(FName GlassId) const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	bool IsVehicleDestroyed() const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	bool IsBurning() const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	EAVVehicleFireState GetFireState() const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	int32 GetNumWheels() const { return NumWheels; }

	/** Definicion activa (asset o default de codigo). */
	const UAVVehicleDamageDefinition* GetDamageDefinition() const;

	/** Zona de danio para un punto en mundo. */
	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	EAVVehicleZone GetZoneForWorldLocation(const FVector& WorldLocation) const;

	// ---- Deformacion por huesos (modo BoneDisplacement): el AnimBP del vehiculo lee esto en el EventGraph ----
	/** Offset en espacio de componente (cm) para un hueso; cero si no se deforma. Usar con Transform (Modify) Bone (Add to Existing). */
	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	FVector GetBoneDisplacement(FName BoneName) const;

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	void GetBoneDisplacements(TArray<FName>& OutBones, TArray<FVector>& OutOffsets) const;

	// ---- Acciones (solo servidor) ----
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void RepairAll();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void Explode(AActor* InstigatorActor);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void PunctureWheel(int32 WheelIndex);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void DetachPart(FName PartId);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void BreakGlass(FName GlassId);

	/** Danio directo a una zona (cheats/tests). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void ApplyZoneDamage(EAVVehicleZone Zone, float Damage, AActor* InstigatorActor);

	/** Invulnerable (cheat god / escenas). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|VehicleDamage")
	void SetInvulnerable(bool bInInvulnerable) { bInvulnerable = bInInvulnerable; }

	// ---- Eventos ----
	UPROPERTY(BlueprintAssignable, Category = "AV|VehicleDamage")
	FAVOnVehiclePartDetached OnPartDetached;

	UPROPERTY(BlueprintAssignable, Category = "AV|VehicleDamage")
	FAVOnWheelPunctured OnWheelPunctured;

	UPROPERTY(BlueprintAssignable, Category = "AV|VehicleDamage")
	FAVOnVehicleZoneDamaged OnZoneDamaged;

	UPROPERTY(BlueprintAssignable, Category = "AV|VehicleDamage")
	FAVOnVehicleDestroyed OnVehicleDestroyed;

	UPROPERTY(BlueprintAssignable, Category = "AV|VehicleDamage")
	FAVOnVehicleRepaired OnVehicleRepaired;

	// ---- UActorComponent ----
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	UFUNCTION()
	void OnRep_DamageState();

	UFUNCTION()
	void OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnMeshBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Estado replicado (unica fuente de verdad). */
	UPROPERTY(ReplicatedUsing = OnRep_DamageState)
	FAVVehicleDamageNetState DamageState;

private:
	// ---- Servidor ----
	bool HasAuthorityOwner() const;
	FAVVehicleDamageNetState MakePristineState() const;
	/** Resta salud a una zona y a la global (sin commit). Devuelve el danio global aplicado. */
	float DamageZoneInternal(EAVVehicleZone Zone, float ZoneDamage, AActor* InstigatorActor);
	/** Umbrales: partes, fuego, destruccion. Devuelve true si hay que explotar ya. */
	bool EvaluateThresholds();
	/** Replica y aplica localmente; explota si hace falta. */
	void CommitState(bool bExplodeNow);
	void OnFireTimerExpired();
	void ApplyExplosionToSurroundings(AActor* InstigatorActor);
	bool TryBreakGlassFromBullet(EAVVehicleZone Zone, const FAVImpactEvent& Event);
	void BreakGlassInZone(EAVVehicleZone Zone, float ZoneDamage);
	void TryPunctureFromBullet(const FAVImpactEvent& Event);
	void TryPunctureFromExplosion(const FAVImpactEvent& Event);
	void ForwardVehicleHit(AActor* OtherActor, const FVector& RelativeVelocity, const FVector& Location, FName HitBone);
	float ComputeCollisionDamage(float ClosingSpeedCmS) const;
	AActor* GetDriverInstigator() const;
	double GetServerTimeSeconds() const;
	void BindMeshEvents();
	void UnbindMeshEvents();
	FVector GetCurrentVelocity() const;

	// ---- Comun ----
	int32 FindPartIndex(FName PartId) const;
	int32 FindGlassIndex(FName GlassId) const;
	float GetZoneHealthRaw(EAVVehicleZone Zone) const;
	float GetZoneMaxHealth(EAVVehicleZone Zone) const;
	float ComputeEnginePower() const;
	FVector GetWorldCenter() const;
	FVector GetBoneOrCenterLocation(FName BoneName) const;
	bool HasBone(FName BoneName) const;

	// ---- Visuales locales ----
	bool ShouldRunVisuals() const;
	void HandleStateChanged(bool bInitial);
	void RestoreAllVisuals();
	void UpdateDeformationTargets(bool bSnap);
	void ApplyDeformation();
	void ApplyGlassBroken(int32 GlassIndex, bool bPlayFX);
	void ApplyPartDetached(int32 PartIndex, bool bSpawnPhysicsPart);
	void ApplyDestroyedVisuals(bool bPlayExplosionFX);
	void SetSlotMaterial(int32 SlotIndex, UMaterialInterface* Material);
	void UpdateEffects();
	void SetEffectActive(TObjectPtr<UNiagaraComponent>& Comp, const TSoftObjectPtr<UNiagaraSystem>& System, bool bActive);
	void SpawnOneShotFX(const TSoftObjectPtr<UNiagaraSystem>& System, const FVector& Location);
	bool GetLocalViewLocation(FVector& OutLocation) const;
	bool IsNearLocalView(const FVector& Location, float MaxDistance) const;
	void PreloadCosmeticAssets();
	void UpdateTickState();

	/** Definicion activa (asset o default de codigo). */
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleDamageDefinition> Definition;

	/** Definicion creada en codigo cuando no hay asset. */
	UPROPERTY(Transient)
	TObjectPtr<UAVVehicleDamageDefinition> RuntimeDefaultDefinition;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> OwnerMesh;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> SmokeComponent;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> FireComponent;

	/** Materiales originales de los slots que cambiamos (para reparar). */
	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UMaterialInterface>> OriginalSlotMaterials;

	/** Ultimo estado aplicado localmente (para detectar cambios). */
	FAVVehicleDamageNetState LastAppliedState;

	TArray<FAVWheelDamageConfig> ResolvedWheels;
	int32 NumWheels = 0;

	/** Caja local de la malla (para normalizar la direccion de impacto). */
	FVector LocalBoundsCenter = FVector::ZeroVector;
	FVector LocalBoundsExtent = FVector(230.f, 95.f, 75.f);
	float CachedMass = 1500.f;
	float CachedEnginePower = 1.f;

	// Servidor
	FVector LastSampledVelocity = FVector::ZeroVector;
	double LastCollisionDamageTime = -1000.0;
	TMap<TWeakObjectPtr<AActor>, double> ForwardCooldowns;
	TWeakObjectPtr<AActor> LastDamageInstigator;
	FTimerHandle FireTimerHandle;

	// Visual
	float CurrentDeform[AVVehicleDamage::NumZones] = {};
	float TargetDeform[AVVehicleDamage::NumZones] = {};
	TMap<FName, FVector> BoneDisplacements;
	float FXCheckAccumulator = 0.f;
	TSharedPtr<FStreamableHandle> CosmeticPreloadHandle;

	bool bInitialized = false;
	bool bReceivedRepState = false;
	bool bInvulnerable = false;
	bool bDeformInterpolating = false;
	bool bWantsEffects = false;
	bool bHasFXSlot = false;
	bool bMeshEventsBound = false;
	bool bDestroyedMaterialApplied = false;
};
