// American Vice - P18: implementacion de las acciones de debug compartidas (comandos HTTP y trucos).

#include "AVDevToolsActions.h"

#include "DevTools/AVDevToolsSettings.h"
#include "Bot/AVBotSequence.h"

#include "AVLog.h"
#include "AVCoreTypes.h"
#include "AVImpactTypes.h"
#include "AVImpactLibrary.h"
#include "AVVehicleTypes.h"
#include "Environment/AVEnvironmentSubsystem.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"

#include "Base/AVVehicleBase.h"
#include "Assists/AVVehicleAssistTypes.h"
#include "Assists/AVVehicleAssistComponent.h"
#include "VehicleDamage/AVVehicleDamageComponent.h"
#include "Breakables/AVBreakableSubsystem.h"
#include "ActiveRagdoll/AVRagdollBudgetSubsystem.h"
#include "Reactions/AVHealthComponent.h"
#include "VehicleInteraction/AVVehicleInteractionComponent.h"

#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/HitResult.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/Package.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"

namespace AVDevTools
{
	namespace Private
	{
		/** Vehiculos spawneados por debug (todas las instancias del proceso; se filtran por mundo). */
		static TArray<TWeakObjectPtr<AActor>> GDevSpawnedVehicles;

		/** Parseo de enum por nombre corto ("Rain") o completo ("EAVWeather::Rain"), ignorando mayusculas. */
		template <typename TEnum>
		bool ParseEnumName(const FString& InName, TEnum& OutValue)
		{
			const UEnum* Enum = StaticEnum<TEnum>();
			if (!Enum || InName.IsEmpty() || InName.EndsWith(TEXT("MAX")))
			{
				return false;
			}
			const int64 Value = Enum->GetValueByNameString(InName.TrimStartAndEnd());
			if (Value == INDEX_NONE)
			{
				return false;
			}
			OutValue = static_cast<TEnum>(Value);
			return true;
		}

