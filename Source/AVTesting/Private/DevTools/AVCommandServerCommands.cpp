// American Vice - P18: comandos integrados del servidor de comandos.
// Cada handler corre en el game thread y llama Respond una sola vez. En un cliente, los comandos que cambian
// estado de juego se reenvian al servidor como trucos (ServerExec) porque solo el servidor tiene autoridad.

#include "DevTools/AVCommandServerSubsystem.h"
#include "DevTools/AVDevToolsSettings.h"
#include "AVDevToolsActions.h"

#include "Bot/AVBotRunnerSubsystem.h"
#include "Bot/AVBotSequence.h"
#include "Bot/AVBotTypes.h"

#include "AVLog.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/StringOutputDevice.h"
#include "HAL/PlatformTime.h"
#include "UObject/SoftObjectPtr.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"

namespace AVCommandArgs
{
	TOptional<float> GetOptionalFloat(const TSharedRef<FJsonObject>& Args, const TCHAR* Name)
	{
		double Value = 0.0;
		if (Args->TryGetNumberField(Name, Value))
		{
			return TOptional<float>(static_cast<float>(Value));
		}
		return TOptional<float>();
	}

	TOptional<bool> GetOptionalBool(const TSharedRef<FJsonObject>& Args, const TCHAR* Name)
	{
		bool bValue = false;
		if (Args->TryGetBoolField(Name, bValue))
		{
			return TOptional<bool>(bValue);
		}
		return TOptional<bool>();
	}

	FString GetString(const TSharedRef<FJsonObject>& Args, const TCHAR* Name, const FString& Default = FString())
	{
		FString Value;
		return Args->TryGetStringField(Name, Value) ? Value : Default;
	}

	int32 GetInt(const TSharedRef<FJsonObject>& Args, const TCHAR* Name, int32 Default)
	{
		double Value = 0.0;
		return Args->TryGetNumberField(Name, Value) ? FMath::RoundToInt(Value) : Default;
	}

	/** Convierte el resultado de una accion compartida en JSON de respuesta. */
	TSharedRef<FJsonObject> FromAction(const AVDevTools::FActionResult& Action)
	{
		if (!Action.bOk)
		{
			return UAVCommandServerSubsystem::MakeError(Action.Message);
		}
		TSharedRef<FJsonObject> Result = UAVCommandServerSubsystem::MakeResult();
		Result->SetStringField(TEXT("message"), Action.Message);
		return Result;
	}

	/**
	 * Si este mundo es cliente, reenvia el truco equivalente al servidor y responde {"forwarded":true}.
	 * Devuelve true si se encargo de responder.
	 */
	bool ForwardIfClient(UWorld* World, APlayerController* PC, const FString& CheatCommand, const FAVCommandResponder& Respond)
	{
		if (!World || AVDevTools::HasGameAuthority(World))
		{
			return false;
		}
		if (!AVDevTools::ForwardCheatToServer(PC, CheatCommand))
		{
			Respond(UAVCommandServerSubsystem::MakeError(TEXT("client without player controller: cannot forward to server")));
			return true;
		}
		TSharedRef<FJsonObject> Result = UAVCommandServerSubsystem::MakeResult();
		Result->SetBoolField(TEXT("forwarded"), true);
		Result->SetStringField(TEXT("server_command"), CheatCommand);
		Result->SetStringField(TEXT("message"), TEXT("forwarded to server (requires cheats enabled on the server for this player)"));
		Respond(Result);
		return true;
	}

	TSharedRef<FJsonObject> NoWorldError()
	{
		return UAVCommandServerSubsystem::MakeError(TEXT("no game world"));
	}
}

APlayerController* UAVCommandServerSubsystem::GetCommandPlayerController(const TSharedRef<FJsonObject>& Args) const
{
	return AVDevTools::ResolvePlayerController(GetGameWorld(), AVCommandArgs::GetInt(Args, TEXT("player"), INDEX_NONE));
}

