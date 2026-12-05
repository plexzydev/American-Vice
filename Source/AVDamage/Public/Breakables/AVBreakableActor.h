// American Vice - base de objetos de calle rompibles (P09).
// Red barata: solo se replica BreakState (una vez por cambio, actor dormido el resto del tiempo).
// Cada maquina simula localmente la ruptura (piezas/FX no replicados) en SimulateBreakLocal.
// Danio: SOLO servidor, via IAVDamageable::ApplyImpact (UAVImpactLibrary::ApplyImpactToActor).
// Autos: si el objeto no bloquea vehiculos, el canal Vehicle es Overlap y el servidor rompe al detectar
// un IAVVehicleInterface por encima de VehicleBreakSpeedKmh (frenandolo un poco).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "Interfaces/AVDamageable.h"
#include "AVImpactTypes.h"
#include "Breakables/AVBreakableTypes.h"
#include "AVBreakableActor.generated.h"

class UAVBreakableDefinition;
class UPrimitiveComponent;
class AAVBreakableActor;
struct FHitResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnBreakableStateChanged, AAVBreakableActor*, Breakable, bool, bBroken);

UCLASS(Abstract, Blueprintable)
class AVDAMAGE_API AAVBreakableActor : public AActor, public IAVDamageable
{
	GENERATED_BODY()

public:
	AAVBreakableActor();

	//~ AActor
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** [Autoridad] Rompe el objeto con la causa dada (replica BreakState y simula local). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Breakable")
	void Break(const FAVImpactEvent& Cause);

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	bool IsBroken() const { return BreakState.bBroken; }

	/** [Autoridad] Repone el objeto intacto con salud completa. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Breakable")
	void ResetBreakable();

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	FAVBreakState GetBreakState() const { return BreakState; }

	//~ IAVDamageable (solo servidor)
	virtual FAVDamageResult ApplyImpact(const FAVImpactEvent& Event) override;
	virtual float GetHealth() const override { return Health; }
	virtual float GetMaxHealth() const override;
	virtual bool IsDestroyedOrDead() const override { return IsBroken(); }
	virtual bool CanReceiveDamage() const override { return !IsBroken(); }

	/** Definition o, si falta, la de UAVBreakableSettings o los defaults de codigo. Nunca nulo. */
	const UAVBreakableDefinition* GetEffectiveDefinition() const;

	/** Lo llama UAVBreakableSubsystem al vencer/desalojar una pieza registrada por este actor. Default: destruir el componente. */
	virtual void CleanupDebrisPiece(UPrimitiveComponent* Piece);

	/** Tuning del objeto. Si es nulo se usa UAVBreakableSettings::DefaultDefinition. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Breakable")
	TObjectPtr<UAVBreakableDefinition> Definition;

	/** Ajusta la respuesta al canal Vehicle (Block/Overlap) segun la definicion. Desactivar para usar el perfil del componente tal cual. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Breakable")
	bool bAutoConfigureCollision = true;

	/** Se dispara en cada maquina cuando se aplica visualmente una ruptura o un reset. */
	UPROPERTY(BlueprintAssignable, Category = "AV|Breakable")
	FAVOnBreakableStateChanged OnBreakStateChanged;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_BreakState)
	FAVBreakState BreakState;

	UFUNCTION()
	void OnRep_BreakState();

	/** Simulacion local de la ruptura (cada maquina). Base: FX y sonido. Las subclases agregan piezas/fractura. */
	virtual void SimulateBreakLocal(const FAVBreakState& State);

	/** Vuelve local al estado intacto (borra piezas, restaura malla y colision). */
	virtual void RestoreIntactLocal();

	/** Componente con la colision del objeto intacto (overlap con autos, bloqueo). */
	virtual UPrimitiveComponent* GetIntactCollisionComponent() const { return nullptr; }

	/** Aplica la colision de objeto intacto al componente (canal Vehicle segun la definicion). */
	void ApplyIntactCollision(UPrimitiveComponent* Component) const;

	/** Colision de pieza cosmetica: no bloquea pawns/vehiculos/camara (configurable en settings). */
	static void ConfigureDebrisCollision(UPrimitiveComponent* Component);

	/** true si esta maquina debe crear piezas/FX para este estado (no dedicado, cambio reciente, cerca de la camara local). */
	bool ShouldSimulateDebris(const FAVBreakState& State) const;

	/** Velocidad (cm/s) para una pieza de masa MassKg segun el estado y la definicion. */
	FVector ComputeDebrisVelocity(const FAVBreakState& State, float MassKg, FRandomStream& Stream) const;

	/** Semilla estable por actor y ruptura (piezas parecidas en todas las maquinas). */
	int32 GetDebrisSeed(const FAVBreakState& State) const;

	/** Aplica BreakState al estado visual local (idempotente). */
	void ApplyBreakStateLocal();

	/** Rompe por paso de vehiculo (servidor). */
	void TryBreakFromVehicle(AActor* OtherActor);

	UFUNCTION()
	void HandleIntactBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleIntactHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		FVector NormalImpulse, const FHitResult& Hit);

	/** Salud de gameplay (solo servidor, no replicada). */
	float Health = 0.f;

	/** El estado visual local esta roto. */
	bool bLocallyBroken = false;

	/** Counter de BreakState ya aplicado localmente. */
	uint8 LastAppliedCounter = 0;

	/** Colision original del componente intacto (para restaurar tras romper/volverse pieza). */
	TEnumAsByte<ECollisionEnabled::Type> IntactCollisionEnabled = ECollisionEnabled::QueryAndPhysics;
	TEnumAsByte<ECollisionChannel> IntactObjectType = ECC_WorldDynamic;
	FCollisionResponseContainer IntactResponses;
	bool bIntactCollisionCaptured = false;

	FTimerHandle RespawnTimerHandle;

private:
	void ResolveDefinition();
	float GetServerTimeSeconds() const;

	UPROPERTY(Transient)
	TObjectPtr<const UAVBreakableDefinition> ResolvedDefinition;
};
