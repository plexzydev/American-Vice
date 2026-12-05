// American Vice - ruedas Chaos con neumatico AV (P01). P03 las usa en FAVWheelDefinition::WheelClass.
// Chaos lee la configuracion estatica (grafo lateral, umbrales) del CDO de la clase de rueda al crear la fisica:
// por eso los parametros base se copian en editor (PostEditChangeProperty) y quedan guardados en el BP de rueda.
// En runtime, UAVTireModelComponent ajusta por rueda los multiplicadores de friccion/grafo (sin tocar el CDO).

#pragma once

#include "CoreMinimal.h"
#include "ChaosVehicleWheel.h"
#include "AVVehicleWheel.generated.h"

class UAVTireDefinition;

UCLASS(BlueprintType, Blueprintable)
class AVVEHICLES_API UAVVehicleWheel : public UChaosVehicleWheel
{
	GENERATED_BODY()

public:
	UAVVehicleWheel(const FObjectInitializer& ObjectInitializer);

	/** Neumatico propio de esta rueda (si es nulo se usa el del vehiculo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Tires")
	TObjectPtr<UAVTireDefinition> TireDefinitionOverride;

	/** En editor: al asignar TireDefinitionOverride, copiar sus parametros base de Chaos a esta rueda. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Tires")
	bool bSyncChaosParamsFromDefinition = true;

	/** Generar LateralSlipGraph desde la curva Lateral (necesario para que el modelo controle el grip lateral). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Tires")
	bool bAutoGenerateLateralSlipGraph = true;

	/** Copia parametros base de la definicion (o los defaults de codigo si es nula). No usar en runtime sobre el CDO. */
	void ApplyTireDefinition(const UAVTireDefinition* Definition);

	/** Boton de editor: re-aplica TireDefinitionOverride (o defaults) a esta rueda. */
	UFUNCTION(CallInEditor, Category = "AV|Tires")
	void RefreshFromTireDefinition();

	/** Rueda del eje delantero (AxleType Front, o sin eje y con direccion). */
	UFUNCTION(BlueprintPure, Category = "AV|Tires")
	bool IsFrontAxleWheel() const;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};

/** Rueda delantera: dirige, frena, sin freno de mano. */
UCLASS(BlueprintType, Blueprintable)
class AVVEHICLES_API UAVVehicleWheelFront : public UAVVehicleWheel
{
	GENERATED_BODY()

public:
	UAVVehicleWheelFront(const FObjectInitializer& ObjectInitializer);
};

/** Rueda trasera: traccion (segun diferencial), freno de mano, no dirige. */
UCLASS(BlueprintType, Blueprintable)
class AVVEHICLES_API UAVVehicleWheelRear : public UAVVehicleWheel
{
	GENERATED_BODY()

public:
	UAVVehicleWheelRear(const FObjectInitializer& ObjectInitializer);
};
