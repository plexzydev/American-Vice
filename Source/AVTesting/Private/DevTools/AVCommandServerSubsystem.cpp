// American Vice - P18: servidor HTTP local, despacho de comandos, jobs y capturas.
// Los comandos integrados estan en AVCommandServerCommands.cpp.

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
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CheatManager.h"
#include "UnrealClient.h"
#include "ImageUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreMisc.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "GeneralProjectSettings.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

#if AV_WITH_DEV_TOOLS
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpPath.h"
#include "HttpRouteHandle.h"
#include "HttpRequestHandler.h"
#include "HttpResultCallback.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "HttpServerConstants.h"
#include "IPAddress.h"
#endif

/** Pedido HTTP esperando respuesta (la respuesta puede llegar frames despues). */
struct FAVPendingHttpRequest
{
	FString Id;
	FString Command;
	double StartTime = 0.0;
	bool bDone = false;
#if AV_WITH_DEV_TOOLS
	FHttpResultCallback OnComplete;
#endif
};

namespace AVCommandServerPrivate
{
	enum ERouteId : int32
	{
		Route_Command = 0,
		Route_Status = 1,
		Route_Commands = 2
	};

	/** Puertos ya usados por otros GameInstance de este proceso (varias instancias PIE comparten el modulo HTTPServer). */
	static TSet<int32> GClaimedPorts;

	/** {"id","ok","result"|"error"} segun la convencion de errores. */
	TSharedRef<FJsonObject> MakeEnvelope(const FString& Id, const TSharedRef<FJsonObject>& Result)
	{
		TSharedRef<FJsonObject> Envelope = MakeShared<FJsonObject>();
		Envelope->SetStringField(TEXT("id"), Id);
		FString Error;
		if (Result->TryGetStringField(TEXT("error"), Error))
		{
			Envelope->SetBoolField(TEXT("ok"), false);
			Envelope->SetStringField(TEXT("error"), Error);
		}
		else
		{
			const TSharedPtr<FJsonObject> ResultPtr = Result;
			Envelope->SetBoolField(TEXT("ok"), true);
			Envelope->SetObjectField(TEXT("result"), ResultPtr);
		}
		return Envelope;
	}

	bool IsLoopbackAddress(const FString& Ip)
	{
		return Ip.StartsWith(TEXT("127.")) || Ip.Equals(TEXT("::1")) || Ip.Equals(TEXT("[::1]"))
			|| Ip.StartsWith(TEXT("::ffff:127."), ESearchCase::IgnoreCase);
	}

	/** "127.0.0.1:30080" / "localhost" / "[::1]:30080" -> true. */
	bool IsLoopbackHost(const FString& HostHeader)
	{
		FString Host = HostHeader.TrimStartAndEnd().ToLower();
		if (Host.StartsWith(TEXT("[")))
		{
			int32 CloseIndex = INDEX_NONE;
			if (Host.FindChar(TEXT(']'), CloseIndex))
			{
				Host = Host.Left(CloseIndex + 1);
			}
		}
		else
		{
			int32 ColonIndex = INDEX_NONE;
			if (Host.FindLastChar(TEXT(':'), ColonIndex))
			{
				Host = Host.Left(ColonIndex);
			}
		}
		return Host == TEXT("127.0.0.1") || Host == TEXT("localhost") || Host == TEXT("[::1]");
	}

	FString JobStateToString(EAVCommandJobState State)
	{
		switch (State)
		{
		case EAVCommandJobState::Running:   return TEXT("running");
		case EAVCommandJobState::Succeeded: return TEXT("succeeded");
		case EAVCommandJobState::Failed:    return TEXT("failed");
		default:                            return TEXT("unknown");
		}
	}

	FString GetServerInfoFilePath(int32 InPort)
	{
		return FPaths::ProjectSavedDir() / TEXT("AVCommandServer") / FString::Printf(TEXT("Server_%d.json"), InPort);
	}

#if AV_WITH_DEV_TOOLS
	TUniquePtr<FHttpServerResponse> MakeJsonHttpResponse(EHttpServerResponseCodes Code, const TSharedRef<FJsonObject>& Body)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(AVDevTools::JsonToString(Body), TEXT("application/json"));
		Response->Code = Code;
		return Response;
	}

	TUniquePtr<FHttpServerResponse> MakeJsonHttpError(EHttpServerResponseCodes Code, const FString& Id, const FString& Message)
	{
		return MakeJsonHttpResponse(Code, MakeEnvelope(Id, UAVCommandServerSubsystem::MakeError(Message)));
	}
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------------------------------------------------

bool UAVCommandServerSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if AV_WITH_DEV_TOOLS
	if (!Super::ShouldCreateSubsystem(Outer) || IsRunningCommandlet())
	{
		return false;
	}
	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	if (!Settings->bEnableCommandServer)
	{
		return false;
	}
	// En el editor solo existe un GameInstance durante PIE.
	if (GIsEditor && !Settings->bStartInPIE)
	{
		return false;
	}
	return true;
