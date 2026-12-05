// American Vice - GameMode de los mapas de prueba (P19).

#include "Tests/AVTestGameMode.h"
#include "Tests/AVTestSettings.h"
#include "Character/AVCharacter.h"
#include "AVLog.h"

AAVTestGameMode::AAVTestGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultPawnClass = AAVCharacter::StaticClass();
}

void AAVTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ResolvedPawnClass = nullptr;
	if (!bUseTestSettingsCharacterClass)
	{
		return;
	}

	const UAVTestSettings* Settings = UAVTestSettings::Get();
	if (Settings && !Settings->TestCharacterClass.IsNull())
	{
		ResolvedPawnClass = Settings->TestCharacterClass.LoadSynchronous();
		if (!ResolvedPawnClass)
		{
			UE_LOG(LogAVTests, Warning, TEXT("AAVTestGameMode: no se pudo cargar TestCharacterClass '%s'; se usa %s."),
				*Settings->TestCharacterClass.ToString(), *GetNameSafe(DefaultPawnClass.Get()));
		}
	}
}

UClass* AAVTestGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
	if (ResolvedPawnClass)
	{
		return ResolvedPawnClass;
	}
	return Super::GetDefaultPawnClassForController_Implementation(InController);
}
