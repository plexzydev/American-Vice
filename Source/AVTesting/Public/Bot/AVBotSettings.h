// American Vice - P17 Jugador bot: ajustes globales (Project Settings > Game > American Vice Bot).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Bot/AVBotTypes.h"
#include "AVBotSettings.generated.h"

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "American Vice Bot"))
class AVTESTING_API UAVBotSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAVBotSettings();

	/** Tuning por defecto de todas las secuencias (cada secuencia puede sobrescribirlo). */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Bot")
	FAVBotTuning DefaultTuning;

	/** Escribe Saved/<ResultDirectory>/<Secuencia>_<fecha>.json al terminar cada corrida. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Results")
	bool bWriteResultFiles = true;

	/** Subcarpeta dentro de Saved/. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Results")
	FString ResultDirectory = TEXT("AVBot");

	/** Loguea inicio/fin de cada paso en LogAVBot. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Results")
	bool bLogEachStep = true;

	/** Si la secuencia declara Map y el mapa actual es otro: true = no arranca; false = solo avisa. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Bot")
	bool bFailOnMapMismatch = false;

	/** Limite de pasos por secuencia (proteccion contra assets corruptos). */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Bot", meta = (ClampMin = "1"))
	int32 MaxStepsPerSequence = 512;

	static const UAVBotSettings* Get();

	virtual FName GetCategoryName() const override;
};
