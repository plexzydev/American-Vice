// American Vice - P18: implementacion de los trucos de consola.

#include "DevTools/AVCheatManagerExtension.h"
#include "DevTools/AVDevToolsSettings.h"
#include "DevTools/AVCommandServerSubsystem.h"
#include "AVDevToolsActions.h"

#include "Bot/AVBotRunnerSubsystem.h"
#include "Bot/AVBotSequence.h"

#include "AVLog.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

UAVCheatManagerExtension::UAVCheatManagerExtension()
{
#if UE_WITH_CHEAT_MANAGER
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		RegisterGlobalHooks();
	}
#endif
}

void UAVCheatManagerExtension::RegisterGlobalHooks()
{
#if UE_WITH_CHEAT_MANAGER
	// El CDO puede reconstruirse (live coding): registrar una sola vez por proceso.
	static bool bRegistered = false;
	if (bRegistered)
	{
		return;
	}
	bRegistered = true;

	// 1) Cada cheat manager nuevo (y los ya existentes) recibe esta extension.
	UCheatManager::RegisterForOnCheatManagerCreated(FOnCheatManagerCreated::FDelegate::CreateLambda([](UCheatManager* CheatManager)
	{
		if (CheatManager && !CheatManager->FindCheatManagerExtension<UAVCheatManagerExtension>())
		{
			CheatManager->AddCheatManagerExtension(NewObject<UAVCheatManagerExtension>(CheatManager));
		}
	}));

	// 2) En el servidor, habilitar cheats al loguear (el motor solo los habilita en PIE/standalone).
	FGameModeEvents::OnGameModePostLoginEvent().AddLambda([](AGameModeBase* GameMode, APlayerController* NewPlayer)
	{
		if (!NewPlayer || NewPlayer->CheatManager)
		{
			return;
		}
		const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
		const bool bLocal = NewPlayer->IsLocalController();
		if ((bLocal && Settings->bAutoEnableCheats) || (!bLocal && Settings->bAutoEnableCheatsForRemotePlayers))
		{
			NewPlayer->EnableCheats();
			UE_LOG(LogAVCommandServer, Log, TEXT("Cheats habilitados en servidor para %s"), *NewPlayer->GetName());
		}
	});
#endif
}

bool UAVCheatManagerExtension::ForwardIfClient(const FString& Command) const
{
	UWorld* World = GetWorld();
	if (!World || AVDevTools::HasGameAuthority(World))
	{
		return false;
	}
	APlayerController* PC = GetPlayerController();
	if (AVDevTools::ForwardCheatToServer(PC, Command))
	{
		Report(true, FString::Printf(TEXT("Enviado al servidor: %s"), *Command), false);
	}
	else
	{
		Report(false, TEXT("No hay PlayerController para reenviar al servidor"));
	}
	return true;
}