#else
	return false;
#endif
}

void UAVCommandServerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	StartTimeSeconds = FPlatformTime::Seconds();
	RegisterBuiltInCommands();
	StartServer();

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAVCommandServerSubsystem::HandleTick), 0.f);
}

void UAVCommandServerSubsystem::Deinitialize()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}

	// Responder lo pendiente para no dejar clientes colgados.
	for (const TSharedPtr<FAVPendingHttpRequest>& Pending : PendingRequests)
	{
		if (Pending.IsValid() && !Pending->bDone)
		{
			Pending->bDone = true;
#if AV_WITH_DEV_TOOLS
			if (Pending->OnComplete)
			{
				Pending->OnComplete(AVCommandServerPrivate::MakeJsonHttpError(EHttpServerResponseCodes::ServiceUnavail, Pending->Id, TEXT("command server shutting down")));
			}
#endif
		}
	}
	PendingRequests.Reset();

	TArray<FAVPendingScreenshot> Shots = MoveTemp(ScreenshotQueue);
	ScreenshotQueue.Reset();
	for (FAVPendingScreenshot& Shot : Shots)
	{
		if (Shot.Respond)
		{
			Shot.Respond(MakeError(TEXT("command server shutting down")));
		}
	}
	if (ScreenshotCapturedHandle.IsValid())
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotCapturedHandle);
		ScreenshotCapturedHandle.Reset();
	}

	for (TPair<FString, FAVCommandJob>& Pair : Jobs)
	{
		if (Pair.Value.State == EAVCommandJobState::Running)
		{
			Pair.Value.State = EAVCommandJobState::Failed;
			Pair.Value.Error = TEXT("command server shutting down");
		}
	}
	MapLoadJobId.Reset();
	BotJobId.Reset();
	ActiveBotSequence = nullptr;

	StopServer();
	Commands.Reset();

	Super::Deinitialize();
}

UAVCommandServerSubsystem* UAVCommandServerSubsystem::Get(const UObject* WorldContext)
{
	UWorld* World = (GEngine && WorldContext) ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UAVCommandServerSubsystem>() : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Registro y ejecucion de comandos
// ---------------------------------------------------------------------------------------------------------------------

void UAVCommandServerSubsystem::RegisterCommand(FName Name, FAVCommandHandler Handler, const FString& Help)
{
	if (Name.IsNone() || !Handler)
	{
		UE_LOG(LogAVCommandServer, Warning, TEXT("RegisterCommand: nombre o handler invalido"));
		return;
	}
	if (Commands.Contains(Name))
	{
		UE_LOG(LogAVCommandServer, Log, TEXT("RegisterCommand: reemplazando '%s'"), *Name.ToString());
	}
	FAVRegisteredCommand& Entry = Commands.FindOrAdd(Name);
	Entry.Handler = MoveTemp(Handler);
	Entry.Help = Help;
}

void UAVCommandServerSubsystem::UnregisterCommand(FName Name)
{
	Commands.Remove(Name);
}

void UAVCommandServerSubsystem::ExecuteCommand(FName Name, const TSharedRef<FJsonObject>& Args, FAVCommandResponder Respond)
{
	if (!Respond)
	{
		Respond = [](TSharedRef<FJsonObject>) {};
	}

	const FAVRegisteredCommand* Entry = Commands.Find(Name);
	if (!Entry || !Entry->Handler)
	{
		Respond(MakeError(FString::Printf(TEXT("unknown command '%s' (see list_commands)"), *Name.ToString())));
		return;
	}

	UE_LOG(LogAVCommandServer, Log, TEXT("Comando: %s %s"), *Name.ToString(), *AVDevTools::JsonToString(Args));

	// Copia del handler: un comando podria (des)registrar comandos mientras corre.
	const FAVCommandHandler Handler = Entry->Handler;
	Handler(Args, MoveTemp(Respond));
}

TSharedRef<FJsonObject> UAVCommandServerSubsystem::MakeResult()
{
	return MakeShared<FJsonObject>();
}

TSharedRef<FJsonObject> UAVCommandServerSubsystem::MakeError(const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("error"), Message.IsEmpty() ? FString(TEXT("unknown error")) : Message);
	return Result;
}

// ---------------------------------------------------------------------------------------------------------------------
// Jobs
// ---------------------------------------------------------------------------------------------------------------------

FString UAVCommandServerSubsystem::CreateJob(const FString& Type, const FString& Target)
{
	const FString JobId = FString::Printf(TEXT("%s-%d"), *Type, NextJobNumber++);
	FAVCommandJob& Job = Jobs.Add(JobId);
	Job.Id = JobId;
	Job.Type = Type;
	Job.Target = Target;
	Job.State = EAVCommandJobState::Running;
	Job.StartTime = FPlatformTime::Seconds();
	TrimJobHistory();
	return JobId;
}