bool UAVCommandServerSubsystem::StartMapLoad(const FString& MapOrAlias, const FString& Options, bool bListen, FString& OutJobId, FString& OutError)
{
	UWorld* World = GetGameWorld();
	if (!World)
	{
		OutError = TEXT("no game world");
		return false;
	}
	if (World->GetNetMode() == NM_Client)
	{
		OutError = TEXT("clients cannot change the map; send load_map to the server instance");
		return false;
	}
	if (!MapLoadJobId.IsEmpty())
	{
		OutError = FString::Printf(TEXT("a map load is already running (job %s)"), *MapLoadJobId);
		return false;
	}
	const FString Requested = MapOrAlias.TrimStartAndEnd();
	if (Requested.IsEmpty())
	{
		OutError = TEXT("missing 'map' or 'alias'");
		return false;
	}

	// Alias -> ruta larga; "/Game/..." -> paquete; nombre corto -> lo resuelve el motor.
	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	FString PackageName;
	if (const TSoftObjectPtr<UWorld>* Alias = Settings->MapAliases.Find(FName(*Requested)))
	{
		PackageName = Alias->GetLongPackageName();
	}
	else if (Requested.StartsWith(TEXT("/")))
	{
		PackageName = FPackageName::ObjectPathToPackageName(Requested);
	}
	else
	{
		PackageName = Requested;
	}
	if (PackageName.IsEmpty())
	{
		OutError = FString::Printf(TEXT("invalid map '%s'"), *Requested);
		return false;
	}
	if (PackageName.StartsWith(TEXT("/")))
	{
		const FString LongPackageName = PackageName;
		if (!FPackageName::DoesPackageExist(LongPackageName))
		{
			OutError = FString::Printf(TEXT("map package not found: %s"), *PackageName);
			return false;
		}
	}

	FString TravelOptions = Options.TrimStartAndEnd();
	TravelOptions.RemoveFromStart(TEXT("?"));
	if (bListen && !TravelOptions.Contains(TEXT("listen")))
	{
		TravelOptions = TravelOptions.IsEmpty() ? FString(TEXT("listen")) : TravelOptions + TEXT("?listen");
	}

	OutJobId = CreateJob(TEXT("load_map"), PackageName);
	MapLoadJobId = OutJobId;
	MapLoadTargetName = FPaths::GetBaseFilename(PackageName);
	MapLoadPreviousWorld = World;

	if (World->GetNetMode() == NM_Standalone)
	{
		UGameplayStatics::OpenLevel(World, FName(*PackageName), true, TravelOptions);
	}
	else
	{
		// Servidor (listen/dedicado): ServerTravel lleva a los clientes conectados.
		const FString URL = TravelOptions.IsEmpty() ? PackageName : PackageName + TEXT("?") + TravelOptions;
		if (!World->ServerTravel(URL))
		{
			CompleteJob(OutJobId, false, nullptr, TEXT("ServerTravel rejected the request"));
			MapLoadJobId.Reset();
			MapLoadPreviousWorld.Reset();
			OutError = TEXT("ServerTravel rejected the request");
			return false;
		}
	}
	UE_LOG(LogAVCommandServer, Log, TEXT("Cargando mapa %s (job %s)"), *PackageName, *OutJobId);
	return true;
}

