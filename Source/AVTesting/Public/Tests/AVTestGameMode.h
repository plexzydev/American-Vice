// American Vice - GameMode de los mapas de prueba (P19). DefaultPawnClass = AAVCharacter
// (o UAVTestSettings::TestCharacterClass si esta configurado). Sirve standalone, listen y dedicado.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AVTestGameMode.generated.h"

UCLASS(Blueprintable)
class AVTESTING_API AAVTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAVTestGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ AGameModeBase
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;
	//~

	/** Usar UAVTestSettings::TestCharacterClass como pawn por defecto si esta configurado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Tests")
	bool bUseTestSettingsCharacterClass = true;

private:
	/** Clase resuelta en InitGame (carga sincrona una sola vez). */
	UPROPERTY(Transient)
	TObjectPtr<UClass> ResolvedPawnClass;
};
