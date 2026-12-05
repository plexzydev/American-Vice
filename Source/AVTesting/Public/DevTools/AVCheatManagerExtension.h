// American Vice - P18: trucos de consola para probar a mano (solo builds no-shipping, el cheat manager no existe en Shipping).
// Se agrega solo a cada UCheatManager al crearse (UCheatManager::RegisterForOnCheatManagerCreated), sin tocar el modulo AmericanVice.
// Red: los trucos que cambian estado de juego se ejecutan en el servidor; en un cliente se reenvian con ServerExec
// (el servidor necesita cheats habilitados para ese jugador: PIE siempre; servidor dedicado via bAutoEnableCheatsForRemotePlayers).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CheatManager.h"
#include "AVCheatManagerExtension.generated.h"

class UAVBotSequence;

UCLASS(NotBlueprintable)
class AVTESTING_API UAVCheatManagerExtension : public UCheatManagerExtension
{
	GENERATED_BODY()

public:
	UAVCheatManagerExtension();

	// ---- Contrato P18 ----

	/** Spawnea un vehiculo delante del jugador (id de UAVDevToolsSettings::VehicleClasses, 'base' o ruta de clase). */
	UFUNCTION(Exec)
	void AVSpawnVehicle(FName VehicleId);

	/** Teletransporta al jugador (o su vehiculo) a X Y Z en cm. */
	UFUNCTION(Exec)
	void AVTeleport(float X, float Y, float Z);

	/** Hora del dia [0..24). */
	UFUNCTION(Exec)
	void AVSetTime(float Hours);

	/** Clima: Clear, Cloudy, Fog, Rain, Storm. */
	UFUNCTION(Exec)
	void AVSetWeather(FName Weather);

	/** Ragdoll completo (Falling) heredando la velocidad actual. */
	UFUNCTION(Exec)
	void AVRagdoll();

	/** Levantarse del ragdoll (P07). */
	UFUNCTION(Exec)
	void AVGetUp();

	/** Impacto (tipo Melee) sobre el jugador hacia donde mira la camara. */
	UFUNCTION(Exec)
	void AVImpact(float Impulse);

	/** Repara el vehiculo del jugador (o el mas cercano). */
	UFUNCTION(Exec)
	void AVRepairVehicle();

	/** Hace explotar el vehiculo del jugador (o el mas cercano). */
	UFUNCTION(Exec)
	void AVExplodeVehicle();

	/** Alterna invulnerabilidad. */
	UFUNCTION(Exec)
	void AVGod();

	/** Corre una secuencia de bot (id de UAVDevToolsSettings::BotSequences, ruta de asset u 'onfoot_smoke'). Local. */
	UFUNCTION(Exec)
	void AVRunBot(FName SequenceId);

	/** Detiene el bot. */
	UFUNCTION(Exec)
	void AVStopBot();

	/** Muestra FPS, tiempos de hilo, memoria y contadores (pantalla + log). */
	UFUNCTION(Exec)
	void AVStats();

	/** Restaura todos los rompibles (P09). */
	UFUNCTION(Exec)
	void AVResetBreakables();

	/** Alterna una asistencia del vehiculo: ABS, TractionControl, Stability, SteeringAssist, AirControl. */
	UFUNCTION(Exec)
	void AVToggleAssist(FName Assist);

	// ---- Extras (tambien los usa el servidor de comandos para reenviar desde clientes) ----

	/** Teleport con orientacion. */
	UFUNCTION(Exec)
	void AVTeleportYaw(float X, float Y, float Z, float Yaw);

	/** Spawnea y pide entrar como conductor (P13). */
	UFUNCTION(Exec)
	void AVSpawnVehicleEnter(FName VehicleId);

	/** Estado de ragdoll explicito: Normal, HitReaction, Falling, Unconscious, Recovering, Dead. */
	UFUNCTION(Exec)
	void AVSetRagdollState(FName State);

	/** Impacto con tipo (EAVImpactType: Bullet, Melee, Explosion, VehicleHit, Fall, Collision, Fire). */
	UFUNCTION(Exec)
	void AVImpactType(float Impulse, FName ImpactType);

	/** Invulnerabilidad explicita (1/0). */
	UFUNCTION(Exec)
	void AVSetGod(bool bEnabled);

	/** Asistencia explicita (1/0). */
	UFUNCTION(Exec)
	void AVSetAssist(FName Assist, bool bEnabled);

	/** Imprime posicion, vehiculo y estados del jugador. */
	UFUNCTION(Exec)
	void AVPlayerInfo();

	/** Estado del servidor de comandos (puerto). */
	UFUNCTION(Exec)
	void AVCommandServer();

private:
	/** En cliente reenvia el comando al servidor. Devuelve true si se reenvio (el llamador no debe seguir). */
	bool ForwardIfClient(const FString& Command) const;

	/** Mensaje a consola del jugador + log (+ pantalla si bOnScreen). */
	void Report(bool bOk, const FString& Message, bool bOnScreen = true) const;

	/** Registro global (una vez por proceso): agregar la extension a cada cheat manager y habilitar cheats al loguear. */
	static void RegisterGlobalHooks();

	/** Secuencia de bot en curso lanzada desde la consola (evita que el GC la libere). */
	UPROPERTY(Transient)
	TObjectPtr<UAVBotSequence> RunningBotSequence;
};