bool UAVCommandServerSubsystem::StartBotJob(UAVBotSequence* Sequence, APlayerController* PC, FString& OutJobId, FString& OutError)
{
	UWorld* World = GetGameWorld();
	UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
	if (!Runner)
	{
		OutError = TEXT("UAVBotRunnerSubsystem not available in this world");
		return false;
	}
	if (!Sequence)
	{
		OutError = TEXT("null sequence");
		return false;
	}
	if (Runner->IsRunning())
	{
		OutError = BotJobId.IsEmpty() ? FString(TEXT("a bot sequence is already running")) : FString::Printf(TEXT("a bot sequence is already running (job %s)"), *BotJobId);
		return false;
	}

	ActiveBotSequence = Sequence;   // mantener viva mientras corre
	if (!Runner->StartSequence(Sequence, PC))
	{
		const FAVBotRunResult Failed = Runner->GetLastResult();
		OutError = Failed.FailureReason.IsEmpty() ? FString(TEXT("bot failed to start")) : Failed.FailureReason;
		ActiveBotSequence = nullptr;
		return false;
	}

	OutJobId = CreateJob(TEXT("bot"), Sequence->GetEffectiveName());
	BotJobId = OutJobId;
	BotJobWorld = World;
	return true;
}

void UAVCommandServerSubsystem::RegisterBuiltInCommands()
{
	using namespace AVCommandArgs;
	TWeakObjectPtr<UAVCommandServerSubsystem> WeakThis(this);

	// ---------------- Informacion ----------------

	RegisterCommand(TEXT("ping"), [](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		TSharedRef<FJsonObject> Result = MakeResult();
		Result->SetBoolField(TEXT("pong"), true);
		Result->SetNumberField(TEXT("time"), FPlatformTime::Seconds());
		Respond(Result);
	}, TEXT("ping -> {pong}"));

	RegisterCommand(TEXT("status"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		Respond(Self ? Self->BuildStatusJson() : MakeError(TEXT("server gone")));
	}, TEXT("status -> version, map, net_mode, fps, port"));

	RegisterCommand(TEXT("list_commands"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		Respond(Self ? Self->BuildCommandListJson() : MakeError(TEXT("server gone")));
	}, TEXT("list_commands -> {commands:[{name,help}]}"));

	RegisterCommand(TEXT("stats"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			Respond(MakeError(TEXT("server gone")));
			return;
		}
		Respond(AVDevTools::GatherStats(Self->GetGameWorld(), Self->GetSmoothedFps()));
	}, TEXT("stats -> {fps, frame_ms, game_ms, render_ms, gpu_ms, memory_used_mb, memory_available_mb, actors, vehicles, active_ragdolls, active_pieces}"));

	RegisterCommand(TEXT("player_info"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			Respond(MakeError(TEXT("server gone")));
			return;
		}
		Respond(AVDevTools::GatherPlayerInfo(Self->GetCommandPlayerController(Args)));
	}, TEXT("player_info{player?} -> location, rotation, vehicle telemetry, ragdoll/vehicle state, health"));

	// ---------------- Mapa ----------------

	RegisterCommand(TEXT("load_map"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			Respond(MakeError(TEXT("server gone")));
			return;
		}
		FString Map = GetString(Args, TEXT("map"));
		if (Map.IsEmpty())
		{
			Map = GetString(Args, TEXT("alias"));
		}
		const TOptional<bool> bListen = GetOptionalBool(Args, TEXT("listen"));
		FString JobId;
		FString Error;
		if (!Self->StartMapLoad(Map, GetString(Args, TEXT("options")), bListen.Get(false), JobId, Error))
		{
			Respond(MakeError(Error));
			return;
		}
		TSharedRef<FJsonObject> Result = MakeResult();
		Result->SetStringField(TEXT("job"), JobId);
		Result->SetStringField(TEXT("map"), Self->MapLoadTargetName);
		Respond(Result);
	}, TEXT("load_map{map|alias, options?, listen?} -> {job}. Alias en UAVDevToolsSettings::MapAliases; consultar con job_status"));

	// ---------------- Jugador ----------------

	RegisterCommand(TEXT("teleport"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const TOptional<float> X = GetOptionalFloat(Args, TEXT("x"));
		const TOptional<float> Y = GetOptionalFloat(Args, TEXT("y"));
		const TOptional<float> Z = GetOptionalFloat(Args, TEXT("z"));
		if (!X.IsSet() || !Y.IsSet() || !Z.IsSet())
		{
			Respond(MakeError(TEXT("teleport requires x, y, z")));
			return;
		}
		const TOptional<float> Yaw = GetOptionalFloat(Args, TEXT("yaw"));
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		const FString Cheat = Yaw.IsSet()
			? FString::Printf(TEXT("AVTeleportYaw %.2f %.2f %.2f %.2f"), X.GetValue(), Y.GetValue(), Z.GetValue(), Yaw.GetValue())
			: FString::Printf(TEXT("AVTeleport %.2f %.2f %.2f"), X.GetValue(), Y.GetValue(), Z.GetValue());
		if (ForwardIfClient(World, PC, Cheat, Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::Teleport(PC, FVector(X.GetValue(), Y.GetValue(), Z.GetValue()), Yaw)));
	}, TEXT("teleport{x, y, z, yaw?, player?} (cm, en vehiculo mueve el vehiculo)"));

	RegisterCommand(TEXT("ragdoll"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const FString State = GetString(Args, TEXT("state"), TEXT("Falling"));
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		if (ForwardIfClient(World, PC, FString::Printf(TEXT("AVSetRagdollState %s"), *State), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::SetRagdollState(PC, State)));
	}, TEXT("ragdoll{state?=Falling, player?} state: Normal|HitReaction|Falling|Unconscious|Recovering|Dead (Normal/Recovering = levantarse)"));

	RegisterCommand(TEXT("get_up"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		if (ForwardIfClient(World, PC, TEXT("AVGetUp"), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::GetUp(PC)));
	}, TEXT("get_up{player?} pide la recuperacion del ragdoll (P07)"));

	RegisterCommand(TEXT("impact"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const float Impulse = GetOptionalFloat(Args, TEXT("impulse")).Get(30000.f);
		const FString Type = GetString(Args, TEXT("type"), TEXT("Melee"));
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		if (ForwardIfClient(World, PC, FString::Printf(TEXT("AVImpactType %.1f %s"), Impulse, *Type), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::ApplyImpact(PC, Impulse, Type)));
	}, TEXT("impact{impulse?=30000, type?=Melee, player?} impacto sobre el jugador hacia donde mira la camara"));

	RegisterCommand(TEXT("god"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const TOptional<bool> bEnable = GetOptionalBool(Args, TEXT("enabled"));
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		const FString Cheat = bEnable.IsSet() ? FString::Printf(TEXT("AVSetGod %d"), bEnable.GetValue() ? 1 : 0) : FString(TEXT("AVGod"));
		if (ForwardIfClient(World, PC, Cheat, Respond))
		{
			return;
		}
		bool bEnabled = false;
		const AVDevTools::FActionResult Action = AVDevTools::SetGodMode(PC, bEnable, bEnabled);
		TSharedRef<FJsonObject> Result = FromAction(Action);
		if (Action.bOk)
		{
			Result->SetBoolField(TEXT("enabled"), bEnabled);
		}
		Respond(Result);
	}, TEXT("god{enabled?, player?} invulnerabilidad (sin 'enabled' alterna)"));

	// ---------------- Vehiculos ----------------

	RegisterCommand(TEXT("spawn_vehicle"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const FString Id = GetString(Args, TEXT("id"), TEXT("testcar"));
		const TOptional<float> X = GetOptionalFloat(Args, TEXT("x"));
		const TOptional<float> Y = GetOptionalFloat(Args, TEXT("y"));
		const TOptional<float> Z = GetOptionalFloat(Args, TEXT("z"));
		const TOptional<float> Yaw = GetOptionalFloat(Args, TEXT("yaw"));
		const bool bEnter = GetOptionalBool(Args, TEXT("enter")).Get(false);
		APlayerController* PC = Self->GetCommandPlayerController(Args);

		TOptional<FVector> Location;
		if (X.IsSet() && Y.IsSet())
		{
			Location = FVector(X.GetValue(), Y.GetValue(), Z.Get(0.f));
		}
		else if (X.IsSet() || Y.IsSet())
		{
			Respond(MakeError(TEXT("spawn_vehicle needs both x and y (or neither to spawn in front of the player)")));
			return;
		}

		// En cliente solo se puede pedir el spawn delante del jugador (el truco no lleva ubicacion).
		if (!AVDevTools::HasGameAuthority(World))
		{
			if (Location.IsSet())
			{
				Respond(MakeError(TEXT("on a client spawn_vehicle only supports spawning in front of the player (no x/y)")));
				return;
			}
			ForwardIfClient(World, PC, FString::Printf(TEXT("%s %s"), bEnter ? TEXT("AVSpawnVehicleEnter") : TEXT("AVSpawnVehicle"), *Id), Respond);
			return;
		}

		AActor* Vehicle = nullptr;
		const AVDevTools::FActionResult Action = AVDevTools::SpawnVehicle(World, PC, FName(*Id), Location, Yaw, bEnter, Vehicle);
		TSharedRef<FJsonObject> Result = FromAction(Action);
		if (Action.bOk && Vehicle)
		{
			Result->SetStringField(TEXT("vehicle"), Vehicle->GetName());
			Result->SetStringField(TEXT("class"), Vehicle->GetClass()->GetPathName());
			const FVector SpawnedAt = Vehicle->GetActorLocation();
			TSharedPtr<FJsonObject> LocationJson = MakeShared<FJsonObject>();
			LocationJson->SetNumberField(TEXT("x"), SpawnedAt.X);
			LocationJson->SetNumberField(TEXT("y"), SpawnedAt.Y);
			LocationJson->SetNumberField(TEXT("z"), SpawnedAt.Z);
			Result->SetObjectField(TEXT("location"), LocationJson);
		}
		Respond(Result);
	}, TEXT("spawn_vehicle{id?=testcar, x?, y?, z?, yaw?, enter?, player?} id de UAVDevToolsSettings::VehicleClasses, 'base' o ruta de clase"));

	RegisterCommand(TEXT("repair_vehicle"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		if (ForwardIfClient(World, PC, TEXT("AVRepairVehicle"), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::RepairVehicle(PC)));
	}, TEXT("repair_vehicle{player?} repara el vehiculo del jugador (o el mas cercano)"));

	RegisterCommand(TEXT("explode_vehicle"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		if (ForwardIfClient(World, PC, TEXT("AVExplodeVehicle"), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::ExplodeVehicle(PC)));
	}, TEXT("explode_vehicle{player?} hace explotar el vehiculo del jugador (o el mas cercano)"));

	RegisterCommand(TEXT("set_assist"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const FString Assist = GetString(Args, TEXT("assist"));
		const TOptional<bool> bEnable = GetOptionalBool(Args, TEXT("enabled"));
		APlayerController* PC = Self->GetCommandPlayerController(Args);
		// Las asistencias las replica P03 (SetAssistEnabled hace RPC al servidor si hace falta): no se reenvia.
		bool bEnabled = false;
		const AVDevTools::FActionResult Action = AVDevTools::SetAssist(PC, Assist, bEnable, bEnabled);
		TSharedRef<FJsonObject> Result = FromAction(Action);
		if (Action.bOk)
		{
			Result->SetBoolField(TEXT("enabled"), bEnabled);
		}
		Respond(Result);
	}, TEXT("set_assist{assist: ABS|TractionControl|Stability|SteeringAssist|AirControl, enabled?, player?} (sin 'enabled' alterna)"));

	// ---------------- Mundo ----------------

	RegisterCommand(TEXT("set_time"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const TOptional<float> Hours = GetOptionalFloat(Args, TEXT("hours"));
		if (!Hours.IsSet())
		{
			Respond(MakeError(TEXT("set_time requires hours")));
			return;
		}
		if (ForwardIfClient(World, Self->GetCommandPlayerController(Args), FString::Printf(TEXT("AVSetTime %.3f"), Hours.GetValue()), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::SetTimeOfDay(World, Hours.GetValue())));
	}, TEXT("set_time{hours} hora del dia [0..24)"));

	RegisterCommand(TEXT("set_weather"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		const FString Weather = GetString(Args, TEXT("weather"));
		if (ForwardIfClient(World, Self->GetCommandPlayerController(Args), FString::Printf(TEXT("AVSetWeather %s"), *Weather), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::SetWeather(World, Weather)));
	}, TEXT("set_weather{weather: Clear|Cloudy|Fog|Rain|Storm}"));

	RegisterCommand(TEXT("reset_breakables"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		if (ForwardIfClient(World, Self->GetCommandPlayerController(Args), TEXT("AVResetBreakables"), Respond))
		{
			return;
		}
		Respond(FromAction(AVDevTools::ResetBreakables(World)));
	}, TEXT("reset_breakables restaura todos los rompibles (P09)"));

	// ---------------- Bot (P17) ----------------

	RegisterCommand(TEXT("run_bot"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self || !Self->GetGameWorld())
		{
			Respond(NoWorldError());
			return;
		}

		UAVBotSequence* Sequence = nullptr;
		FString Error;
		const TArray<TSharedPtr<FJsonValue>>* StepsJson = nullptr;
		if (Args->TryGetArrayField(TEXT("steps"), StepsJson) && StepsJson)
		{
			// Secuencia en linea: cada paso usa los nombres de FAVBotStep (Name, Action, Axis, Value, Location, Route, Duration, ...).
			Sequence = NewObject<UAVBotSequence>(Self);
			Sequence->SequenceName = GetString(Args, TEXT("name"), TEXT("InlineSequence"));
			Sequence->GlobalTimeout = GetOptionalFloat(Args, TEXT("timeout")).Get(Sequence->GlobalTimeout);
			for (int32 Index = 0; Index < StepsJson->Num(); ++Index)
			{
				const TSharedPtr<FJsonValue>& StepValue = (*StepsJson)[Index];
				const TSharedPtr<FJsonObject>* StepObject = nullptr;
				FAVBotStep Step;
				if (!StepValue.IsValid() || !StepValue->TryGetObject(StepObject) || !StepObject || !StepObject->IsValid()
					|| !FJsonObjectConverter::JsonObjectToUStruct(StepObject->ToSharedRef(), &Step))
				{
					Respond(MakeError(FString::Printf(TEXT("invalid step %d"), Index)));
					return;
				}
				Sequence->Steps.Add(MoveTemp(Step));
			}
			if (Sequence->Steps.Num() == 0)
			{
				Respond(MakeError(TEXT("steps is empty")));
				return;
			}
		}
		else
		{
			Sequence = AVDevTools::ResolveBotSequence(GetString(Args, TEXT("sequence")), Self, Error);
			if (!Sequence)
			{
				Respond(MakeError(Error));
				return;
			}
		}

		FString JobId;
		if (!Self->StartBotJob(Sequence, Self->GetCommandPlayerController(Args), JobId, Error))
		{
			Respond(MakeError(Error));
			return;
		}
		TSharedRef<FJsonObject> Result = MakeResult();
		Result->SetStringField(TEXT("job"), JobId);
		Result->SetStringField(TEXT("sequence"), Sequence->GetEffectiveName());
		Result->SetNumberField(TEXT("steps"), Sequence->Steps.Num());
		Respond(Result);
	}, TEXT("run_bot{sequence | steps:[FAVBotStep...], name?, timeout?, player?} -> {job}. sequence: id de BotSequences, ruta de asset u 'onfoot_smoke'"));

	RegisterCommand(TEXT("stop_bot"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
		if (!Runner)
		{
			Respond(MakeError(TEXT("UAVBotRunnerSubsystem not available")));
			return;
		}
		const bool bWasRunning = Runner->IsRunning();
		Runner->StopSequence(true);
		TSharedRef<FJsonObject> Result = MakeResult();
		Result->SetBoolField(TEXT("was_running"), bWasRunning);
		Respond(Result);
	}, TEXT("stop_bot detiene la secuencia de bot en curso (queda fallida)"));

	RegisterCommand(TEXT("job_status"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			Respond(MakeError(TEXT("server gone")));
			return;
		}
		const FString JobId = GetString(Args, TEXT("job"));
		TSharedPtr<FJsonObject> JobJson = Self->GetJobJson(JobId);
		if (!JobJson.IsValid())
		{
			Respond(MakeError(FString::Printf(TEXT("unknown job '%s'"), *JobId)));
			return;
		}
		// Progreso parcial del bot mientras corre.
		if (JobId == Self->BotJobId)
		{
			UWorld* World = Self->BotJobWorld.Get();
			if (UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr)
			{
				if (Runner->IsRunning())
				{
					const TSharedPtr<FJsonObject> Progress = AVDevTools::JsonFromString(Runner->GetCurrentResult().ToJsonString());
					if (Progress.IsValid())
					{
						JobJson->SetObjectField(TEXT("progress"), Progress);
					}
				}
			}
		}
		Respond(JobJson.ToSharedRef());
	}, TEXT("job_status{job} -> {state: running|succeeded|failed, finished, success, elapsed_s, result?, progress?}"));

	// ---------------- Captura y consola ----------------

	RegisterCommand(TEXT("screenshot"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			Respond(MakeError(TEXT("server gone")));
			return;
		}
		FString Error;
		const FString Name = GetString(Args, TEXT("name"));
		const int32 Width = GetInt(Args, TEXT("width"), 0);
		const int32 Height = GetInt(Args, TEXT("height"), 0);
		// Copia del responder: si la cola falla hay que responder aca.
		FAVCommandResponder RespondCopy = Respond;
		if (!Self->QueueScreenshot(Name, Width, Height, MoveTemp(Respond), Error))
		{
			RespondCopy(MakeError(Error));
		}
	}, TEXT("screenshot{name?, width?, height?} -> {path, width, height} (PNG en Saved/<ScreenshotDirectory>; responde cuando se escribio)"));

	RegisterCommand(TEXT("exec"), [WeakThis](const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
	{
		UAVCommandServerSubsystem* Self = WeakThis.Get();
		UWorld* World = Self ? Self->GetGameWorld() : nullptr;
		if (!World)
		{
			Respond(NoWorldError());
			return;
		}
		if (!UAVDevToolsSettings::Get()->bAllowExecCommand)
		{
			Respond(MakeError(TEXT("exec is disabled (UAVDevToolsSettings::bAllowExecCommand)")));
			return;
		}
		const FString Command = GetString(Args, TEXT("command")).TrimStartAndEnd();
		if (Command.IsEmpty())
		{
			Respond(MakeError(TEXT("exec requires command")));
			return;
		}

		FString Output;
		bool bHandled = true;
		if (APlayerController* PC = Self->GetCommandPlayerController(Args))
		{
			// Pasa por el PlayerController: incluye trucos (cheat manager y extensiones).
			Output = PC->ConsoleCommand(Command, true);
		}
		else if (GEngine)
		{
			FStringOutputDevice OutputDevice;
			bHandled = GEngine->Exec(World, *Command, OutputDevice);
			Output = static_cast<const FString&>(OutputDevice);
		}
		TSharedRef<FJsonObject> Result = MakeResult();
		Result->SetStringField(TEXT("command"), Command);
		Result->SetStringField(TEXT("output"), Output);
		Result->SetBoolField(TEXT("handled"), bHandled);
		Respond(Result);
	}, TEXT("exec{command, player?} ejecuta un comando de consola y devuelve la salida"));
}
