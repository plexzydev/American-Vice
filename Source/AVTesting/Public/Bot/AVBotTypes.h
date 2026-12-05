// American Vice - P17 Jugador bot: tipos de pasos, condiciones y resultados.
// El bot juega como un usuario real: SOLO inyecta entradas de Enhanced Input sobre las acciones de UAVInputConfig.

#pragma once

#include "CoreMinimal.h"
#include "AVBotTypes.generated.h"

/** Accion que ejecuta un paso. Agregar SOLO al final (se serializa en assets). */
UENUM(BlueprintType)
enum class EAVBotAction : uint8
{
	Wait,            // No inyecta nada. Termina tras Duration (o cuando se cumplen las condiciones de exito).
	Move,            // Inyecta Move = Axis (X derecha, Y adelante) durante Duration.
	MoveToLocation,  // Camina hacia Location (relativo a la camara). Value = radio de llegada (cm, <=0 usa tuning). En vehiculo maneja hacia Location.
	Look,            // Inyecta Look (o VehicleLook en vehiculo) = Axis en unidades por segundo durante Duration.
	LookAtLocation,  // Gira la camara hasta mirar a Location (lazo cerrado). Value = tolerancia en grados (<=0 usa tuning).
	Jump,            // Pulsa Jump. Duration > 0 = mantener ese tiempo (salto variable).
	Sprint,          // Mantiene Sprint durante Duration (usar bHoldAfterStep para correr en los pasos siguientes).
	Crouch,          // Pulsa Crouch (alternar).
	Interact,        // Pulsa Interact (entrar/salir de vehiculo).
	Throttle,        // Inyecta VehicleThrottle = Value [0..1] durante Duration.
	Brake,           // Inyecta VehicleBrake = Value [0..1] durante Duration.
	Steer,           // Inyecta VehicleSteer = Value [-1..1] durante Duration.
	Handbrake,       // Mantiene VehicleHandbrake durante Duration.
	DriveRoute,      // Maneja por Route (puntos en mundo) a Value km/h. Termina al llegar al ultimo punto.
	StopVehicle,     // Frena hasta bajar de Value km/h (<=0 usa tuning). Suelta el freno al detenerse (evita reversa).
	ExitVehicle,     // Pulsa VehicleExit y espera a estar a pie.
	ConsoleCommand   // Ejecuta Command en la consola del PlayerController (preparacion de pruebas, no es entrada de juego).
};

/** Condicion observable del estado del jugador (solo lectura). Agregar SOLO al final. */
UENUM(BlueprintType)
enum class EAVBotCondition : uint8
{
	None,              // Siempre verdadera.
	Elapsed,           // Tiempo del paso >= Value (s).
	IsOnFoot,
	IsInVehicle,
	IsDriver,
	SpeedAboveKmh,     // Velocidad (vehiculo si esta en uno, si no el personaje) > Value.
	SpeedBelowKmh,     // Velocidad < Value.
	NearLocation,      // Distancia a Location <= Radius (cm).
	IsRagdoll,
	IsGrounded,
	IsInAir,
	VehicleUpright,
	VehicleUpsideDown
};

USTRUCT(BlueprintType)
struct AVTESTING_API FAVBotConditionSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	EAVBotCondition Condition = EAVBotCondition::None;

	/** Parametro numerico (segundos para Elapsed, km/h para Speed*). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float Value = 0.f;

	/** Punto en mundo para NearLocation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FVector Location = FVector::ZeroVector;

	/** Radio en cm para NearLocation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot", meta = (ClampMin = "0"))
	float Radius = 200.f;

	/** Invierte el resultado. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	bool bNegate = false;
};

/**
 * Un paso de la secuencia.
 * Exito: si hay SuccessConditions, cuando TODAS son verdaderas; si no hay, cuando la accion termina.
 * Falla: cualquier FailCondition verdadera, o Timeout (> 0) vencido sin exito.
 * La entrada de la accion se inyecta mientras la accion no termino; al terminar el paso se suelta
 * (salvo bHoldAfterStep).
 */