void UAVCheatManagerExtension::Report(bool bOk, const FString& Message, bool bOnScreen) const
{
	if (bOk)
	{
		UE_LOG(LogAVCommandServer, Log, TEXT("[Cheat] %s"), *Message);
	}
	else
	{
		UE_LOG(LogAVCommandServer, Warning, TEXT("[Cheat] %s"), *Message);
	}

	APlayerController* PC = GetPlayerController();
	if (PC)
	{
		// En servidor para un jugador remoto, ClientMessage le llega por RPC a su consola.
		PC->ClientMessage(Message);
	}
	if (bOnScreen && GEngine && PC && PC->IsLocalController())
	{
		GEngine->AddOnScreenDebugMessage(INDEX_NONE, 5.f, bOk ? FColor::Green : FColor::Red, Message);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Contrato P18
// ---------------------------------------------------------------------------------------------------------------------

void UAVCheatManagerExtension::AVSpawnVehicle(FName VehicleId)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSpawnVehicle %s"), *VehicleId.ToString())))
	{
		return;
	}
	AActor* Vehicle = nullptr;
	const AVDevTools::FActionResult Result = AVDevTools::SpawnVehicle(GetWorld(), GetPlayerController(),
		VehicleId.IsNone() ? FName(TEXT("testcar")) : VehicleId, TOptional<FVector>(), TOptional<float>(), false, Vehicle);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVTeleport(float X, float Y, float Z)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVTeleport %.2f %.2f %.2f"), X, Y, Z)))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::Teleport(GetPlayerController(), FVector(X, Y, Z), TOptional<float>());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSetTime(float Hours)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSetTime %.3f"), Hours)))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::SetTimeOfDay(GetWorld(), Hours);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSetWeather(FName Weather)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSetWeather %s"), *Weather.ToString())))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::SetWeather(GetWorld(), Weather.ToString());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVRagdoll()
{
	if (ForwardIfClient(TEXT("AVRagdoll")))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::StartRagdoll(GetPlayerController());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVGetUp()
{
	if (ForwardIfClient(TEXT("AVGetUp")))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::GetUp(GetPlayerController());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVImpact(float Impulse)
{
	AVImpactType(Impulse, TEXT("Melee"));
}

void UAVCheatManagerExtension::AVRepairVehicle()
{
	if (ForwardIfClient(TEXT("AVRepairVehicle")))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::RepairVehicle(GetPlayerController());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVExplodeVehicle()
{
	if (ForwardIfClient(TEXT("AVExplodeVehicle")))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::ExplodeVehicle(GetPlayerController());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVGod()
{
	if (ForwardIfClient(TEXT("AVGod")))
	{
		return;
	}
	bool bEnabled = false;
	const AVDevTools::FActionResult Result = AVDevTools::SetGodMode(GetPlayerController(), TOptional<bool>(), bEnabled);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVRunBot(FName SequenceId)
{
	// El bot inyecta entrada en el jugador LOCAL: corre en esta maquina, no se reenvia.
	UWorld* World = GetWorld();
	UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
	if (!Runner)
	{
		Report(false, TEXT("UAVBotRunnerSubsystem no disponible"));
		return;
	}
	if (Runner->IsRunning())
	{
		Report(false, TEXT("Ya hay un bot corriendo (AVStopBot para detenerlo)"));
		return;
	}
	FString Error;
	UAVBotSequence* Sequence = AVDevTools::ResolveBotSequence(SequenceId.ToString(), this, Error);
	if (!Sequence)
	{
		Report(false, Error);
		return;
	}
	RunningBotSequence = Sequence;
	if (!Runner->StartSequence(Sequence, GetPlayerController()))
	{
		RunningBotSequence = nullptr;
		Report(false, FString::Printf(TEXT("El bot no pudo arrancar: %s"), *Runner->GetLastResult().FailureReason));
		return;
	}
	Report(true, FString::Printf(TEXT("Bot '%s' corriendo (%d pasos)"), *Sequence->GetEffectiveName(), Sequence->Steps.Num()));
}

void UAVCheatManagerExtension::AVStopBot()
{
	UWorld* World = GetWorld();
	UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
	if (!Runner)
	{
		Report(false, TEXT("UAVBotRunnerSubsystem no disponible"));
		return;
	}
	const bool bWasRunning = Runner->IsRunning();
	Runner->StopSequence(true);
	RunningBotSequence = nullptr;
	Report(true, bWasRunning ? TEXT("Bot detenido") : TEXT("No habia bot corriendo"));
}

void UAVCheatManagerExtension::AVStats()
{
	UWorld* World = GetWorld();
	const UAVCommandServerSubsystem* CommandServer = UAVCommandServerSubsystem::Get(World);
	const float Fps = CommandServer ? CommandServer->GetSmoothedFps() : 0.f;
	const TSharedRef<FJsonObject> Stats = AVDevTools::GatherStats(World, Fps);

	const FString Line = FString::Printf(
		TEXT("FPS %.1f (%.2f ms) | Game %.2f ms | Render %.2f ms | GPU %.2f ms | Mem %.0f MB usada / %.0f MB libre | Actores %d | Vehiculos %d | Ragdolls %d | Piezas %d/%d"),
		Stats->GetNumberField(TEXT("fps")), Stats->GetNumberField(TEXT("frame_ms")), Stats->GetNumberField(TEXT("game_ms")),
		Stats->GetNumberField(TEXT("render_ms")), Stats->GetNumberField(TEXT("gpu_ms")),
		Stats->GetNumberField(TEXT("memory_used_mb")), Stats->GetNumberField(TEXT("memory_available_mb")),
		Stats->GetIntegerField(TEXT("actors")), Stats->GetIntegerField(TEXT("vehicles")), Stats->GetIntegerField(TEXT("active_ragdolls")),
		Stats->GetIntegerField(TEXT("active_pieces")), Stats->GetIntegerField(TEXT("max_pieces")));
	Report(true, Line);
}

void UAVCheatManagerExtension::AVResetBreakables()
{
	if (ForwardIfClient(TEXT("AVResetBreakables")))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::ResetBreakables(GetWorld());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVToggleAssist(FName Assist)
{
	// SetAssistEnabled de P03 replica por su cuenta: se ejecuta local.
	bool bEnabled = false;
	const AVDevTools::FActionResult Result = AVDevTools::SetAssist(GetPlayerController(), Assist.ToString(), TOptional<bool>(), bEnabled);
	Report(Result.bOk, Result.Message);
}

// ---------------------------------------------------------------------------------------------------------------------
// Extras
// ---------------------------------------------------------------------------------------------------------------------

void UAVCheatManagerExtension::AVTeleportYaw(float X, float Y, float Z, float Yaw)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVTeleportYaw %.2f %.2f %.2f %.2f"), X, Y, Z, Yaw)))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::Teleport(GetPlayerController(), FVector(X, Y, Z), TOptional<float>(Yaw));
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSpawnVehicleEnter(FName VehicleId)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSpawnVehicleEnter %s"), *VehicleId.ToString())))
	{
		return;
	}
	AActor* Vehicle = nullptr;
	const AVDevTools::FActionResult Result = AVDevTools::SpawnVehicle(GetWorld(), GetPlayerController(),
		VehicleId.IsNone() ? FName(TEXT("testcar")) : VehicleId, TOptional<FVector>(), TOptional<float>(), true, Vehicle);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSetRagdollState(FName State)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSetRagdollState %s"), *State.ToString())))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::SetRagdollState(GetPlayerController(), State.ToString());
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVImpactType(float Impulse, FName ImpactType)
{
	const FString TypeName = ImpactType.IsNone() ? FString(TEXT("Melee")) : ImpactType.ToString();
	if (ForwardIfClient(FString::Printf(TEXT("AVImpactType %.1f %s"), Impulse, *TypeName)))
	{
		return;
	}
	const AVDevTools::FActionResult Result = AVDevTools::ApplyImpact(GetPlayerController(), Impulse, TypeName);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSetGod(bool bEnabled)
{
	if (ForwardIfClient(FString::Printf(TEXT("AVSetGod %d"), bEnabled ? 1 : 0)))
	{
		return;
	}
	bool bNowEnabled = false;
	const AVDevTools::FActionResult Result = AVDevTools::SetGodMode(GetPlayerController(), TOptional<bool>(bEnabled), bNowEnabled);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVSetAssist(FName Assist, bool bEnabled)
{
	bool bNowEnabled = false;
	const AVDevTools::FActionResult Result = AVDevTools::SetAssist(GetPlayerController(), Assist.ToString(), TOptional<bool>(bEnabled), bNowEnabled);
	Report(Result.bOk, Result.Message);
}

void UAVCheatManagerExtension::AVPlayerInfo()
{
	const TSharedRef<FJsonObject> Info = AVDevTools::GatherPlayerInfo(GetPlayerController());
	Report(true, AVDevTools::JsonToString(Info, true), false);
}

void UAVCheatManagerExtension::AVCommandServer()
{
	const UAVCommandServerSubsystem* CommandServer = UAVCommandServerSubsystem::Get(GetWorld());
	if (!CommandServer)
	{
		Report(false, TEXT("Servidor de comandos apagado (UAVDevToolsSettings::bEnableCommandServer / bStartInPIE)"));
		return;
	}
	Report(CommandServer->IsServerRunning(), CommandServer->IsServerRunning()
		? FString::Printf(TEXT("Servidor de comandos: http://127.0.0.1:%d"), CommandServer->GetPort())
		: FString(TEXT("Servidor de comandos sin puerto (ver log LogAVCommandServer)")));
}
