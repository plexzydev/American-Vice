// American Vice - P17 Jugador bot: secuencia de pasos (DataAsset). Tambien se puede crear en codigo (NewObject) para P18/P19.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Bot/AVBotTypes.h"
#include "AVBotSequence.generated.h"

class UWorld;

UCLASS(BlueprintType)
class AVTESTING_API UAVBotSequence : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Nombre para logs y archivo de resultados. Vacio = nombre del asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FString SequenceName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot", meta = (MultiLine = true))
	FString Description;

	/** Mapa esperado (informativo: el runner no carga mapas; P18 lo hace). Si no coincide se avisa (o falla segun settings). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	TSoftObjectPtr<UWorld> Map;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	TArray<FAVBotStep> Steps;

	/** Limite total de la corrida en segundos (<= 0 = sin limite). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float GlobalTimeout = 120.f;

	/** Usar Tuning en lugar del de UAVBotSettings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot|Tuning")
	bool bOverrideTuning = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot|Tuning", meta = (EditCondition = "bOverrideTuning"))
	FAVBotTuning Tuning;

	/** Nombre efectivo (SequenceName o el nombre del objeto). */
	UFUNCTION(BlueprintPure, Category = "Bot")
	FString GetEffectiveName() const;

	/** Tuning efectivo (override o el global de UAVBotSettings). */
	FAVBotTuning GetEffectiveTuning() const;

	/** Helper para secuencias en codigo: agrega un paso y devuelve una referencia para completarlo. */
	FAVBotStep& AddStep(EAVBotAction Action, const FString& StepName, float Timeout = 10.f);

	// ---- Secuencias de ejemplo en codigo (no requieren assets; P18/P19 pueden usarlas directo) ----

	/** A pie: caminar, mirar, saltar y agacharse. Verifica que el personaje responde a la entrada. */
	UFUNCTION(BlueprintCallable, Category = "AV|Bot", meta = (DisplayName = "Make Bot On Foot Smoke Sequence"))
	static UAVBotSequence* MakeOnFootSmokeSequence(UObject* Outer);

	/** Camina por Points (mundo). */
	UFUNCTION(BlueprintCallable, Category = "AV|Bot")
	static UAVBotSequence* MakeWalkSequence(UObject* Outer, const TArray<FVector>& Points, float ArriveRadius = 120.f);

	/**
	 * Camina hasta EntryLocation (junto a la puerta del conductor), entra con Interact, maneja por Route a SpeedKmh,
	 * frena y sale del vehiculo.
	 */
	UFUNCTION(BlueprintCallable, Category = "AV|Bot")
	static UAVBotSequence* MakeEnterDriveExitSequence(UObject* Outer, const FVector& EntryLocation, const TArray<FVector>& Route, float SpeedKmh = 40.f);

	// UPrimaryDataAsset
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