USTRUCT(BlueprintType)
struct AVTESTING_API FAVBotStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	EAVBotAction Action = EAVBotAction::Wait;

	/** Move / Look: valor del eje 2D. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FVector2D Axis = FVector2D::ZeroVector;

	/** Parametro numerico segun la accion (ver EAVBotAction). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float Value = 0.f;

	/** MoveToLocation / LookAtLocation: punto en mundo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FVector Location = FVector::ZeroVector;

	/** DriveRoute: puntos en mundo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	TArray<FVector> Route;

	/** Acciones temporizadas: segundos que dura la entrada. <= 0 con condiciones de exito = mantener hasta cumplirlas. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot", meta = (ClampMin = "0"))
	float Duration = 0.f;

	/** ConsoleCommand: comando a ejecutar. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FString Command;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	TArray<FAVBotConditionSpec> SuccessConditions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	TArray<FAVBotConditionSpec> FailConditions;

	/** Segundos maximos del paso (<= 0 = sin limite, solo aplica el GlobalTimeout de la secuencia). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float Timeout = 10.f;

	/** Si falla, se registra y se sigue con el proximo paso (la secuencia igual queda como fallida). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	bool bContinueOnFailure = false;

	/** Si el paso tiene exito, sus entradas mantenidas (no pulsos) siguen activas en los pasos siguientes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	bool bHoldAfterStep = false;

	/** Suelta todas las entradas mantenidas por pasos anteriores al empezar este paso. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	bool bReleaseHeldInputs = false;
};

USTRUCT(BlueprintType)
struct AVTESTING_API FAVBotStepResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	int32 StepIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	FString StepName;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	float DurationSeconds = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	FString Message;
};

USTRUCT(BlueprintType)
struct AVTESTING_API FAVBotRunResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	FString SequenceName;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	bool bFinished = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	float TotalSeconds = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	TArray<FAVBotStepResult> Steps;

	UPROPERTY(BlueprintReadOnly, Category = "Bot")
	FString FailureReason;

	/** JSON legible (lo usan el log en disco, P18 job_status y P19). */
	FString ToJsonString() const;
};

/** Ajustes de los controladores del bot (camara, caminar, manejo). Defaults en UAVBotSettings; override por secuencia. */
USTRUCT(BlueprintType)
struct AVTESTING_API FAVBotTuning
{
	GENERATED_BODY()

	// ---- Pulsos ----
	/** Segundos que se mantiene una pulsacion (Jump/Crouch/Interact/VehicleExit). Siempre al menos 2 frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pulse", meta = (ClampMin = "0.01"))
	float PulseSeconds = 0.12f;

	// ---- A pie ----
	/** Radio de llegada por defecto de MoveToLocation (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnFoot", meta = (ClampMin = "1"))
	float ArriveRadius = 120.f;

	/** Distancia (cm) desde la que se reduce el eje de movimiento al acercarse. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnFoot", meta = (ClampMin = "0"))
	float MoveSlowRadius = 300.f;

	/** Escala minima del eje al acercarse [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnFoot", meta = (ClampMin = "0", ClampMax = "1"))
	float MinMoveScale = 0.35f;

	/** MoveToLocation tambien gira la camara hacia el destino (como haria un jugador). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnFoot")
	bool bTurnCameraWhenMoving = true;

	// ---- Camara ----
	/** Velocidad maxima de giro de camara del bot (grados/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "1"))
	float LookMaxRateDegPerSec = 360.f;

	/** Respuesta proporcional del giro (1/s): tasa = error * Responsiveness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0.1"))
	float LookResponsiveness = 6.f;

	/** Tolerancia por defecto de LookAtLocation (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0.1"))
	float LookToleranceDeg = 3.f;

	/** Grados de rotacion de control por unidad de Look inyectada (X yaw, Y pitch). Estimacion inicial; se autocalibra si bAutoCalibrateLook. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector2D LookDegreesPerUnit = FVector2D(1.f, 1.f);

	/** Mide la respuesta real de la rotacion de control (signo y escala) y corrige LookDegreesPerUnit en runtime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bAutoCalibrateLook = true;

	// ---- Manejo ----
	/** Radio (cm) para dar por alcanzado un punto intermedio de la ruta. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "10"))
	float WaypointRadius = 600.f;

	/** Radio (cm) para dar por alcanzado el ultimo punto. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "10"))
	float FinalWaypointRadius = 400.f;

	/** Angulo al punto (grados) que produce volante a fondo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "1"))
	float FullSteerAngleDeg = 35.f;

	/** Velocidad maxima de cambio del volante (unidades/s) para no dar volantazos. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0.1"))
	float SteerRatePerSec = 4.f;

	/** Angulo (grados) a partir del cual se aplica la reduccion de velocidad en curva completa. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "1"))
	float CornerSlowdownAngleDeg = 60.f;

	/** Factor de velocidad objetivo en curva cerrada [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0", ClampMax = "1"))
	float CornerSpeedFactor = 0.5f;

	/** Velocidad objetivo por defecto de DriveRoute si Value <= 0 (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "1"))
	float DefaultRouteSpeedKmh = 40.f;

	/** Desaceleracion (m/s2) usada para llegar suave al ultimo punto de la ruta. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0.5"))
	float ApproachDecelMps2 = 4.f;

	/** Acelerador por km/h de error de velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0"))
	float ThrottleGain = 0.08f;

	/** Freno por km/h de exceso de velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0"))
	float BrakeGain = 0.06f;

	/** Exceso de velocidad tolerado antes de frenar (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0"))
	float SpeedDeadbandKmh = 3.f;

	/** Por debajo de esta velocidad (km/h) no se frena (el freno haria reversa) y StopVehicle termina. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0.1"))
	float StopSpeedKmh = 2.f;

	/** Si manejando la velocidad queda bajo esto (km/h) durante StuckSeconds, el paso falla. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive", meta = (ClampMin = "0"))
	float StuckSpeedKmh = 1.f;

	/** <= 0 desactiva la deteccion de atasco. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drive")
	float StuckSeconds = 6.f;
};
