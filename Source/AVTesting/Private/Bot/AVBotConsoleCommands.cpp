// American Vice - P17 Jugador bot: comandos de consola para correr secuencias a mano.
//   AV.Bot.Run <RutaDelAsset>   (ej. AV.Bot.Run /Game/AV/Bot/DA_AV_Bot_DriveLoop)
//   AV.Bot.Stop
//   AV.Bot.Status

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"

#include "AVLog.h"
#include "Bot/AVBotRunnerSubsystem.h"
#include "Bot/AVBotSequence.h"

namespace AVBotConsole
{
	static UAVBotRunnerSubsystem* FindRunner(UWorld* World)
	{
		if (!World)
		{
			UE_LOG(LogAVBot, Warning, TEXT("[Bot] Sin mundo: ejecutar el comando dentro de una partida (PIE o standalone)."));
			return nullptr;
		}
		UAVBotRunnerSubsystem* Runner = World->GetSubsystem<UAVBotRunnerSubsystem>();
		if (!Runner)
		{
			UE_LOG(LogAVBot, Warning, TEXT("[Bot] El mundo '%s' no tiene UAVBotRunnerSubsystem (solo existe en mundos de juego)."), *World->GetName());
		}
		return Runner;
	}

	static void Run(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogAVBot, Display, TEXT("Uso: AV.Bot.Run <RutaDelAsset UAVBotSequence>"));
			return;
		}
		UAVBotRunnerSubsystem* Runner = FindRunner(World);
		if (!Runner)
		{
			return;
		}

		FString Path = Args[0];
		if (!Path.Contains(TEXT(".")))
		{
			// "/Game/X/DA_Y" -> "/Game/X/DA_Y.DA_Y"
			Path = Path + TEXT(".") + FPackageName::GetShortName(FStringView(Path));
		}

		UAVBotSequence* Sequence = LoadObject<UAVBotSequence>(nullptr, Path);
		if (!Sequence)
		{
			UE_LOG(LogAVBot, Warning, TEXT("[Bot] No se encontro la secuencia '%s'."), *Path);
			return;
		}
		Runner->StartSequence(Sequence, nullptr);
	}

	static void Stop(const TArray<FString>& Args, UWorld* World)
	{
		if (UAVBotRunnerSubsystem* Runner = FindRunner(World))
		{
			Runner->StopSequence(true);
		}
	}

	static void Status(const TArray<FString>& Args, UWorld* World)
	{
		if (UAVBotRunnerSubsystem* Runner = FindRunner(World))
		{
			const FAVBotRunResult Result = Runner->GetCurrentResult();
			UE_LOG(LogAVBot, Display, TEXT("[Bot] Corriendo=%s Paso=%d\n%s"),
				Runner->IsRunning() ? TEXT("si") : TEXT("no"), Runner->GetCurrentStepIndex(), *Result.ToJsonString());
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs RunCommand(
		TEXT("AV.Bot.Run"),
		TEXT("Corre una secuencia de bot (UAVBotSequence) con el jugador local. Uso: AV.Bot.Run <RutaDelAsset>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));

	static FAutoConsoleCommandWithWorldAndArgs StopCommand(
		TEXT("AV.Bot.Stop"),
		TEXT("Detiene la secuencia de bot en curso (marcada como fallida)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Stop));

	static FAutoConsoleCommandWithWorldAndArgs StatusCommand(
		TEXT("AV.Bot.Status"),
		TEXT("Muestra el estado/resultado del bot en LogAVBot."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Status));
}
