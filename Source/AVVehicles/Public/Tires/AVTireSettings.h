// American Vice - ajustes globales de neumaticos (P01). Project Settings > Game > American Vice Tires.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Chaos/ChaosEngineInterface.h"
#include "AVCoreTypes.h"
#include "AVTireSettings.generated.h"

class UAVTireDefinition;
class UPhysicalMaterial;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Tires"))
class AVVEHICLES_API UAVTireSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVTireSettings();

	/** Tipo de superficie fisica del proyecto -> superficie de neumatico. */
	UPROPERTY(config, EditAnywhere, Category = "Surfaces")
	TMap<TEnumAsByte<EPhysicalSurface>, EAVSurfaceType> PhysicalSurfaceMap;

	/** Si la superficie no esta en el mapa, buscar el nombre del tipo (Asphalt, Dirt, Grass...) en el nombre del material fisico. */
	UPROPERTY(config, EditAnywhere, Category = "Surfaces")
	bool bMatchSurfaceByMaterialName = true;

	/** Definicion usada cuando el vehiculo no trae una. Si falta, se usan los defaults de codigo. */
	UPROPERTY(config, EditAnywhere, Category = "Definition")
	TSoftObjectPtr<UAVTireDefinition> DefaultTireDefinition;

	/** Intervalo de tick en proxies simulados (solo estado visual: derrape/humo). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SimulatedProxyTickInterval = 0.1f;

	/** Intervalo de tick donde se simula (servidor / conductor local) en movimiento. 0 = cada frame. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float ActiveTickInterval = 0.f;

	/** Intervalo de tick con el vehiculo quieto y sin acelerador (autos estacionados en servidor). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float IdleTickInterval = 0.25f;

	/** Bajo esta velocidad (y sin acelerador ni derrape) se usa IdleTickInterval. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0"))
	float IdleSpeedKmh = 3.f;

	/** Aplicar grip a Chaos tambien en proxies simulados (solo si la fisica de proxies se simula/resimula localmente). */
	UPROPERTY(config, EditAnywhere, Category = "Network")
	bool bApplyGripOnSimulatedProxies = false;

	/** Interruptor global de la ayuda de derrape (torque de guinada). */
	UPROPERTY(config, EditAnywhere, Category = "Forces")
	bool bEnableDriftAssist = true;

	/** Interruptor global de la resistencia a la rodadura por superficie. */
	UPROPERTY(config, EditAnywhere, Category = "Forces")
	bool bEnableRollingResistance = true;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVTireSettings* Get() { return GetDefault<UAVTireSettings>(); }

	/** Superficie de neumatico para un material fisico (Default si no hay material o no se reconoce). */
	EAVSurfaceType ResolveSurfaceType(const UPhysicalMaterial* PhysMaterial) const;
};