void UAVCommandServerSubsystem::CompleteJob(const FString& JobId, bool bSuccess, TSharedPtr<FJsonObject> Result, const FString& Error)
{
	FAVCommandJob* Job = Jobs.Find(JobId);
	if (!Job)
	{
		return;
	}
	Job->State = bSuccess ? EAVCommandJobState::Succeeded : EAVCommandJobState::Failed;
	Job->EndTime = FPlatformTime::Seconds();
	Job->Result = Result;
	Job->Error = Error;
	UE_LOG(LogAVCommandServer, Log, TEXT("Job %s %s %s"), *JobId, bSuccess ? TEXT("OK") : TEXT("FALLO"), *Error);
}

TSharedPtr<FJsonObject> UAVCommandServerSubsystem::GetJobJson(const FString& JobId) const
{
	const FAVCommandJob* Job = Jobs.Find(JobId);
	if (!Job)
	{
		return nullptr;
	}
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("job"), Job->Id);
	Json->SetStringField(TEXT("type"), Job->Type);
	Json->SetStringField(TEXT("target"), Job->Target);
	Json->SetStringField(TEXT("state"), AVCommandServerPrivate::JobStateToString(Job->State));
	Json->SetBoolField(TEXT("finished"), Job->State != EAVCommandJobState::Running);
	Json->SetBoolField(TEXT("success"), Job->State == EAVCommandJobState::Succeeded);
	const double EndTime = Job->State == EAVCommandJobState::Running ? FPlatformTime::Seconds() : Job->EndTime;
	Json->SetNumberField(TEXT("elapsed_s"), EndTime - Job->StartTime);
	if (!Job->Error.IsEmpty())
	{
		Json->SetStringField(TEXT("job_error"), Job->Error);
	}
	if (Job->Result.IsValid())
	{
		Json->SetObjectField(TEXT("result"), Job->Result);
	}
	return Json;
}

