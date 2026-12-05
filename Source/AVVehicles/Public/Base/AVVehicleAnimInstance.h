// American Vice - AnimInstance de vehiculo (P03). Hereda de UVehicleAnimationInstance (Chaos) y agrega rotacion
// procedural de puertas y volante sin necesitar nodos en un AnimBP.
// - Sin AnimBP (clase nativa, default de AAVVehicleBase): pose de referencia + ruedas (giro/direccion/suspension) + puertas + volante.
// - Con AnimBP hijo de esta clase: evalua el grafo (p. ej. nodo Wheel Controller) y despues aplica puertas + volante.
// Cosmetico y local: lee el estado replicado del vehiculo en PreUpdate (game thread); la evaluacion corre en worker threads.

#pragma once

#include "CoreMinimal.h"
#include "VehicleAnimationInstance.h"
#include "AVVehicleAnimInstance.generated.h"

UCLASS(transient, Blueprintable)
class AVVEHICLES_API UAVVehicleAnimInstance : public UVehicleAnimationInstance
{
	GENERATED_BODY()

public:
	UAVVehicleAnimInstance(const FObjectInitializer& ObjectInitializer);

	/** Rotar huesos de puertas segun el estado replicado. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AV|Vehicle")
	bool bApplyProceduralDoors = true;

	/** Rotar el hueso del volante segun la direccion. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AV|Vehicle")
	bool bApplyProceduralSteeringWheel = true;

	/** Sin grafo (clase nativa): aplicar giro/direccion/suspension de ruedas en espacio local. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AV|Vehicle")
	bool bApplyWheelOffsetsWithoutGraph = true;

protected:
	virtual void NativeInitializeAnimation() override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
};
