// American Vice - P06 Reacciones a impactos: ajustes globales (Project Settings > Game > American Vice Impact Reactions).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AVImpactReactionSettings.generated.h"

class UAVImpactReactionDefinition;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Impact Reactions"))
class AVRAGDOLL_API UAVImpactReactionSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVImpactReactionSettings();

	/** Definicion usada por los componentes sin Definition propia. Si falta: defaults de codigo (CDO). */
	UPROPERTY(config, EditAnywhere, Category = "Reactions")
	TSoftObjectPtr<UAVImpactReactionDefinition> DefaultDefinition;

	/** Distancia maxima (cm) a la vista local para simular reacciones cosmeticas (flinch/tropiezo). */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0"))
	float MaxCosmeticReactionDistance = 5000.f;

	/** Distancia maxima (cm) para reproducir montajes de tropiezo en proxies simulados. */
	UPROPERTY(config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0.0"))
	float MaxStumbleMontageDistance = 3000.f;

	/** Simular flinch/tropiezo cosmetico en servidor dedicado (normalmente no hace falta). */
	UPROPERTY(config, EditAnywhere, Category = "Performance")
	bool bSimulateCosmeticsOnDedicatedServer = false;

	/** Tiempo maximo (s) que un impulso espera a que el ragdoll completo se active (el estado replica aparte del evento). */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float PendingImpulseTimeout = 0.6f;

	/** Intervalo del tick mientras hay un impulso pendiente (s). */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float PendingImpulseTickInterval = 0.03f;

	/** Velocidad maxima (cm/s) aceptada en un evento al validar (descarta valores absurdos). */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0"))
	float MaxAcceptedRelativeSpeed = 20000.f;

	/** Impulso maximo (kg*cm/s) aceptado en un evento; se recorta a este valor. */
	UPROPERTY(config, EditAnywhere, Category = "Network", meta = (ClampMin = "0.0"))
	float MaxAcceptedImpulse = 500000.f;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UAVImpactReactionSettings* Get() { return GetDefault<UAVImpactReactionSettings>(); }
};