void UAVCommandServerSubsystem::TrimJobHistory()
{
	const int32 MaxHistory = FMath::Max(1, UAVDevToolsSettings::Get()->MaxJobHistory);
	if (Jobs.Num() <= MaxHistory)
	{
		return;
	}
	// Quitar los terminados mas viejos (nunca los que siguen corriendo).
	TArray<const FAVCommandJob*> Finished;
	for (const TPair<FString, FAVCommandJob>& Pair : Jobs)
	{
		if (Pair.Value.State != EAVCommandJobState::Running)
		{
			Finished.Add(&Pair.Value);
		}
	}
	Finished.Sort([](const FAVCommandJob& A, const FAVCommandJob& B) { return A.EndTime < B.EndTime; });
	TArray<FString> ToRemove;
	const int32 Excess = Jobs.Num() - MaxHistory;
	for (int32 Index = 0; Index < Finished.Num() && Index < Excess; ++Index)
	{
		ToRemove.Add(Finished[Index]->Id);
	}
	for (const FString& Id : ToRemove)
	{
		Jobs.Remove(Id);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Servidor HTTP
// ---------------------------------------------------------------------------------------------------------------------

bool UAVCommandServerSubsystem::StartServer()
{
#if AV_WITH_DEV_TOOLS
	using namespace AVCommandServerPrivate;

	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	FHttpServerModule& HttpServer = FHttpServerModule::Get();

	// Habilita los listeners primero: asi GetHttpRouter(Port, true) hace bind inmediato y falla si el puerto esta ocupado.
	HttpServer.StartAllListeners();

	TWeakObjectPtr<UAVCommandServerSubsystem> WeakThis(this);
	auto MakeHandler = [WeakThis](int32 RouteId)
	{
		return FHttpRequestHandler::CreateLambda([WeakThis, RouteId](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
		{
			if (UAVCommandServerSubsystem* Self = WeakThis.Get())
			{
				return Self->HandleHttpRequest(RouteId, Request, OnComplete);
			}
			OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::ServiceUnavail, FString(), TEXT("command server not available")));
			return true;
		});
	};

	const int32 Attempts = FMath::Max(1, Settings->MaxPortAttempts);
	for (int32 Attempt = 0; Attempt < Attempts; ++Attempt)
	{
		const int32 Candidate = Settings->CommandServerPort + Attempt;
		if (Candidate <= 0 || Candidate > 65535)
		{
			break;
		}
		if (GClaimedPorts.Contains(Candidate))
		{
			continue;
		}

		TSharedPtr<IHttpRouter> NewRouter = HttpServer.GetHttpRouter(static_cast<uint32>(Candidate), true);
		if (!NewRouter.IsValid())
		{
			UE_LOG(LogAVCommandServer, Log, TEXT("Puerto %d no disponible, probando el siguiente"), Candidate);
			continue;
		}

		TArray<FHttpRouteHandle> NewHandles;
		NewHandles.Add(NewRouter->BindRoute(FHttpPath(FString(TEXT("/command"))), EHttpServerRequestVerbs::VERB_POST, MakeHandler(Route_Command)));
		NewHandles.Add(NewRouter->BindRoute(FHttpPath(FString(TEXT("/status"))), EHttpServerRequestVerbs::VERB_GET, MakeHandler(Route_Status)));
		NewHandles.Add(NewRouter->BindRoute(FHttpPath(FString(TEXT("/commands"))), EHttpServerRequestVerbs::VERB_GET, MakeHandler(Route_Commands)));

		bool bAllBound = true;
		for (const FHttpRouteHandle& Handle : NewHandles)
		{
			bAllBound &= Handle.IsValid();
		}
		if (!bAllBound)
		{
			for (const FHttpRouteHandle& Handle : NewHandles)
			{
				if (Handle.IsValid())
				{
					NewRouter->UnbindRoute(Handle);
				}
			}
			UE_LOG(LogAVCommandServer, Warning, TEXT("Puerto %d: rutas ya ocupadas por otro sistema, probando el siguiente"), Candidate);
			continue;
		}

		Router = NewRouter;
		RouteHandles = MoveTemp(NewHandles);
		Port = Candidate;
		bServerRunning = true;
		GClaimedPorts.Add(Candidate);

		UE_LOG(LogAVCommandServer, Log, TEXT("Servidor de comandos escuchando en http://127.0.0.1:%d (POST /command, GET /status, GET /commands)"), Port);
		WriteServerInfoFile();
		return true;
	}

	UE_LOG(LogAVCommandServer, Error, TEXT("No se pudo abrir el servidor de comandos (puertos %d..%d ocupados)"),
		Settings->CommandServerPort, Settings->CommandServerPort + Attempts - 1);
#endif
	return false;
}

void UAVCommandServerSubsystem::StopServer()
{
#if AV_WITH_DEV_TOOLS
	if (Router.IsValid())
	{
		// Solo se desatan nuestras rutas: el listener es compartido (Remote Control, otras instancias PIE).
		for (const FHttpRouteHandle& Handle : RouteHandles)
		{
			if (Handle.IsValid())
			{
				Router->UnbindRoute(Handle);
			}
		}
	}
	if (bServerRunning)
	{
		AVCommandServerPrivate::GClaimedPorts.Remove(Port);
		DeleteServerInfoFile();
		UE_LOG(LogAVCommandServer, Log, TEXT("Servidor de comandos detenido (puerto %d)"), Port);
	}
#endif
	RouteHandles.Reset();
	Router.Reset();
	bServerRunning = false;
	Port = 0;
}

bool UAVCommandServerSubsystem::IsRequestAllowed(const FHttpServerRequest& Request, FString& OutReason) const
{
#if AV_WITH_DEV_TOOLS
	using namespace AVCommandServerPrivate;

	// Defensa extra ademas del bind a 127.0.0.1.
	if (Request.PeerAddress.IsValid())
	{
		const FString PeerIp = Request.PeerAddress->ToString(false);
		if (!IsLoopbackAddress(PeerIp))
		{
			OutReason = FString::Printf(TEXT("non-loopback peer %s"), *PeerIp);
			return false;
		}
	}

	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	if (Settings->bRejectBrowserRequests)
	{
		if (Request.Headers.Contains(TEXT("Origin")))
		{
			OutReason = TEXT("browser requests (Origin header) are rejected");
			return false;
		}
		if (const TArray<FString>* HostValues = Request.Headers.Find(TEXT("Host")))
		{
			for (const FString& HostValue : *HostValues)
			{
				if (!IsLoopbackHost(HostValue))
				{
					OutReason = FString::Printf(TEXT("non-loopback Host header '%s'"), *HostValue);
					return false;
				}
			}
		}
	}

	if (!Settings->AuthToken.IsEmpty())
	{
		const TArray<FString>* TokenValues = Request.Headers.Find(TEXT("X-AV-Token"));
		if (!TokenValues || !TokenValues->Contains(Settings->AuthToken))
		{
			OutReason = TEXT("missing or invalid X-AV-Token");
			return false;
		}
	}
	return true;
#else
	OutReason = TEXT("dev tools disabled");
	return false;
#endif
}

bool UAVCommandServerSubsystem::HandleHttpRequest(int32 RouteId, const FHttpServerRequest& Request, const TFunction<void(TUniquePtr<FHttpServerResponse>&&)>& OnComplete)
{
#if AV_WITH_DEV_TOOLS
	using namespace AVCommandServerPrivate;

	FString DenyReason;
	if (!IsRequestAllowed(Request, DenyReason))
	{
		UE_LOG(LogAVCommandServer, Warning, TEXT("Pedido rechazado: %s"), *DenyReason);
		OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::Forbidden, FString(), DenyReason));
		return true;
	}

	if (RouteId == Route_Status)
	{
		OnComplete(MakeJsonHttpResponse(EHttpServerResponseCodes::Ok, MakeEnvelope(FString(), BuildStatusJson())));
		return true;
	}
	if (RouteId == Route_Commands)
	{
		OnComplete(MakeJsonHttpResponse(EHttpServerResponseCodes::Ok, MakeEnvelope(FString(), BuildCommandListJson())));
		return true;
	}

	// POST /command
	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	if (Request.Body.Num() > Settings->MaxRequestBodyBytes)
	{
		OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::RequestTooLarge, FString(), TEXT("request body too large")));
		return true;
	}
	PendingRequests.RemoveAll([](const TSharedPtr<FAVPendingHttpRequest>& P) { return !P.IsValid() || P->bDone; });
	if (PendingRequests.Num() >= FMath::Max(1, Settings->MaxPendingRequests))
	{
		OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::TooManyRequests, FString(), TEXT("too many pending commands")));
		return true;
	}

	const FString BodyText = Request.Body.Num() > 0
		? FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Request.Body.GetData()), Request.Body.Num())
		: FString();
	const TSharedPtr<FJsonObject> Body = AVDevTools::JsonFromString(BodyText);
	if (!Body.IsValid())
	{
		OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::BadRequest, FString(), TEXT("body must be a JSON object: {\"id\":...,\"cmd\":...,\"args\":{...}}")));
		return true;
	}

	FString RequestId;
	Body->TryGetStringField(TEXT("id"), RequestId);   // acepta tambien numeros (se convierten a texto)

	FString CommandName;
	if (!Body->TryGetStringField(TEXT("cmd"), CommandName) || CommandName.IsEmpty() || CommandName.Len() > 128)
	{
		OnComplete(MakeJsonHttpError(EHttpServerResponseCodes::BadRequest, RequestId, TEXT("missing or invalid 'cmd'")));
		return true;
	}

	TSharedRef<FJsonObject> Args = MakeShared<FJsonObject>();
	const TSharedPtr<FJsonObject>* ArgsField = nullptr;
	if (Body->TryGetObjectField(TEXT("args"), ArgsField) && ArgsField && ArgsField->IsValid())
	{
		Args = ArgsField->ToSharedRef();
	}

	TSharedPtr<FAVPendingHttpRequest> Pending = MakeShared<FAVPendingHttpRequest>();
	Pending->Id = RequestId;
	Pending->Command = CommandName;
	Pending->StartTime = FPlatformTime::Seconds();
	Pending->OnComplete = OnComplete;
	PendingRequests.Add(Pending);

	ExecuteCommand(FName(*CommandName), Args, [Pending](TSharedRef<FJsonObject> Result)
	{
		if (!Pending.IsValid() || Pending->bDone)
		{
			return;   // ya respondido (timeout o doble llamada)
		}
		Pending->bDone = true;
		if (Pending->OnComplete)
		{
			Pending->OnComplete(MakeJsonHttpResponse(EHttpServerResponseCodes::Ok, MakeEnvelope(Pending->Id, Result)));
		}
	});
	return true;
