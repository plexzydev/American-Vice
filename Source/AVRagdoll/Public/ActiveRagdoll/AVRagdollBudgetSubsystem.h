// American Vice - presupuesto de ragdolls por mundo (cada maquina tiene el suyo: es local, no se replica).
// Limita ragdolls completos y parciales simultaneos; puede expulsar al de menor prioridad / mas lejano a la vista.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AVRagdollBudgetSubsystem.generated.h"

class UAVActiveRagdollComponent;

/** Cupo ocupado (interno). */
struct FAVRagdollBudgetSlot
{
	TWeakObjectPtr<UAVActiveRagdollComponent> Component;
	int32 Priority = 0;
	double StartTime = 0.0;
};

UCLASS()
class AVRAGDOLL_API UAVRagdollBudgetSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/**
	 * Pide un cupo de ragdoll completo. Si no hay, expulsa al de menor prioridad (o igual prioridad y mas lejos de la vista).
	 * Si el pedido ya tenia cupo parcial, lo convierte. Devuelve false si no hay lugar.
	 */
	bool RequestFullRagdollSlot(UAVActiveRagdollComponent* Requester, int32 Priority);

	/** Pide un cupo parcial (hit reaction fisica). Puede expulsar a un parcial mas lejano. Si ya tiene cupo completo, true. */
	bool RequestPartialSlot(UAVActiveRagdollComponent* Requester);

	/** Libera cualquier cupo del componente. */
	void ReleaseSlot(UAVActiveRagdollComponent* Requester);

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll")
	int32 GetActiveFullRagdolls() const;

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll")
	int32 GetActivePartialRagdolls() const;

	bool HasFullSlot(const UAVActiveRagdollComponent* Component) const;
	bool HasPartialSlot(const UAVActiveRagdollComponent* Component) const;

	/** Limite de completos para esta maquina (dedicado usa su propio valor). */
	int32 GetMaxFullRagdolls() const;
	int32 GetMaxPartialRagdolls() const;

	/** Distancia^2 a la vista local mas cercana. <0 si no hay vistas locales (servidor dedicado). */
	float GetNearestViewDistanceSquared(const FVector& Location) const;

	/** true si un ragdoll en Location esta dentro de MaxSimulationDistance (o no hay vistas / sin limite). */
	bool IsWithinSimulationDistance(const FVector& Location) const;

	static UAVRagdollBudgetSubsystem* Get(const UObject* WorldContextObject);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<FAVRagdollBudgetSlot> FullSlots;
	TArray<FAVRagdollBudgetSlot> PartialSlots;

	/** Quita entradas de componentes destruidos. */
	void CompactSlots();

	/** Ubicaciones de vista de los jugadores locales de esta maquina. */
	void GatherViewLocations(TArray<FVector, TInlineAllocator<4>>& OutLocations) const;

	/** Distancia^2 de un componente a la vista mas cercana (0 si no hay vistas). */
	static float ComputeViewDistanceSq(const UAVActiveRagdollComponent* Component, const TArray<FVector, TInlineAllocator<4>>& Views);

	/** Indice del peor candidato a expulsar que pierde contra (Priority, DistSq); INDEX_NONE si ninguno. */
	static int32 FindEvictionCandidate(const TArray<FAVRagdollBudgetSlot>& Slots, int32 Priority, float RequesterDistSq,
		const TArray<FVector, TInlineAllocator<4>>& Views, bool bUsePriority);
};
