// American Vice - rompible liviano sin Chaos Destruction (P09): postes, cajas, hidrantes, cercas.
// Al romper: oculta la malla y suelta piezas de malla estatica (locales), o vuelve dinamica la malla entera.

#pragma once

#include "CoreMinimal.h"
#include "Breakables/AVBreakableActor.h"
#include "AVBreakableSimpleActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UStaticMesh;

UCLASS(Blueprintable)
class AVDAMAGE_API AAVBreakableSimpleActor : public AAVBreakableActor
{
	GENERATED_BODY()

public:
	AAVBreakableSimpleActor();

	virtual void PostInitializeComponents() override;

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	UStaticMeshComponent* GetMeshComponent() const;

	virtual void CleanupDebrisPiece(UPrimitiveComponent* Piece) override;

protected:
	virtual void SimulateBreakLocal(const FAVBreakState& State) override;
	virtual void RestoreIntactLocal() override;
	virtual UPrimitiveComponent* GetIntactCollisionComponent() const override;

	/** Oculta la malla intacta y le quita la colision. */
	void HideIntactMesh();

	/** Crea una pieza local fisica. nullptr si falla. */
	UStaticMeshComponent* SpawnPiece(UStaticMesh* PieceMesh, const FTransform& WorldTransform, const FAVBreakState& State, FRandomStream& Stream);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Breakable")
	TObjectPtr<USceneComponent> SceneRoot;

	/** Malla intacta (asignar en el BP o la instancia). Necesita colision simple si usa bBecomeDynamicWhole. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Breakable")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** Piezas locales vivas (no replicadas). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SpawnedPieces;

	/** Transform relativo original de la malla (para reponer tras volverse dinamica). */
	FTransform MeshInitialRelativeTransform = FTransform::Identity;

	/** La malla entera esta simulando como pieza. */
	bool bWholeMeshDynamic = false;
};