#else
	return false;
#endif
}

TSharedRef<FJsonObject> UAVCommandServerSubsystem::BuildStatusJson() const
{
	TSharedRef<FJsonObject> Status = MakeShared<FJsonObject>();
	const UGeneralProjectSettings* ProjectSettings = GetDefault<UGeneralProjectSettings>();
	Status->SetStringField(TEXT("project"), ProjectSettings->ProjectName.IsEmpty() ? FString(FApp::GetProjectName()) : ProjectSettings->ProjectName);
	Status->SetStringField(TEXT("project_version"), ProjectSettings->ProjectVersion);
	Status->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Status->SetStringField(TEXT("build_config"), LexToString(FApp::GetBuildConfiguration()));
	Status->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	Status->SetNumberField(TEXT("port"), GetPort());
	Status->SetBoolField(TEXT("server_running"), bServerRunning);
	Status->SetNumberField(TEXT("uptime_s"), FPlatformTime::Seconds() - StartTimeSeconds);
	Status->SetNumberField(TEXT("fps"), SmoothedFps);
	Status->SetNumberField(TEXT("commands"), Commands.Num());

	int32 RunningJobs = 0;
	for (const TPair<FString, FAVCommandJob>& Pair : Jobs)
	{
		RunningJobs += Pair.Value.State == EAVCommandJobState::Running ? 1 : 0;
	}
	Status->SetNumberField(TEXT("jobs_running"), RunningJobs);

	const UWorld* World = GetGameWorld();
	Status->SetStringField(TEXT("map"), AVDevTools::GetCleanMapName(World));
	Status->SetStringField(TEXT("net_mode"), AVDevTools::GetNetModeName(World));
	Status->SetBoolField(TEXT("pie"), World ? World->IsPlayInEditor() : false);
	Status->SetBoolField(TEXT("has_begun_play"), World ? World->HasBegunPlay() : false);
	Status->SetBoolField(TEXT("loading_map"), !MapLoadJobId.IsEmpty());
	return Status;
}