		template <typename TEnum>
		FString EnumToName(TEnum Value)
		{
			const UEnum* Enum = StaticEnum<TEnum>();
			return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Value)) : FString();
		}

		template <typename TEnum>
		FString ListEnumNames()
		{
			const UEnum* Enum = StaticEnum<TEnum>();
			if (!Enum)
			{
				return FString();
			}
			TArray<FString> Names;
			for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
			{
				FString Name = Enum->GetNameStringByIndex(Index);
				if (!Name.EndsWith(TEXT("MAX")) && !Name.Equals(TEXT("Count")))
				{
					Names.Add(MoveTemp(Name));
				}
			}
			return FString::Join(Names, TEXT(", "));
		}

		TSharedPtr<FJsonObject> VectorToJson(const FVector& V)
		{
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetNumberField(TEXT("x"), V.X);
			Obj->SetNumberField(TEXT("y"), V.Y);
			Obj->SetNumberField(TEXT("z"), V.Z);
			return Obj;
		}

		TSharedPtr<FJsonObject> RotatorToJson(const FRotator& R)
		{
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetNumberField(TEXT("pitch"), R.Pitch);
			Obj->SetNumberField(TEXT("yaw"), R.Yaw);
			Obj->SetNumberField(TEXT("roll"), R.Roll);
			return Obj;
		}

		/** Apoya una ubicacion en el piso con un trace vertical acotado. */
		FVector SnapToGround(UWorld* World, const FVector& Location, const AActor* IgnoredActor)
		{
			const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
			const float TraceDistance = Settings->VehicleSpawnTraceDistance;
			const FVector Start = Location + FVector(0.0, 0.0, TraceDistance * 0.5f);
			const FVector End = Location - FVector(0.0, 0.0, TraceDistance);

			FCollisionQueryParams Params(SCENE_QUERY_STAT(AVDevToolsSpawnTrace), false);
			if (IgnoredActor)
			{
				Params.AddIgnoredActor(IgnoredActor);
			}

			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
			{
				return Hit.ImpactPoint + FVector(0.0, 0.0, Settings->VehicleSpawnHeightOffset);
			}
			return Location;
		}

		/** Respeta MaxDevSpawnedVehicles por mundo destruyendo el mas viejo. */
		void RegisterSpawnedVehicle(UWorld* World, AActor* NewVehicle)
		{
			GDevSpawnedVehicles.RemoveAll([](const TWeakObjectPtr<AActor>& Weak) { return !Weak.IsValid(); });
			GDevSpawnedVehicles.Add(NewVehicle);

			const int32 MaxVehicles = FMath::Max(1, UAVDevToolsSettings::Get()->MaxDevSpawnedVehicles);
			int32 CountInWorld = 0;
			for (const TWeakObjectPtr<AActor>& Weak : GDevSpawnedVehicles)
			{
				if (Weak.IsValid() && Weak->GetWorld() == World)
				{
					++CountInWorld;
				}
			}

			for (int32 Index = 0; Index < GDevSpawnedVehicles.Num() && CountInWorld > MaxVehicles; )
			{
				AActor* Oldest = GDevSpawnedVehicles[Index].Get();
				if (Oldest && Oldest->GetWorld() == World && Oldest != NewVehicle)
				{
					UE_LOG(LogAVCommandServer, Log, TEXT("Limite de vehiculos de debug (%d): destruyendo %s"), MaxVehicles, *Oldest->GetName());
					Oldest->Destroy();
					GDevSpawnedVehicles.RemoveAt(Index);
					--CountInWorld;
					continue;
				}
				++Index;
			}
		}
	}

	bool HasGameAuthority(const UWorld* World)
	{
		return World && World->GetNetMode() != NM_Client;
	}

	APlayerController* ResolvePlayerController(UWorld* World, int32 PlayerIndex)
	{
		if (!World)
		{
			return nullptr;
		}
		if (PlayerIndex >= 0)
		{
			return UGameplayStatics::GetPlayerController(World, PlayerIndex);
		}
		if (UGameInstance* GameInstance = World->GetGameInstance())
		{
			if (APlayerController* LocalPC = GameInstance->GetFirstLocalPlayerController(World))
			{
				return LocalPC;
			}
		}
		return UGameplayStatics::GetPlayerController(World, 0);
	}

	APawn* GetCharacterPawn(APlayerController* PC)
	{
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn)
		{
			return nullptr;
		}
		if (IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(Pawn))
		{
			// El controller posee el vehiculo: el personaje es el conductor.
			return Vehicle->GetSeatOccupant(Vehicle->GetDriverSeatIndex());
		}
		return Pawn;
	}

	AAVVehicleBase* GetPlayerVehicle(APlayerController* PC, bool bAllowNearby)
	{
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn)
		{
			return nullptr;
		}
		if (AAVVehicleBase* Possessed = Cast<AAVVehicleBase>(Pawn))
		{
			return Possessed;
		}
		if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Pawn))
		{
			if (AAVVehicleBase* Occupied = Cast<AAVVehicleBase>(Occupant->GetCurrentVehicle()))
			{
				return Occupied;
			}
		}
		if (!bAllowNearby)
		{
			return nullptr;
		}

		// A pie: vehiculo mas cercano dentro del radio (solo bajo demanda, nunca por frame).
		UWorld* World = Pawn->GetWorld();
		const float Radius = UAVDevToolsSettings::Get()->NearbyVehicleRadius;
		float BestDistSq = Radius * Radius;
		AAVVehicleBase* Best = nullptr;
		for (TActorIterator<AAVVehicleBase> It(World); It; ++It)
		{
			const float DistSq = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				Best = *It;
			}
		}
		return Best;
	}

	bool ForwardCheatToServer(APlayerController* PC, const FString& CheatCommand)
	{
		if (!PC || CheatCommand.IsEmpty())
		{
			return false;
		}
		UE_LOG(LogAVCommandServer, Log, TEXT("Reenviando al servidor: %s"), *CheatCommand);
		PC->ServerExec(CheatCommand);
		return true;
	}

	FActionResult Teleport(APlayerController* PC, const FVector& Location, const TOptional<float>& Yaw)
	{
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn)
		{
			return FActionResult::Fail(TEXT("no player pawn"));
		}
		if (!HasGameAuthority(Pawn->GetWorld()))
		{
			return FActionResult::Fail(TEXT("teleport requires authority"));
		}

		const FRotator NewRotation(0.0, Yaw.IsSet() ? Yaw.GetValue() : Pawn->GetActorRotation().Yaw, 0.0);

		// En vehiculo (conductor o pasajero) se mueve el vehiculo con su reset fisico (P03).
		AAVVehicleBase* Vehicle = GetPlayerVehicle(PC, false);
		if (Vehicle)
		{
			Vehicle->ResetVehicleTo(FTransform(NewRotation, Location));
		}
		else if (!Pawn->TeleportTo(Location, NewRotation))
		{
			return FActionResult::Fail(TEXT("teleport blocked (encroaching geometry)"));
		}

		if (Yaw.IsSet())
		{
			PC->ClientSetRotation(NewRotation);
		}
		return FActionResult::Ok(FString::Printf(TEXT("teleported %s to %s"), Vehicle ? *Vehicle->GetName() : *Pawn->GetName(), *Location.ToString()));
	}

	FActionResult SpawnVehicle(UWorld* World, APlayerController* PC, FName VehicleId, const TOptional<FVector>& Location,
		const TOptional<float>& Yaw, bool bEnter, AActor*& OutVehicle)
	{
		OutVehicle = nullptr;
		if (!World)
		{
			return FActionResult::Fail(TEXT("no world"));
		}
		if (!HasGameAuthority(World))
		{
			return FActionResult::Fail(TEXT("spawn_vehicle requires authority"));
		}

		const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
		UClass* VehicleClass = nullptr;
		if (const TSoftClassPtr<APawn>* SoftClass = Settings->VehicleClasses.Find(VehicleId))
		{
			VehicleClass = SoftClass->LoadSynchronous();
		}
		const FString IdString = VehicleId.ToString();
		if (!VehicleClass && IdString.StartsWith(TEXT("/")))
		{
			// Ruta directa de clase, ej. /Game/AV/Vehicles/X/BP_AV_X.BP_AV_X_C
			VehicleClass = TSoftClassPtr<APawn>(FSoftObjectPath(IdString)).LoadSynchronous();
		}
		if (!VehicleClass && (VehicleId.IsNone() || IdString.Equals(TEXT("base"), ESearchCase::IgnoreCase)))
		{
			VehicleClass = AAVVehicleBase::StaticClass();
		}
		if (!VehicleClass || !VehicleClass->IsChildOf(APawn::StaticClass()))
		{
			return FActionResult::Fail(FString::Printf(TEXT("unknown vehicle id '%s' (configure UAVDevToolsSettings::VehicleClasses or use 'base')"), *IdString));
		}

		APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;
		FVector SpawnLocation = FVector::ZeroVector;
		float SpawnYaw = 0.f;
		if (Location.IsSet())
		{
			SpawnLocation = Location.GetValue();
			SpawnYaw = Yaw.IsSet() ? Yaw.GetValue() : 0.f;
		}
		else if (PlayerPawn)
		{
			const float ViewYaw = PC ? PC->GetControlRotation().Yaw : PlayerPawn->GetActorRotation().Yaw;
			const FVector Forward = FRotator(0.0, ViewYaw, 0.0).Vector();
			SpawnLocation = PlayerPawn->GetActorLocation() + Forward * Settings->VehicleSpawnDistance;
			// Perpendicular a la vista para que sea facil subir por la puerta del conductor.
			SpawnYaw = Yaw.IsSet() ? Yaw.GetValue() : ViewYaw + 90.f;
		}
		else
		{
			return FActionResult::Fail(TEXT("no location given and no player pawn"));
		}
		SpawnLocation = Private::SnapToGround(World, SpawnLocation, PlayerPawn);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		const FRotator SpawnRotation(0.0, SpawnYaw, 0.0);
		AActor* NewVehicle = World->SpawnActor(VehicleClass, &SpawnLocation, &SpawnRotation, SpawnParams);
		if (!NewVehicle)
		{
			return FActionResult::Fail(TEXT("spawn failed"));
		}
		Private::RegisterSpawnedVehicle(World, NewVehicle);
		OutVehicle = NewVehicle;

		FString Message = FString::Printf(TEXT("spawned %s at %s"), *NewVehicle->GetName(), *SpawnLocation.ToString());
		if (bEnter)
		{
			APawn* CharacterPawn = GetCharacterPawn(PC);
			UAVVehicleInteractionComponent* Interaction = CharacterPawn ? CharacterPawn->FindComponentByClass<UAVVehicleInteractionComponent>() : nullptr;
			IAVVehicleInterface* VehicleInterface = Cast<IAVVehicleInterface>(NewVehicle);
			if (Interaction && VehicleInterface)
			{
				const int32 DriverSeat = FMath::Max(0, VehicleInterface->GetDriverSeatIndex());
				Interaction->RequestEnterVehicle(NewVehicle, DriverSeat);
				Message += TEXT(" (enter requested)");
			}
			else
			{
				Message += TEXT(" (enter skipped: no UAVVehicleInteractionComponent or vehicle interface)");
			}
		}
		UE_LOG(LogAVCommandServer, Log, TEXT("%s"), *Message);
		return FActionResult::Ok(Message);
	}

	FActionResult SetTimeOfDay(UWorld* World, float Hours)
	{
		if (!HasGameAuthority(World))
		{
			return FActionResult::Fail(TEXT("set_time requires authority"));
		}
		UAVEnvironmentSubsystem* Environment = UAVEnvironmentSubsystem::Get(World);
		if (!Environment)
		{
			return FActionResult::Fail(TEXT("UAVEnvironmentSubsystem not available"));
		}
		Environment->SetTimeOfDayHours(Hours);
		return FActionResult::Ok(FString::Printf(TEXT("time of day = %.2f"), Environment->GetTimeOfDayHours()));
	}

	FActionResult SetWeather(UWorld* World, const FString& WeatherName)
	{
		if (!HasGameAuthority(World))
		{
			return FActionResult::Fail(TEXT("set_weather requires authority"));
		}
		EAVWeather Weather = EAVWeather::Clear;
		if (!Private::ParseEnumName(WeatherName, Weather))
		{
			return FActionResult::Fail(FString::Printf(TEXT("unknown weather '%s' (valid: %s)"), *WeatherName, *Private::ListEnumNames<EAVWeather>()));
		}
		UAVEnvironmentSubsystem* Environment = UAVEnvironmentSubsystem::Get(World);
		if (!Environment)
		{
			return FActionResult::Fail(TEXT("UAVEnvironmentSubsystem not available"));
		}
		Environment->SetWeather(Weather);
		return FActionResult::Ok(FString::Printf(TEXT("weather = %s, wetness = %.2f"), *Private::EnumToName(Weather), Environment->GetSurfaceWetness()));
	}

	FActionResult SetRagdollState(APlayerController* PC, const FString& StateName)
	{
		APawn* CharacterPawn = GetCharacterPawn(PC);
		if (!CharacterPawn)
		{
			return FActionResult::Fail(TEXT("no character pawn"));
		}
		if (!HasGameAuthority(CharacterPawn->GetWorld()))
		{
			return FActionResult::Fail(TEXT("ragdoll requires authority"));
		}
		IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(CharacterPawn);
		if (!Ragdoll)
		{
			return FActionResult::Fail(TEXT("pawn has no IAVRagdollInterface"));
		}

		EAVRagdollState State = EAVRagdollState::Falling;
		if (!Private::ParseEnumName(StateName, State))
		{
			return FActionResult::Fail(FString::Printf(TEXT("unknown ragdoll state '%s' (valid: %s)"), *StateName, *Private::ListEnumNames<EAVRagdollState>()));
		}

		bool bAccepted = true;
		switch (State)
		{
		case EAVRagdollState::Normal:
		case EAVRagdollState::Recovering:
			Ragdoll->RequestRecovery();
			break;
		case EAVRagdollState::Falling:
			Ragdoll->StartFullRagdoll(CharacterPawn->GetVelocity());
			break;
		default:
			bAccepted = Ragdoll->RequestRagdollState(State);
			break;
		}
		if (!bAccepted)
		{
			return FActionResult::Fail(FString::Printf(TEXT("ragdoll rejected state %s"), *Private::EnumToName(State)));
		}
		return FActionResult::Ok(FString::Printf(TEXT("ragdoll -> %s (current %s)"), *Private::EnumToName(State), *Private::EnumToName(Ragdoll->GetRagdollState())));
	}

	FActionResult StartRagdoll(APlayerController* PC)
	{
		return SetRagdollState(PC, TEXT("Falling"));
	}

	FActionResult GetUp(APlayerController* PC)
	{
		return SetRagdollState(PC, TEXT("Recovering"));
	}

	FActionResult ApplyImpact(APlayerController* PC, float Impulse, const FString& ImpactTypeName)
	{
		APawn* CharacterPawn = GetCharacterPawn(PC);
		if (!CharacterPawn)
		{
			return FActionResult::Fail(TEXT("no character pawn"));
		}
		if (!HasGameAuthority(CharacterPawn->GetWorld()))
		{
			return FActionResult::Fail(TEXT("impact requires authority"));
		}

		EAVImpactType ImpactType = EAVImpactType::Melee;
		if (!ImpactTypeName.IsEmpty() && (!Private::ParseEnumName(ImpactTypeName, ImpactType) || ImpactType == EAVImpactType::None))
		{
			return FActionResult::Fail(FString::Printf(TEXT("unknown impact type '%s' (valid: %s)"), *ImpactTypeName, *Private::ListEnumNames<EAVImpactType>()));
		}

		// Direccion horizontal de la camara: empuja "hacia donde mira" el jugador.
		FVector Direction = PC ? PC->GetControlRotation().Vector() : CharacterPawn->GetActorForwardVector();
		Direction.Z = 0.0;
		if (!Direction.Normalize())
		{
			Direction = CharacterPawn->GetActorForwardVector();
		}

		FAVImpactEvent Event;
		Event.Type = ImpactType;
		Event.Impulse = FMath::Max(0.f, Impulse);
		Event.Damage = UAVDevToolsSettings::Get()->CheatImpactDamage;
		Event.Location = FVector_NetQuantize(CharacterPawn->GetActorLocation());
		Event.Direction = FVector_NetQuantizeNormal(Direction);
		Event.BodyZone = EAVBodyZone::Chest;
		Event.Instigator = CharacterPawn;
		Event.Causer = CharacterPawn;

		const FAVDamageResult Result = UAVImpactLibrary::ApplyImpactToActor(CharacterPawn, Event);
		return FActionResult::Ok(FString::Printf(TEXT("impact %s impulse=%.0f handled=%d damage=%.1f health=%.2f"),
			*Private::EnumToName(ImpactType), Event.Impulse, Result.bHandled ? 1 : 0, Result.AppliedDamage, Result.RemainingHealthNormalized));
	}

	FActionResult RepairVehicle(APlayerController* PC)
	{
		AAVVehicleBase* Vehicle = GetPlayerVehicle(PC);
		if (!Vehicle)
		{
			return FActionResult::Fail(TEXT("no vehicle (drive one or stand near one)"));
		}
		if (!Vehicle->HasAuthority())
		{
			return FActionResult::Fail(TEXT("repair requires authority"));
		}
		UAVVehicleDamageComponent* Damage = Vehicle->GetDamageComponent();
		if (!Damage)
		{
			return FActionResult::Fail(TEXT("vehicle has no damage component"));
		}
		Damage->RepairAll();
		return FActionResult::Ok(FString::Printf(TEXT("repaired %s"), *Vehicle->GetName()));
	}

	FActionResult ExplodeVehicle(APlayerController* PC)
	{
		AAVVehicleBase* Vehicle = GetPlayerVehicle(PC);
		if (!Vehicle)
		{
			return FActionResult::Fail(TEXT("no vehicle (drive one or stand near one)"));
		}
		if (!Vehicle->HasAuthority())
		{
			return FActionResult::Fail(TEXT("explode requires authority"));
		}
		UAVVehicleDamageComponent* Damage = Vehicle->GetDamageComponent();
		if (!Damage)
		{
			return FActionResult::Fail(TEXT("vehicle has no damage component"));
		}
		Damage->Explode(GetCharacterPawn(PC));
		return FActionResult::Ok(FString::Printf(TEXT("exploded %s"), *Vehicle->GetName()));
	}

	FActionResult SetGodMode(APlayerController* PC, const TOptional<bool>& bEnable, bool& bOutEnabled)
	{
		bOutEnabled = false;
		APawn* CharacterPawn = GetCharacterPawn(PC);
		if (!CharacterPawn)
		{
			return FActionResult::Fail(TEXT("no character pawn"));
		}
		if (!HasGameAuthority(CharacterPawn->GetWorld()))
		{
			return FActionResult::Fail(TEXT("god requires authority"));
		}
		UAVHealthComponent* Health = CharacterPawn->FindComponentByClass<UAVHealthComponent>();
		if (!Health)
		{
			return FActionResult::Fail(TEXT("pawn has no UAVHealthComponent"));
		}
		bOutEnabled = bEnable.IsSet() ? bEnable.GetValue() : !Health->IsInvulnerable();
		Health->SetInvulnerable(bOutEnabled);
		return FActionResult::Ok(FString::Printf(TEXT("god mode %s"), bOutEnabled ? TEXT("ON") : TEXT("OFF")));
	}

	FActionResult ResetBreakables(UWorld* World)
	{
		if (!HasGameAuthority(World))
		{
			return FActionResult::Fail(TEXT("reset_breakables requires authority"));
		}
		UAVBreakableSubsystem* Breakables = World->GetSubsystem<UAVBreakableSubsystem>();
		if (!Breakables)
		{
			return FActionResult::Fail(TEXT("UAVBreakableSubsystem not available"));
		}
		Breakables->ResetAllBreakables();
		return FActionResult::Ok(TEXT("breakables reset"));
	}

	FActionResult SetAssist(APlayerController* PC, const FString& AssistName, const TOptional<bool>& bEnable, bool& bOutEnabled)
	{
		bOutEnabled = false;
		EAVVehicleAssist Assist = EAVVehicleAssist::ABS;
		if (!Private::ParseEnumName(AssistName, Assist))
		{
			return FActionResult::Fail(FString::Printf(TEXT("unknown assist '%s' (valid: %s)"), *AssistName, *Private::ListEnumNames<EAVVehicleAssist>()));
		}
		AAVVehicleBase* Vehicle = GetPlayerVehicle(PC);
		if (!Vehicle)
		{
			return FActionResult::Fail(TEXT("no vehicle (drive one or stand near one)"));
		}
		UAVVehicleAssistComponent* Assists = Vehicle->GetAssists();
		if (!Assists)
		{
			return FActionResult::Fail(TEXT("vehicle has no assist component"));
		}
		bOutEnabled = bEnable.IsSet() ? bEnable.GetValue() : !Assists->IsAssistEnabled(Assist);
		// SetAssistEnabled de P03 se encarga de la red (RPC al servidor si hace falta).
		Assists->SetAssistEnabled(Assist, bOutEnabled);
		return FActionResult::Ok(FString::Printf(TEXT("assist %s %s"), *Private::EnumToName(Assist), bOutEnabled ? TEXT("ON") : TEXT("OFF")));
	}

	UAVBotSequence* ResolveBotSequence(const FString& SequenceId, UObject* Outer, FString& OutError)
	{
		if (SequenceId.IsEmpty())
		{
			OutError = TEXT("empty sequence id");
			return nullptr;
		}
		const UAVDevToolsSettings* Settings = UAVDevToolsSettings::Get();
		if (const TSoftObjectPtr<UAVBotSequence>* SoftSequence = Settings->BotSequences.Find(FName(*SequenceId)))
		{
			if (UAVBotSequence* Loaded = SoftSequence->LoadSynchronous())
			{
				return Loaded;
			}
			OutError = FString::Printf(TEXT("bot sequence '%s' is configured but failed to load (%s)"), *SequenceId, *SoftSequence->ToString());
			return nullptr;
		}
		if (SequenceId.StartsWith(TEXT("/")))
		{
			if (UAVBotSequence* Loaded = TSoftObjectPtr<UAVBotSequence>(FSoftObjectPath(SequenceId)).LoadSynchronous())
			{
				return Loaded;
			}
			OutError = FString::Printf(TEXT("failed to load bot sequence asset '%s'"), *SequenceId);
			return nullptr;
		}
		if (SequenceId.Equals(TEXT("onfoot_smoke"), ESearchCase::IgnoreCase))
		{
			// Secuencia en codigo de P17: no requiere assets.
			if (UAVBotSequence* BuiltIn = UAVBotSequence::MakeOnFootSmokeSequence(Outer ? Outer : GetTransientPackage()))
			{
				return BuiltIn;
			}
			OutError = TEXT("failed to build onfoot_smoke sequence");
			return nullptr;
		}
		OutError = FString::Printf(TEXT("unknown bot sequence '%s' (configure UAVDevToolsSettings::BotSequences, pass an asset path or use 'onfoot_smoke')"), *SequenceId);
		return nullptr;
	}

	TSharedRef<FJsonObject> GatherStats(UWorld* World, float SmoothedFps)
	{
		TSharedRef<FJsonObject> Stats = MakeShared<FJsonObject>();

		const double DeltaSeconds = FApp::GetDeltaTime();
		const float Fps = SmoothedFps > 0.f ? SmoothedFps : (DeltaSeconds > UE_SMALL_NUMBER ? static_cast<float>(1.0 / DeltaSeconds) : 0.f);
		Stats->SetNumberField(TEXT("fps"), Fps);
		Stats->SetNumberField(TEXT("frame_ms"), Fps > 0.f ? 1000.0 / Fps : 0.0);
		Stats->SetNumberField(TEXT("game_ms"), FPlatformTime::ToMilliseconds(GGameThreadTime));
		Stats->SetNumberField(TEXT("render_ms"), FPlatformTime::ToMilliseconds(GRenderThreadTime));
		Stats->SetNumberField(TEXT("gpu_ms"), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)));

		const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
		constexpr double BytesToMB = 1.0 / (1024.0 * 1024.0);
		Stats->SetNumberField(TEXT("memory_used_mb"), static_cast<double>(Memory.UsedPhysical) * BytesToMB);
		Stats->SetNumberField(TEXT("memory_available_mb"), static_cast<double>(Memory.AvailablePhysical) * BytesToMB);
		Stats->SetNumberField(TEXT("memory_peak_mb"), static_cast<double>(Memory.PeakUsedPhysical) * BytesToMB);

		int32 NumActors = 0;
		int32 NumVehicles = 0;
		int32 FullRagdolls = 0;
		int32 PartialRagdolls = 0;
		int32 ActivePieces = 0;
		int32 MaxPieces = 0;
		if (World)
		{
			NumActors = World->GetActorCount();
			// Iteracion bajo demanda (comando stats), nunca por frame.
			for (TActorIterator<AAVVehicleBase> It(World); It; ++It)
			{
				++NumVehicles;
			}
			if (const UAVRagdollBudgetSubsystem* RagdollBudget = World->GetSubsystem<UAVRagdollBudgetSubsystem>())
			{
				FullRagdolls = RagdollBudget->GetActiveFullRagdolls();
				PartialRagdolls = RagdollBudget->GetActivePartialRagdolls();
			}
			if (const UAVBreakableSubsystem* Breakables = World->GetSubsystem<UAVBreakableSubsystem>())
			{
				ActivePieces = Breakables->GetActivePieceCount();
				MaxPieces = Breakables->GetMaxActivePieces();
			}
			Stats->SetStringField(TEXT("map"), GetCleanMapName(World));
			Stats->SetStringField(TEXT("net_mode"), GetNetModeName(World));
			Stats->SetNumberField(TEXT("players"), World->GetNumPlayerControllers());
			Stats->SetNumberField(TEXT("world_time_s"), World->GetTimeSeconds());
		}
		Stats->SetNumberField(TEXT("actors"), NumActors);
		Stats->SetNumberField(TEXT("vehicles"), NumVehicles);
		Stats->SetNumberField(TEXT("active_ragdolls"), FullRagdolls);
		Stats->SetNumberField(TEXT("active_partial_ragdolls"), PartialRagdolls);
		Stats->SetNumberField(TEXT("active_pieces"), ActivePieces);
		Stats->SetNumberField(TEXT("max_pieces"), MaxPieces);
		return Stats;
	}

	TSharedRef<FJsonObject> GatherPlayerInfo(APlayerController* PC)
	{
		TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
		if (!PC)
		{
			Info->SetBoolField(TEXT("has_player"), false);
			return Info;
		}
		Info->SetBoolField(TEXT("has_player"), true);
		Info->SetStringField(TEXT("controller"), PC->GetName());
		Info->SetBoolField(TEXT("local"), PC->IsLocalController());
		Info->SetObjectField(TEXT("control_rotation"), Private::RotatorToJson(PC->GetControlRotation()));

		APawn* Pawn = PC->GetPawn();
		Info->SetStringField(TEXT("pawn"), Pawn ? Pawn->GetName() : FString());
		Info->SetStringField(TEXT("pawn_class"), Pawn ? Pawn->GetClass()->GetName() : FString());
		if (Pawn)
		{
			Info->SetObjectField(TEXT("location"), Private::VectorToJson(Pawn->GetActorLocation()));
			Info->SetObjectField(TEXT("rotation"), Private::RotatorToJson(Pawn->GetActorRotation()));
			Info->SetNumberField(TEXT("speed_kmh"), Pawn->GetVelocity().Size() * 0.036);
		}

		APawn* CharacterPawn = GetCharacterPawn(PC);
		if (CharacterPawn)
		{
			Info->SetStringField(TEXT("character"), CharacterPawn->GetName());
			if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(CharacterPawn))
			{
				Info->SetStringField(TEXT("ragdoll_state"), Private::EnumToName(Ragdoll->GetRagdollState()));
			}
			if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(CharacterPawn))
			{
				Info->SetStringField(TEXT("vehicle_state"), Private::EnumToName(Occupant->GetVehicleState()));
				Info->SetNumberField(TEXT("seat_index"), Occupant->GetCurrentSeatIndex());
			}
			if (const UAVHealthComponent* Health = CharacterPawn->FindComponentByClass<UAVHealthComponent>())
			{
				Info->SetNumberField(TEXT("health"), Health->GetHealth());
				Info->SetNumberField(TEXT("health_normalized"), Health->GetHealthNormalized());
				Info->SetBoolField(TEXT("god"), Health->IsInvulnerable());
			}
		}

		AAVVehicleBase* Vehicle = GetPlayerVehicle(PC, false);
		Info->SetBoolField(TEXT("in_vehicle"), Vehicle != nullptr);
		if (Vehicle)
		{
			const FAVVehicleTelemetry Telemetry = Vehicle->GetTelemetry();
			TSharedPtr<FJsonObject> TelemetryJson = MakeShared<FJsonObject>();
			TelemetryJson->SetStringField(TEXT("vehicle"), Vehicle->GetName());
			TelemetryJson->SetNumberField(TEXT("speed_kmh"), Telemetry.SpeedKmh);
			TelemetryJson->SetNumberField(TEXT("forward_speed_kmh"), Telemetry.ForwardSpeedKmh);
			TelemetryJson->SetNumberField(TEXT("rpm"), Telemetry.EngineRPM);
			TelemetryJson->SetNumberField(TEXT("gear"), Telemetry.Gear);
			TelemetryJson->SetNumberField(TEXT("wheels"), Telemetry.NumWheels);
			TelemetryJson->SetNumberField(TEXT("wheels_on_ground"), Telemetry.NumWheelsOnGround);
			TelemetryJson->SetBoolField(TEXT("in_air"), Telemetry.bIsInAir);
			TelemetryJson->SetBoolField(TEXT("upside_down"), Telemetry.bIsUpsideDown);
			TelemetryJson->SetNumberField(TEXT("drift_angle_deg"), Telemetry.DriftAngleDeg);
			TelemetryJson->SetNumberField(TEXT("health_normalized"), Telemetry.HealthNormalized);
			Info->SetObjectField(TEXT("vehicle"), TelemetryJson);
		}
		return Info;
	}

	FString GetCleanMapName(const UWorld* World)
	{
		if (!World)
		{
			return FString();
		}
		return FPaths::GetBaseFilename(UWorld::RemovePIEPrefix(World->GetMapName()));
	}

	FString GetNetModeName(const UWorld* World)
	{
		if (!World)
		{
			return TEXT("None");
		}
		switch (World->GetNetMode())
		{
		case NM_Standalone:      return TEXT("Standalone");
		case NM_DedicatedServer: return TEXT("DedicatedServer");
		case NM_ListenServer:    return TEXT("ListenServer");
		case NM_Client:          return TEXT("Client");
		default:                 return TEXT("Unknown");
		}
	}

	FString JsonToString(const TSharedRef<FJsonObject>& Object, bool bPretty)
	{
		FString Output;
		const TSharedPtr<FJsonObject> ObjectPtr = Object;
		if (bPretty)
		{
			const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Output);
			FJsonSerializer::Serialize(ObjectPtr, Writer);
		}
		else
		{
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
			FJsonSerializer::Serialize(ObjectPtr, Writer);
		}
		return Output;
	}

	TSharedPtr<FJsonObject> JsonFromString(const FString& Text)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			return nullptr;
		}
		return Object;
	}
}
