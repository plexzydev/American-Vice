// American Vice - P18: servidor de comandos local para agentes/herramientas (solo builds no-shipping).
//
// Protocolo HTTP (HTTPServer de Unreal, escucha SOLO en loopback; puerto en UAVDevToolsSettings):
//   POST /command  body {"id":"opcional","cmd":"<nombre>","args":{...}}
//                  -> {"id":...,"ok":true,"result":{...}}  o  {"id":...,"ok":false,"error":"..."}
//   GET  /status   -> version, mapa, modo de red, fps, puerto
//   GET  /commands -> lista de comandos con ayuda
// Los handlers corren en el game thread. Operaciones largas (cargar mapa, bot) devuelven {"job":"<id>"} y se
// consultan con job_status{job}. Otros paquetes pueden sumar comandos con RegisterCommand (ej. P19 "run_tests").
// Convencion de respuesta: el handler llama Respond(Result) UNA vez; si Result tiene el campo string "error",
// la respuesta es ok=false. Usar MakeResult()/MakeError() como atajos.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "AVCommandServerSubsystem.generated.h"

class FJsonObject;
class IHttpRouter;
class UWorld;
class APlayerController;
class UAVBotSequence;
struct FHttpServerRequest;
struct FHttpServerResponse;
struct FHttpRouteHandleInternal;
struct FAVPendingHttpRequest;

using FAVCommandResponder = TFunction<void(TSharedRef<FJsonObject> Result)>;
using FAVCommandHandler = TFunction<void(const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)>;

/** Estado de un trabajo largo (carga de mapa, bot, o los que registren otros paquetes). */
enum class EAVCommandJobState : uint8
{
	Running,
	Succeeded,
	Failed
};

/** Trabajo largo consultable con job_status. No es UObject: vive solo en el subsistema. */
struct FAVCommandJob
{
	FString Id;
	FString Type;
	FString Target;
	EAVCommandJobState State = EAVCommandJobState::Running;
	double StartTime = 0.0;
	double EndTime = 0.0;
	FString Error;
	TSharedPtr<FJsonObject> Result;
};

/** Comando registrado: handler + ayuda. */
struct FAVRegisteredCommand
{
	FAVCommandHandler Handler;
	FString Help;
};

/** Captura en cola (una sola en vuelo a la vez). */
struct FAVPendingScreenshot
{
	FString Path;
	int32 Width = 0;
	int32 Height = 0;
	double RequestTime = 0.0;
	bool bRequested = false;
	FAVCommandResponder Respond;
};

UCLASS()
class AVTESTING_API UAVCommandServerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// ---- USubsystem ----
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---- Contrato P18 ----
	/** Registra (o reemplaza) un comando. Name sin distincion de mayusculas. */
	void RegisterCommand(FName Name, FAVCommandHandler Handler, const FString& Help);

	/** Quita un comando registrado. */
	void UnregisterCommand(FName Name);

	/** true si el listener HTTP esta escuchando. */
	bool IsServerRunning() const { return bServerRunning; }

	/** Puerto real (puede diferir del configurado si estaba ocupado). 0 si no corre. */
	int32 GetPort() const { return bServerRunning ? Port : 0; }

	// ---- API C++ adicional (pruebas automaticas, otros paquetes) ----
	/** Ejecuta un comando sin HTTP. Respond se llama una vez (sincrono o en un frame posterior). */
	void ExecuteCommand(FName Name, const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond);

	bool HasCommand(FName Name) const { return Commands.Contains(Name); }

	/** Crea un job en estado Running y devuelve su id. */
	FString CreateJob(const FString& Type, const FString& Target);

	/** Termina un job (Result opcional). */
	void CompleteJob(const FString& JobId, bool bSuccess, TSharedPtr<FJsonObject> Result, const FString& Error = FString());

	/** Estado de un job como JSON; nullptr si no existe. */
	TSharedPtr<FJsonObject> GetJobJson(const FString& JobId) const;

	/** FPS suavizado (actualizado cada frame por el ticker). */
	float GetSmoothedFps() const { return SmoothedFps; }

	/** Atajos de respuesta. */
	static TSharedRef<FJsonObject> MakeResult();
	static TSharedRef<FJsonObject> MakeError(const FString& Message);

	/** Subsistema del primer GameInstance de juego que lo tenga (nullptr si el servidor esta apagado). */
	static UAVCommandServerSubsystem* Get(const UObject* WorldContext);

private:
	// ---- Servidor HTTP ----
	bool StartServer();
	void StopServer();
	bool HandleHttpRequest(int32 RouteId, const FHttpServerRequest& Request, const TFunction<void(TUniquePtr<FHttpServerResponse>&&)>& OnComplete);
	bool IsRequestAllowed(const FHttpServerRequest& Request, FString& OutReason) const;
	void WriteServerInfoFile() const;
	void DeleteServerInfoFile() const;
	TSharedRef<FJsonObject> BuildStatusJson() const;
	TSharedRef<FJsonObject> BuildCommandListJson() const;

	// ---- Tick (FTSTicker: corre aunque el juego este en pausa o cambiando de mapa) ----
	bool HandleTick(float DeltaTime);
	void TickPendingRequests(double Now);
	void TickMapLoadJob(double Now);
	void TickBotJob(double Now);
	void TickScreenshots(double Now);
	void TickAutoEnableCheats();
	void TrimJobHistory();

	// ---- Comandos integrados (AVCommandServerCommands.cpp) ----
	void RegisterBuiltInCommands();
	UWorld* GetGameWorld() const;
	APlayerController* GetCommandPlayerController(const TSharedRef<FJsonObject>& Args) const;
	bool StartMapLoad(const FString& MapOrAlias, const FString& Options, bool bListen, FString& OutJobId, FString& OutError);
	bool StartBotJob(UAVBotSequence* Sequence, APlayerController* PC, FString& OutJobId, FString& OutError);
	bool QueueScreenshot(const FString& Name, int32 Width, int32 Height, FAVCommandResponder Respond, FString& OutError);
	void RequestNextScreenshot();
	void HandleScreenshotCaptured(int32 InWidth, int32 InHeight, const TArray<FColor>& InColors);
	void FinishCurrentScreenshot(TSharedRef<FJsonObject> Result);

	TMap<FName, FAVRegisteredCommand> Commands;
	TMap<FString, FAVCommandJob> Jobs;
	int32 NextJobNumber = 1;

	TSharedPtr<IHttpRouter> Router;
	TArray<TSharedPtr<const FHttpRouteHandleInternal>> RouteHandles;
	TArray<TSharedPtr<FAVPendingHttpRequest>> PendingRequests;
	int32 Port = 0;
	bool bServerRunning = false;
	double StartTimeSeconds = 0.0;

	FTSTicker::FDelegateHandle TickerHandle;
	float SmoothedFps = 0.f;
	double LastCheatCheckTime = 0.0;

	// Job de carga de mapa en curso.
	FString MapLoadJobId;
	FString MapLoadTargetName;
	TWeakObjectPtr<UWorld> MapLoadPreviousWorld;

	// Job de bot en curso (P17).
	FString BotJobId;
	TWeakObjectPtr<UWorld> BotJobWorld;

	/** Mantiene vivas las secuencias de bot cargadas o creadas en linea mientras corren. */
	UPROPERTY(Transient)
	TObjectPtr<UAVBotSequence> ActiveBotSequence;

	TArray<FAVPendingScreenshot> ScreenshotQueue;
	FDelegateHandle ScreenshotCapturedHandle;
};