TSharedRef<FJsonObject> UAVCommandServerSubsystem::BuildCommandListJson() const
{
	TArray<FName> Names;
	Commands.GetKeys(Names);
	Names.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });

	TArray<TSharedPtr<FJsonValue>> List;
	for (const FName& Name : Names)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Name.ToString());
		Entry->SetStringField(TEXT("help"), Commands.FindChecked(Name).Help);
		List.Add(MakeShared<FJsonValueObject>(Entry));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("commands"), List);
	return Result;
}

void UAVCommandServerSubsystem::WriteServerInfoFile() const
{
	if (!UAVDevToolsSettings::Get()->bWriteServerInfoFile || !bServerRunning)
	{
		return;
	}
	TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
	Info->SetNumberField(TEXT("port"), Port);
	Info->SetStringField(TEXT("url"), FString::Printf(TEXT("http://127.0.0.1:%d"), Port));
	Info->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	Info->SetBoolField(TEXT("editor"), GIsEditor);
	Info->SetStringField(TEXT("started"), FDateTime::Now().ToIso8601());
	const FString Path = AVCommandServerPrivate::GetServerInfoFilePath(Port);
	if (!FFileHelper::SaveStringToFile(AVDevTools::JsonToString(Info, true), *Path))
	{
		UE_LOG(LogAVCommandServer, Warning, TEXT("No se pudo escribir %s"), *Path);
	}
}

