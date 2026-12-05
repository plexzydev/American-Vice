// American Vice - rompible con Chaos Destruction (P09): vidrieras, muros.
// La Geometry Collection queda cinematica (quieta, sin danio por colision local) hasta que el servidor la rompe;
// entonces cada cliente la fractura localmente (sin replicacion de Chaos). En servidor dedicado solo se apaga la colision.

#pragma once

#include "CoreMinimal.h"
#include "Breakables/AVBreakableActor.h"
#include "AVBreakableGeometryCollectionActor.generated.h"

class UGeometryCollectionComponent;

UCLASS(Blueprintable)
class AVDAMAGE_API AAVBreakableGeometryCollectionActor : public AAVBreakableActor
{
	GENERATED_BODY()

public:
	AAVBreakableGeometryCollectionActor();

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	UGeometryCollectionComponent* GetGeometryCollectionComponent() const;

	virtual void CleanupDebrisPiece(UPrimitiveComponent* Piece) override;

protected:
	virtual void SimulateBreakLocal(const FAVBreakState& State) override;
	virtual void RestoreIntactLocal() override;
	virtual UPrimitiveComponent* GetIntactCollisionComponent() const override;

	/** Oculta la coleccion y le quita la colision (sin simular). */
	void HideGeometryCollection();

	/** Geometry Collection (asignar RestCollection en el BP o la instancia). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|Breakable")
	TObjectPtr<UGeometryCollectionComponent> GeometryCollection;

	/** Factor sobre el radio de los bounds para el empuje radial de las piezas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Breakable", meta = (ClampMin = "0.1"))
	float RadialImpulseRadiusScale = 1.5f;

	/** Fraccion de la velocidad de las piezas aplicada como empuje radial desde el impacto (el resto es direccional). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Breakable", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RadialImpulseFraction = 0.35f;

	/** La coleccion esta simulando la fractura. */
	bool bFractureActive = false;
};
