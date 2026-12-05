// American Vice - P18: acciones de debug compartidas por el servidor de comandos y la consola de trucos.
// Interno del modulo AVTesting. Todas las acciones que cambian estado de juego requieren autoridad
// (servidor o standalone); el llamador reenvia al servidor si esta en un cliente.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

class UWorld;
class APlayerController;
class APawn;
class AActor;
class AAVVehicleBase;
class UAVBotSequence;
class FJsonObject;

namespace AVDevTools
{
	/** Resultado de una accion: ok + mensaje legible. */
	struct FActionResult
	{
		bool bOk = false;
		FString Message;

		static FActionResult Ok(const FString& InMessage = FString())
		{
			FActionResult R;
			R.bOk = true;
			R.Message = InMessage;
			return R;
		}

		static FActionResult Fail(const FString& InMessage)
		{
			FActionResult R;
			R.bOk = false;
			R.Message = InMessage;
			return R;
		}
	};

	/** true si este mundo tiene autoridad de juego (standalone, listen o dedicado). */
	bool HasGameAuthority(const UWorld* World);

	/** PlayerIndex >= 0: ese jugador (en servidor, cualquiera). Si no: primer jugador local; si no hay, el primero del mundo. */
	APlayerController* ResolvePlayerController(UWorld* World, int32 PlayerIndex = INDEX_NONE);

	/** Personaje del jugador: el pawn a pie, o el conductor si el controller posee un vehiculo. */
	APawn* GetCharacterPawn(APlayerController* PC);

	/** Vehiculo del jugador: el poseido, el ocupado (P13) o, si va a pie, el mas cercano dentro de NearbyVehicleRadius. */
	AAVVehicleBase* GetPlayerVehicle(APlayerController* PC, bool bAllowNearby = true);

	/** Reenvia un truco al servidor (cliente). Devuelve false si no se pudo. */
	bool ForwardCheatToServer(APlayerController* PC, const FString& CheatCommand);

	// ---- Acciones (autoridad) ----
	FActionResult Teleport(APlayerController* PC, const FVector& Location, const TOptional<float>& Yaw);
	FActionResult SpawnVehicle(UWorld* World, APlayerController* PC, FName VehicleId, const TOptional<FVector>& Location,
		const TOptional<float>& Yaw, bool bEnter, AActor*& OutVehicle);
	FActionResult SetTimeOfDay(UWorld* World, float Hours);
	FActionResult SetWeather(UWorld* World, const FString& WeatherName);
	FActionResult SetRagdollState(APlayerController* PC, const FString& StateName);
	FActionResult StartRagdoll(APlayerController* PC);
	FActionResult GetUp(APlayerController* PC);
	/** Impacto sobre el personaje del jugador en la direccion de la camara. ImpactTypeName = nombre de EAVImpactType. */
	FActionResult ApplyImpact(APlayerController* PC, float Impulse, const FString& ImpactTypeName = TEXT("Melee"));
	FActionResult RepairVehicle(APlayerController* PC);
	FActionResult ExplodeVehicle(APlayerController* PC);
	FActionResult SetGodMode(APlayerController* PC, const TOptional<bool>& bEnable, bool& bOutEnabled);
	FActionResult ResetBreakables(UWorld* World);
	FActionResult SetAssist(APlayerController* PC, const FString& AssistName, const TOptional<bool>& bEnable, bool& bOutEnabled);

	// ---- Bot (P17), local ----
	/**
	 * Id de UAVDevToolsSettings::BotSequences, ruta de asset, o secuencia integrada de P17 ("onfoot_smoke").
	 * Carga sincrona. Las integradas se crean con Outer (el llamador debe mantenerlas vivas).
	 */
	UAVBotSequence* ResolveBotSequence(const FString& SequenceId, UObject* Outer, FString& OutError);

	// ---- Lectura ----
	/** fps, frame_ms, game_ms, render_ms, gpu_ms, memoria, actores, vehiculos, ragdolls, piezas. */
	TSharedRef<FJsonObject> GatherStats(UWorld* World, float SmoothedFps);

	/** Posicion, rotacion, pawn, vehiculo y telemetria del jugador. */
	TSharedRef<FJsonObject> GatherPlayerInfo(APlayerController* PC);

	/** Nombre corto del mapa actual sin prefijo PIE. */
	FString GetCleanMapName(const UWorld* World);

	/** NM_* legible. */
	FString GetNetModeName(const UWorld* World);

	/** Serializa JSON (condensado por defecto). */
	FString JsonToString(const TSharedRef<FJsonObject>& Object, bool bPretty = false);

	/** Parsea un objeto JSON; nullptr si no es valido. */
	TSharedPtr<FJsonObject> JsonFromString(const FString& Text);
}