void UAVCommandServerSubsystem::DeleteServerInfoFile() const
{
	if (Port > 0)
	{
		IFileManager::Get().Delete(*AVCommandServerPrivate::GetServerInfoFilePath(Port), false, false, true);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------------------------------------

bool UAVCommandServerSubsystem::HandleTick(float DeltaTime)
{
	if (DeltaTime > UE_SMALL_NUMBER)
	{
		const float InstantFps = 1.f / DeltaTime;
		const float Alpha = FMath::Clamp(UAVDevToolsSettings::Get()->FpsSmoothingFactor, 0.01f, 1.f);
		SmoothedFps = SmoothedFps <= 0.f ? InstantFps : FMath::Lerp(SmoothedFps, InstantFps, Alpha);
	}

	const double Now = FPlatformTime::Seconds();
	if (PendingRequests.Num() > 0)
	{
		TickPendingRequests(Now);
	}
	if (!MapLoadJobId.IsEmpty())
	{
		TickMapLoadJob(Now);
	}
	if (!BotJobId.IsEmpty())
	{
		TickBotJob(Now);
	}
	if (ScreenshotQueue.Num() > 0 || ScreenshotCapturedHandle.IsValid())
	{
		TickScreenshots(Now);
	}
	if (Now - LastCheatCheckTime > 1.0)
	{
		LastCheatCheckTime = Now;
		TickAutoEnableCheats();
	}
	return true;
}

void UAVCommandServerSubsystem::TickPendingRequests(double Now)
{
#if AV_WITH_DEV_TOOLS
	const double Timeout = FMath::Max(1.f, UAVDevToolsSettings::Get()->CommandTimeoutSeconds);
	for (const TSharedPtr<FAVPendingHttpRequest>& Pending : PendingRequests)
	{
		if (Pending.IsValid() && !Pending->bDone && Now - Pending->StartTime > Timeout)
		{
			Pending->bDone = true;
			UE_LOG(LogAVCommandServer, Warning, TEXT("Comando '%s' sin respuesta en %.0fs"), *Pending->Command, Timeout);
			if (Pending->OnComplete)
			{
				Pending->OnComplete(AVCommandServerPrivate::MakeJsonHttpResponse(EHttpServerResponseCodes::Ok,
					AVCommandServerPrivate::MakeEnvelope(Pending->Id, MakeError(FString::Printf(TEXT("command '%s' timed out"), *Pending->Command)))));
			}
		}
	}
#endif
	PendingRequests.RemoveAll([](const TSharedPtr<FAVPendingHttpRequest>& P) { return !P.IsValid() || P->bDone; });
}

void UAVCommandServerSubsystem::TickMapLoadJob(double Now)
{
	const FAVCommandJob* Job = Jobs.Find(MapLoadJobId);
	if (!Job)
	{
		MapLoadJobId.Reset();
		return;
	}

	UWorld* World = GetGameWorld();
	const bool bNewWorldReady = World && World != MapLoadPreviousWorld.Get() && World->HasBegunPlay();
	if (bNewWorldReady)
	{
		const FString LoadedName = AVDevTools::GetCleanMapName(World);
		TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("map"), LoadedName);
		Result->SetStringField(TEXT("net_mode"), AVDevTools::GetNetModeName(World));
		Result->SetNumberField(TEXT("load_seconds"), Now - Job->StartTime);
		if (LoadedName.Equals(MapLoadTargetName, ESearchCase::IgnoreCase))
		{
			CompleteJob(MapLoadJobId, true, Result);
		}
		else
		{
			CompleteJob(MapLoadJobId, false, Result, FString::Printf(TEXT("loaded '%s' instead of '%s'"), *LoadedName, *MapLoadTargetName));
		}
		MapLoadJobId.Reset();
		MapLoadPreviousWorld.Reset();
		return;
	}

	if (Now - Job->StartTime > UAVDevToolsSettings::Get()->MapLoadTimeoutSeconds)
	{
		CompleteJob(MapLoadJobId, false, nullptr, TEXT("map load timed out (see log for travel errors)"));
		MapLoadJobId.Reset();
		MapLoadPreviousWorld.Reset();
	}
}

void UAVCommandServerSubsystem::TickBotJob(double Now)
{
	UWorld* World = BotJobWorld.Get();
	UAVBotRunnerSubsystem* Runner = World ? World->GetSubsystem<UAVBotRunnerSubsystem>() : nullptr;
	if (!Runner)
	{
		CompleteJob(BotJobId, false, nullptr, TEXT("world changed while the bot was running"));
		BotJobId.Reset();
		BotJobWorld.Reset();
		ActiveBotSequence = nullptr;
		return;
	}
	if (Runner->IsRunning())
	{
		return;
	}

	const FAVBotRunResult RunResult = Runner->GetLastResult();
	const TSharedPtr<FJsonObject> ResultJson = AVDevTools::JsonFromString(RunResult.ToJsonString());
	CompleteJob(BotJobId, RunResult.bSuccess, ResultJson, RunResult.bSuccess ? FString() : RunResult.FailureReason);
	BotJobId.Reset();
	BotJobWorld.Reset();
	ActiveBotSequence = nullptr;
}

void UAVCommandServerSubsystem::TickAutoEnableCheats()
{
	if (!UAVDevToolsSettings::Get()->bAutoEnableCheats)
	{
		return;
	}
	// Cliente/standalone: el motor solo crea el cheat manager si el GameMode lo permite (en cliente no hay GameMode).
	UGameInstance* GameInstance = GetGameInstance();
	UWorld* World = GameInstance ? GameInstance->GetWorld() : nullptr;
	APlayerController* LocalPC = (GameInstance && World) ? GameInstance->GetFirstLocalPlayerController(World) : nullptr;
	if (LocalPC && !LocalPC->CheatManager && LocalPC->CheatClass)
	{
		LocalPC->EnableCheats();
		UE_LOG(LogAVCommandServer, Log, TEXT("Cheats habilitados para %s"), *LocalPC->GetName());
	}
}

UWorld* UAVCommandServerSubsystem::GetGameWorld() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetWorld() : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Capturas: se usa el delegado del viewport (pixeles en memoria) para controlar ruta y tamanio exactos.
// ---------------------------------------------------------------------------------------------------------------------

bool UAVCommandServerSubsystem::QueueScreenshot(const FString& Name, int32 Width, int32 Height, FAVCommandResponder Respond, FString& OutError)
{
	const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
	const UGameInstance* GameInstance = GetGameInstance();
	if (!GameInstance || !GameInstance->GetGameViewportClient())
	{
		OutError = TEXT("no game viewport (dedicated server or headless)");
		return false;
	}
	if (ScreenshotQueue.Num() >= FMath::Max(1, Settings->MaxQueuedScreenshots))
	{
		OutError = TEXT("too many queued screenshots");
		return false;
	}

	FString Directory = Settings->ScreenshotDirectory.IsEmpty() ? FString(TEXT("AVScreenshots")) : Settings->ScreenshotDirectory;
	if (FPaths::IsRelative(Directory))
	{
		Directory = FPaths::ProjectSavedDir() / Directory;
	}

	FString FileName = FPaths::MakeValidFileName(Name.TrimStartAndEnd(), TEXT('_'));
	if (FileName.IsEmpty())
	{
		FileName = FString::Printf(TEXT("AV_%s"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S_%s")));
	}
	if (!FileName.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
	{
		FileName += TEXT(".png");
	}

	const int32 MaxDimension = FMath::Max(64, Settings->MaxScreenshotDimension);
	FAVPendingScreenshot& Shot = ScreenshotQueue.AddDefaulted_GetRef();
	Shot.Path = FPaths::ConvertRelativePathToFull(Directory / FileName);
	Shot.Width = FMath::Clamp(Width, 0, MaxDimension);
	Shot.Height = FMath::Clamp(Height, 0, MaxDimension);
	Shot.Respond = MoveTemp(Respond);
	Shot.bRequested = false;
	// El pedido real lo hace el tick (nunca dentro del delegado de captura, porque el motor resetea el pedido despues).
	return true;
}

void UAVCommandServerSubsystem::RequestNextScreenshot()
{
	if (ScreenshotQueue.Num() == 0)
	{
		return;
	}
	if (!ScreenshotCapturedHandle.IsValid())
	{
		ScreenshotCapturedHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &UAVCommandServerSubsystem::HandleScreenshotCaptured);
	}
	FAVPendingScreenshot& Shot = ScreenshotQueue[0];
	Shot.bRequested = true;
	Shot.RequestTime = FPlatformTime::Seconds();
	// Sin UI, sin sufijo, solo el viewport del juego (en PIE no captura el editor entero).
	FScreenshotRequest::RequestScreenshot(Shot.Path, false, false, false, FIntRect(), true);
}

void UAVCommandServerSubsystem::HandleScreenshotCaptured(int32 InWidth, int32 InHeight, const TArray<FColor>& InColors)
{
	if (ScreenshotQueue.Num() == 0 || !ScreenshotQueue[0].bRequested)
	{
		return;   // captura de otro sistema / otra instancia
	}
	const FAVPendingScreenshot& Shot = ScreenshotQueue[0];
	if (InWidth <= 0 || InHeight <= 0 || InColors.Num() < InWidth * InHeight)
	{
		FinishCurrentScreenshot(MakeError(TEXT("viewport returned an empty image")));
		return;
	}

	int32 OutWidth = InWidth;
	int32 OutHeight = InHeight;
	if (Shot.Width > 0 && Shot.Height > 0)
	{
		OutWidth = Shot.Width;
		OutHeight = Shot.Height;
	}
	else if (Shot.Width > 0)
	{
		OutWidth = Shot.Width;
		OutHeight = FMath::Max(1, FMath::RoundToInt(static_cast<float>(InHeight) * Shot.Width / InWidth));
	}
	else if (Shot.Height > 0)
	{
		OutHeight = Shot.Height;
		OutWidth = FMath::Max(1, FMath::RoundToInt(static_cast<float>(InWidth) * Shot.Height / InHeight));
	}

	TArray<FColor> Resized;
	const TArray<FColor>* Source = &InColors;
	if (OutWidth != InWidth || OutHeight != InHeight)
	{
		FImageUtils::ImageResize(InWidth, InHeight, InColors, OutWidth, OutHeight, Resized, true);
		Source = &Resized;
	}

	TArray64<uint8> PngData;
	FImageUtils::PNGCompressImageArray(OutWidth, OutHeight, TArrayView64<const FColor>(Source->GetData(), Source->Num()), PngData);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Shot.Path), true);
	if (PngData.Num() == 0 || !FFileHelper::SaveArrayToFile(PngData, *Shot.Path))
	{
		FinishCurrentScreenshot(MakeError(FString::Printf(TEXT("failed to write %s"), *Shot.Path)));
		return;
	}

	TSharedRef<FJsonObject> Result = MakeResult();
	Result->SetStringField(TEXT("path"), Shot.Path);
	Result->SetNumberField(TEXT("width"), OutWidth);
	Result->SetNumberField(TEXT("height"), OutHeight);
	Result->SetNumberField(TEXT("source_width"), InWidth);
	Result->SetNumberField(TEXT("source_height"), InHeight);
	Result->SetNumberField(TEXT("bytes"), static_cast<double>(PngData.Num()));
	UE_LOG(LogAVCommandServer, Log, TEXT("Captura guardada: %s (%dx%d)"), *Shot.Path, OutWidth, OutHeight);
	FinishCurrentScreenshot(Result);
}

void UAVCommandServerSubsystem::FinishCurrentScreenshot(TSharedRef<FJsonObject> Result)
{
	if (ScreenshotQueue.Num() == 0)
	{
		return;
	}
	FAVCommandResponder Respond = MoveTemp(ScreenshotQueue[0].Respond);
	ScreenshotQueue.RemoveAt(0);
	if (Respond)
	{
		Respond(Result);
	}
}

void UAVCommandServerSubsystem::TickScreenshots(double Now)
{
	if (ScreenshotQueue.Num() == 0)
	{
		if (ScreenshotCapturedHandle.IsValid())
		{
			UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotCapturedHandle);
			ScreenshotCapturedHandle.Reset();
		}
		return;
	}

	FAVPendingScreenshot& Front = ScreenshotQueue[0];
	if (!Front.bRequested)
	{
		RequestNextScreenshot();
		return;
	}

	if (Now - Front.RequestTime > UAVDevToolsSettings::Get()->ScreenshotTimeoutSeconds)
	{
		FScreenshotRequest::Reset();
		FinishCurrentScreenshot(MakeError(TEXT("screenshot timed out (viewport not rendering? window minimized?)")));
	}
}
