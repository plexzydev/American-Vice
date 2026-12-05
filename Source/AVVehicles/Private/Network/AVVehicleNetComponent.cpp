// American Vice - P04 Red de vehiculos: componente de red del vehiculo.

#include "Network/AVVehicleNetComponent.h"
#include "Network/AVVehicleMovementComponent.h"
#include "Network/AVVehicleNetDefinition.h"
#include "Network/AVVehicleNetSettings.h"
#include "Interfaces/AVVehicleInterface.h"
#include "AVLog.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "Physics/NetworkPhysicsSettingsComponent.h"

namespace AVVehicleNetComponentPrivate
{
	// Cambio minimo de frecuencia (Hz) para tocar las propiedades del actor (evita churn).
	static constexpr float FrequencyChangeEpsilon = 0.25f;
	// Error angular (grados) por debajo del cual el suavizado propio no toca el cuerpo.
	static constexpr float AngularDeadZoneDeg = 0.5f;
	// Lead maximo (s) para medir el error del conductor local.
	static constexpr float MaxAutonomousLeadSeconds = 0.5f;
}

UAVVehicleNetComponent::UAVVehicleNetComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	// Nada propio que replicar: solo ajusta propiedades estandar del actor y corrige localmente.
	SetIsReplicatedByDefault(false);
}

void UAVVehicleNetComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UAVVehicleNetComponent::HandleControllerChanged);
		bControllerDelegateBound = true;
	}

	if (!bInitialized)
	{
		// P03 deberia llamar InitializeNet; si no lo hizo (o lo hace despues), arrancamos con defaults.
		UAVVehicleMovementComponent* FoundMovement = GetOwner() ? GetOwner()->FindComponentByClass<UAVVehicleMovementComponent>() : nullptr;
		InitializeNet(FoundMovement, nullptr);
	}
	else
	{
		RefreshNetRole(true);
	}
}

void UAVVehicleNetComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bControllerDelegateBound)
	{
		if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
		{
			OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UAVVehicleNetComponent::HandleControllerChanged);
		}
		bControllerDelegateBound = false;
	}

	Super::EndPlay(EndPlayReason);
}

void UAVVehicleNetComponent::InitializeNet(UAVVehicleMovementComponent* InMovement, const UAVVehicleNetDefinition* InDefinition)
{
	AActor* Owner = GetOwner();
	Movement = InMovement ? InMovement : (Owner ? Owner->FindComponentByClass<UAVVehicleMovementComponent>() : nullptr);
	NetDefinition = const_cast<UAVVehicleNetDefinition*>(ResolveDefinition(InDefinition));
	bInitialized = (NetDefinition != nullptr);

	if (!bInitialized || !Owner)
	{
		return;
	}

	if (!Movement)
	{
		UE_LOG(LogAVVehicleNet, Warning, TEXT("%s: UAVVehicleNetComponent sin UAVVehicleMovementComponent; la red funciona con limitaciones."), *GetNameSafe(Owner));
	}

	ApplyDefinition();
	RefreshNetRole(true);
}

const UAVVehicleNetDefinition* UAVVehicleNetComponent::ResolveDefinition(const UAVVehicleNetDefinition* InDefinition) const
{
	if (InDefinition)
	{
		return InDefinition;
	}

	if (const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get())
	{
		if (!Settings->DefaultNetDefinition.IsNull())
		{
			// Asset chico; carga sincronica una sola vez (queda referenciado por NetDefinition).
			if (UAVVehicleNetDefinition* Loaded = Settings->DefaultNetDefinition.LoadSynchronous())
			{
				return Loaded;
			}
		}
	}

	static bool bWarnedMissingDefinition = false;
	if (!bWarnedMissingDefinition)
	{
		bWarnedMissingDefinition = true;
		UE_LOG(LogAVVehicleNet, Warning, TEXT("Sin UAVVehicleNetDefinition (ni en el vehiculo ni en Project Settings > American Vice Vehicle Network): se usan defaults de codigo."));
	}
	return GetDefault<UAVVehicleNetDefinition>();
}

void UAVVehicleNetComponent::ApplyDefinition()
{
	AActor* Owner = GetOwner();
	const UAVVehicleNetDefinition* Def = NetDefinition;
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	if (!Owner || !Def || !Settings || GetNetMode() == NM_Standalone)
	{
		return;
	}

	if (Owner->HasAuthority())
	{
		// Relevancia por distancia con la propiedad estandar: la usan el NetDriver clasico, Replication Graph e Iris.
		if (Settings->bApplyRelevancyDistance)
		{
			Owner->SetNetCullDistanceSquared(FMath::Square(Def->RelevancyDistance));
		}

		Owner->NetPriority = Def->NetPriority;

		// Arranca a tasa maxima; la frecuencia adaptativa la baja en la primera evaluacion.
		const float MaxFrequency = FMath::Max(Def->MaxNetUpdateFrequency, 1.f);
		Owner->SetNetUpdateFrequency(MaxFrequency);
		Owner->SetMinNetUpdateFrequency(FMath::Clamp(Def->MinNetUpdateFrequency, 0.1f, MaxFrequency));
		CurrentNetFrequency = MaxFrequency;
		AdaptiveTimeAccumulator = 0.f;
	}

	EnsureEnginePhysicsNetSettings();
}

void UAVVehicleNetComponent::EnsureEnginePhysicsNetSettings()
{
	AActor* Owner = GetOwner();
	if (!Owner || !NetDefinition || !NetDefinition->PhysicsNetworkSettings)
	{
		return;
	}

	if (Owner->FindComponentByClass<UNetworkPhysicsSettingsComponent>())
	{
		// Ya hay uno (puesto en el Blueprint o por una llamada anterior): manda ese.
		return;
	}

	UNetworkPhysicsSettingsComponent* SettingsComponent = NewObject<UNetworkPhysicsSettingsComponent>(Owner, TEXT("AVNetworkPhysicsSettings"));
	if (SettingsComponent)
	{
		SettingsComponent->SettingsDataAsset = NetDefinition->PhysicsNetworkSettings;
		SettingsComponent->RegisterComponent();
	}
}

bool UAVVehicleNetComponent::IsPhysicsPredictionEnabled() const
{
	if (Movement)
	{
		return Movement->IsUsingNetworkPhysicsPrediction();
	}
	const UPhysicsSettings* PhysicsSettings = UPhysicsSettings::Get();
	return PhysicsSettings && PhysicsSettings->PhysicsPrediction.bEnablePhysicsPrediction;
}

EPhysicsReplicationMode UAVVehicleNetComponent::ResolveModeAvailability(EPhysicsReplicationMode Mode) const
{
	if (Mode == EPhysicsReplicationMode::Resimulation && !IsPhysicsPredictionEnabled())
	{
		static bool bWarnedResim = false;
		if (!bWarnedResim)
		{
			bWarnedResim = true;
			UE_LOG(LogAVVehicleNet, Warning, TEXT("Resimulation pedido pero Physics Prediction esta apagado (Project Settings > Physics > Physics Prediction). Se usa PredictiveInterpolation."));
		}
		return EPhysicsReplicationMode::PredictiveInterpolation;
	}
	return Mode;
}

EAVVehicleNetRole UAVVehicleNetComponent::ComputeNetRole() const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !GetWorld())
	{
		return EAVVehicleNetRole::None;
	}

	const ENetMode NetMode = GetNetMode();
	if (NetMode == NM_Standalone)
	{
		return EAVVehicleNetRole::Standalone;
	}

	if (NetMode == NM_Client)
	{
		const ENetRole LocalRole = Owner->GetLocalRole();
		if (LocalRole == ROLE_Authority)
		{
			// Actor local no replicado en un cliente: no hay nada que corregir.
			return EAVVehicleNetRole::Standalone;
		}

		const APawn* OwnerPawn = Cast<APawn>(Owner);
		if (LocalRole == ROLE_AutonomousProxy || (OwnerPawn && OwnerPawn->IsLocallyControlled()))
		{
			return EAVVehicleNetRole::AutonomousProxy;
		}
		return EAVVehicleNetRole::SimulatedProxy;
	}

	// Dedicated / listen server.
	return Owner->HasAuthority() ? EAVVehicleNetRole::Server : EAVVehicleNetRole::SimulatedProxy;
}

EPhysicsReplicationMode UAVVehicleNetComponent::ComputeReplicationModeForRole(EAVVehicleNetRole Role) const
{
	const UAVVehicleNetDefinition* Def = NetDefinition;
	if (!Def)
	{
		return EPhysicsReplicationMode::Default;
	}

	const EPhysicsReplicationMode BaseMode = ResolveModeAvailability(Def->ReplicationMode);

	switch (Role)
	{
	case EAVVehicleNetRole::AutonomousProxy:
		// Con Resimulation todo el mundo resimula; si no, el conductor predice localmente con su modo propio.
		return BaseMode == EPhysicsReplicationMode::Resimulation
			? EPhysicsReplicationMode::Resimulation
			: ResolveModeAvailability(Def->AutonomousProxyReplicationMode);

	case EAVVehicleNetRole::SimulatedProxy:
		if (Def->bUseAVProxySmoothing)
		{
			// El motor no corrige: lo hace ApplyAVProxySmoothing.
			return EPhysicsReplicationMode::None;
		}
		return Def->bOverrideSimulatedProxyMode ? ResolveModeAvailability(Def->SimulatedProxyReplicationMode) : BaseMode;

	case EAVVehicleNetRole::Server:
	case EAVVehicleNetRole::Standalone:
	case EAVVehicleNetRole::None:
	default:
		return BaseMode;
	}
}

void UAVVehicleNetComponent::RefreshNetRole(bool bForce)
{
	AActor* Owner = GetOwner();
	if (!bInitialized || !Owner)
	{
		return;
	}

	const EAVVehicleNetRole NewRole = ComputeNetRole();
	if (!bForce && NewRole == CurrentRole)
	{
		return;
	}

	const EAVVehicleNetRole OldRole = CurrentRole;
	CurrentRole = NewRole;

	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	const UAVVehicleNetDefinition* Def = NetDefinition;

	// Modo de replicacion fisica (solo con red; cambiarlo limpia el objetivo de replicacion actual del motor).
	if (NewRole != EAVVehicleNetRole::Standalone && NewRole != EAVVehicleNetRole::None)
	{
		const EPhysicsReplicationMode DesiredMode = ComputeReplicationModeForRole(NewRole);
		if (Owner->GetPhysicsReplicationMode() != DesiredMode)
		{
			Owner->SetPhysicsReplicationMode(DesiredMode);
		}
		AppliedMode = DesiredMode;
	}
	else
	{
		AppliedMode = Owner->GetPhysicsReplicationMode();
	}

	// Estado de cliente: empezar a medir desde cero en el nuevo rol.
	bHasRepMovement = false;
	LastCorrectionError = 0.f;

	// Tick segun rol (barato: intervalos configurables, apagado donde no hace falta).
	bool bTick = false;
	float Interval = 0.f;
	switch (NewRole)
	{
	case EAVVehicleNetRole::Server:
		bTick = Settings && Settings->bEnableAdaptiveFrequency;
		Interval = Settings ? Settings->ServerWakeCheckInterval : 0.1f;
		break;

	case EAVVehicleNetRole::AutonomousProxy:
		bTick = true;
		Interval = Settings ? Settings->AutonomousCheckInterval : 0.1f;
		break;

	case EAVVehicleNetRole::SimulatedProxy:
		bTick = true;
		// El suavizado propio necesita correr cada frame; la medicion sola puede ir mas lenta.
		Interval = (Def && Def->bUseAVProxySmoothing) ? 0.f : (Settings ? Settings->ProxyCheckInterval : 0.05f);
		break;

	default:
		break;
	}

	SetComponentTickInterval(Interval);
	SetComponentTickEnabled(bTick);

	if (NewRole == EAVVehicleNetRole::Server)
	{
		EvaluateAdaptiveFrequency(true);
	}

	if (ShouldLog())
	{
		UE_LOG(LogAVVehicleNet, Verbose, TEXT("%s: rol de red %d -> %d, modo fisico %d, tick %s (%.3fs)."),
			*GetNameSafe(Owner), static_cast<int32>(OldRole), static_cast<int32>(NewRole), static_cast<int32>(AppliedMode),
			bTick ? TEXT("on") : TEXT("off"), Interval);
	}
}

void UAVVehicleNetComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	// Entrar/salir de un conductor cambia el rol local (cliente) y la ocupacion (servidor).
	RefreshNetRole(false);
	if (CurrentRole == EAVVehicleNetRole::Server)
	{
		EvaluateAdaptiveFrequency(true);
	}
}

void UAVVehicleNetComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bInitialized)
	{
		return;
	}

	// Barato: solo compara roles; reconfigura si cambio (p.ej. posesion replicada tarde).
	RefreshNetRole(false);

	switch (CurrentRole)
	{
	case EAVVehicleNetRole::Server:
		TickServer(DeltaTime);
		break;
	case EAVVehicleNetRole::AutonomousProxy:
	case EAVVehicleNetRole::SimulatedProxy:
		TickClient(DeltaTime);
		break;
	default:
		break;
	}
}

// ------------------------------------------------------------------------------------------------
// Servidor
// ------------------------------------------------------------------------------------------------

void UAVVehicleNetComponent::TickServer(float DeltaTime)
{
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	const UAVVehicleNetDefinition* Def = NetDefinition;
	const AActor* Owner = GetOwner();
	if (!Settings || !Def || !Owner || !Settings->bEnableAdaptiveFrequency)
	{
		return;
	}

	AdaptiveTimeAccumulator += DeltaTime;

	// Despertar: un vehiculo quieto que empieza a moverse (choque, empujon) sube la tasa ya.
	if (bWasIdle && Owner->GetVelocity().SizeSquared() > FMath::Square(Def->IdleSpeedThreshold))
	{
		AdaptiveTimeAccumulator = 0.f;
		EvaluateAdaptiveFrequency(true);
		return;
	}

	if (AdaptiveTimeAccumulator >= Settings->AdaptiveUpdateInterval)
	{
		AdaptiveTimeAccumulator = 0.f;
		EvaluateAdaptiveFrequency(true);
	}
}

float UAVVehicleNetComponent::ComputeNearestViewerDistance() const
{
	const UWorld* World = GetWorld();
	const AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return TNumericLimits<float>::Max();
	}

	// Itera solo PlayerControllers (no actores): O(jugadores) cada AdaptiveUpdateInterval.
	const FVector MyLocation = Owner->GetActorLocation();
	double BestDistSq = TNumericLimits<double>::Max();
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC)
		{
			continue;
		}
		const double DistSq = FVector::DistSquared(MyLocation, PC->GetFocalLocation());
		BestDistSq = FMath::Min(BestDistSq, DistSq);
	}

	return BestDistSq < TNumericLimits<double>::Max() ? static_cast<float>(FMath::Sqrt(BestDistSq)) : TNumericLimits<float>::Max();
}

bool UAVVehicleNetComponent::IsOccupiedByPlayer() const
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	if (const APawn* OwnerPawn = Cast<APawn>(Owner))
	{
		if (OwnerPawn->IsPlayerControlled())
		{
			return true;
		}
	}

	if (const IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(Owner))
	{
		const int32 NumSeats = Vehicle->GetNumSeats();
		for (int32 SeatIndex = 0; SeatIndex < NumSeats; ++SeatIndex)
		{
			const APawn* Occupant = Vehicle->GetSeatOccupant(SeatIndex);
			if (Occupant && Occupant->IsPlayerControlled())
			{
				return true;
			}
		}
	}
	return false;
}

void UAVVehicleNetComponent::EvaluateAdaptiveFrequency(bool bForceNetUpdateIfRaised)
{
	AActor* Owner = GetOwner();
	const UAVVehicleNetDefinition* Def = NetDefinition;
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	if (!Owner || !Def || !Settings || !Settings->bEnableAdaptiveFrequency || !Owner->HasAuthority() || GetNetMode() == NM_Standalone)
	{
		return;
	}

	const float MaxFrequency = FMath::Max(Def->MaxNetUpdateFrequency, 1.f);
	const float MinFrequency = FMath::Clamp(Def->MinNetUpdateFrequency, 0.1f, MaxFrequency);
	const float IdleFrequency = FMath::Clamp(Def->IdleNetUpdateFrequency, 0.1f, MaxFrequency);

	const float Speed = static_cast<float>(Owner->GetVelocity().Size());
	const bool bOccupied = IsOccupiedByPlayer();
	NearestViewerDistance = ComputeNearestViewerDistance();

	const bool bIdle = !bOccupied && Speed < Def->IdleSpeedThreshold;

	float TargetFrequency = IdleFrequency;
	if (!bIdle)
	{
		// Distancia: tasa maxima hasta FullRateDistance, minima desde MinRateDistance.
		float DistanceAlpha = 1.f;
		if (Def->MinRateDistance > Def->FullRateDistance)
		{
			DistanceAlpha = 1.f - FMath::Clamp((NearestViewerDistance - Def->FullRateDistance) / (Def->MinRateDistance - Def->FullRateDistance), 0.f, 1.f);
		}
		else
		{
			DistanceAlpha = NearestViewerDistance <= Def->FullRateDistance ? 1.f : 0.f;
		}
		const float DistanceFrequency = FMath::Lerp(MinFrequency, MaxFrequency, DistanceAlpha);

		// Velocidad: a baja velocidad el error por envio es chico, se puede bajar la tasa.
		float SpeedAlpha = 1.f;
		if (Def->SpeedForFullRateKmh > UE_KINDA_SMALL_NUMBER)
		{
			const float SpeedKmh = Speed * 0.036f;
			SpeedAlpha = FMath::Clamp(SpeedKmh / Def->SpeedForFullRateKmh, 0.f, 1.f);
		}
		const float LowSpeedScale = FMath::Clamp(Def->LowSpeedRateScale, 0.1f, 1.f);
		TargetFrequency = DistanceFrequency * FMath::Lerp(LowSpeedScale, 1.f, SpeedAlpha);

		if (bOccupied)
		{
			TargetFrequency = FMath::Max(TargetFrequency, Def->OccupiedMinNetUpdateFrequency);
		}
		TargetFrequency = FMath::Clamp(TargetFrequency, FMath::Min(IdleFrequency, MinFrequency), MaxFrequency);
	}

	const bool bLeavingIdle = bWasIdle && !bIdle;
	bWasIdle = bIdle;

	const float PreviousFrequency = CurrentNetFrequency;
	if (FMath::Abs(TargetFrequency - PreviousFrequency) > AVVehicleNetComponentPrivate::FrequencyChangeEpsilon)
	{
		Owner->SetNetUpdateFrequency(TargetFrequency);
		Owner->SetMinNetUpdateFrequency(FMath::Min(MinFrequency, TargetFrequency));
		CurrentNetFrequency = TargetFrequency;

		if (ShouldLog())
		{
			UE_LOG(LogAVVehicleNet, Verbose, TEXT("%s: NetUpdateFrequency %.1f -> %.1f (dist %.0f cm, %.0f km/h, ocupado %d)."),
				*GetNameSafe(Owner), PreviousFrequency, TargetFrequency, NearestViewerDistance, Speed * 0.036f, bOccupied ? 1 : 0);
		}
	}

	// Al subir mucho la tasa (o salir de reposo) mandar ya, sin esperar al proximo slot de la tasa vieja.
	if (bForceNetUpdateIfRaised && (bLeavingIdle || TargetFrequency > PreviousFrequency * 1.5f))
	{
		Owner->ForceNetUpdate();
	}
}

void UAVVehicleNetComponent::RequestImmediateNetUpdate()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (CurrentRole == EAVVehicleNetRole::Server)
	{
		EvaluateAdaptiveFrequency(false);
		Owner->ForceNetUpdate();
	}
	else
	{
		// Cliente: descartar el estado viejo para no medir un error falso.
		bHasRepMovement = false;
	}
}

float UAVVehicleNetComponent::GetCurrentNetUpdateFrequency() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetNetUpdateFrequency() : 0.f;
}

bool UAVVehicleNetComponent::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation, bool bDefaultRelevant) const
{
	if (bDefaultRelevant)
	{
		// La regla estandar (owner, NetCullDistanceSquared configurada por P04) ya lo acepta.
		return true;
	}

	const UAVVehicleNetDefinition* Def = NetDefinition;
	if (!Def || !Def->bAlwaysRelevantToOccupants)
	{
		return false;
	}

	const IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(GetOwner());
	if (!Vehicle)
	{
		return false;
	}

	// Un ocupante siempre necesita su vehiculo (pasajero con camara lejana, conductor con vista libre...).
	if (const APawn* ViewPawn = Cast<APawn>(ViewTarget))
	{
		if (Vehicle->FindSeatIndexForPawn(ViewPawn) != INDEX_NONE)
		{
			return true;
		}
	}
	if (const APlayerController* ViewerPC = Cast<APlayerController>(RealViewer))
	{
		if (const APawn* ViewerPawn = ViewerPC->GetPawn())
		{
			if (Vehicle->FindSeatIndexForPawn(ViewerPawn) != INDEX_NONE)
			{
				return true;
			}
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------------
// Clientes
// ------------------------------------------------------------------------------------------------

UPrimitiveComponent* UAVVehicleNetComponent::GetRootPrimitive() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Cast<UPrimitiveComponent>(Owner->GetRootComponent()) : nullptr;
}

bool UAVVehicleNetComponent::PollReplicatedMovement(double Now)
{
	const FRepMovement& RepMovement = GetOwner()->GetReplicatedMovement();
	if (!bHasRepMovement || RepMovement != LastRepMovement)
	{
		LastRepMovement = RepMovement;
		LastRepReceiveTime = Now;
		bHasRepMovement = true;
		return true;
	}
	return false;
}

void UAVVehicleNetComponent::ComputeExtrapolatedTarget(float ExtrapolationTime, FVector& OutLocation, FQuat& OutRotation) const
{
	const FVector BaseLocation = FRepMovement::RebaseOntoLocalOrigin(LastRepMovement.Location, GetOwner());
	OutLocation = BaseLocation + LastRepMovement.LinearVelocity * ExtrapolationTime;

	OutRotation = LastRepMovement.Rotation.Quaternion();
	if (ExtrapolationTime > 0.f)
	{
		// Velocidad angular replicada en grados/s (mundo).
		const FVector AngularVelocityRad = LastRepMovement.AngularVelocity * (UE_DOUBLE_PI / 180.0);
		const double AngularSpeed = AngularVelocityRad.Size();
		const double Angle = AngularSpeed * ExtrapolationTime;
		if (Angle > UE_KINDA_SMALL_NUMBER)
		{
			const FQuat Delta(AngularVelocityRad / AngularSpeed, Angle);
			OutRotation = Delta * OutRotation;
			OutRotation.Normalize();
		}
	}
}

float UAVVehicleNetComponent::GetLocalRoundTripSeconds() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const AController* Controller = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	const APlayerState* PlayerState = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	return PlayerState ? PlayerState->GetPingInMilliseconds() * 0.001f : 0.f;
}

void UAVVehicleNetComponent::HardSnapToReplicated(UPrimitiveComponent* Root, const FVector& TargetLocation, const FQuat& TargetRotation)
{
	// Teleport fisico: mueve el cuerpo sin barrido y conserva la simulacion; luego copia velocidades del servidor.
	Root->SetWorldLocationAndRotation(TargetLocation, TargetRotation, false, nullptr, ETeleportType::TeleportPhysics);
	Root->SetPhysicsLinearVelocity(LastRepMovement.LinearVelocity);
	Root->SetPhysicsAngularVelocityInDegrees(LastRepMovement.AngularVelocity);
	++HardSnapCount;

	if (ShouldLog())
	{
		UE_LOG(LogAVVehicleNet, Verbose, TEXT("%s: snap duro de proxy (error %.0f cm)."), *GetNameSafe(GetOwner()), LastCorrectionError);
	}
}

void UAVVehicleNetComponent::TickClient(float DeltaTime)
{
	AActor* Owner = GetOwner();
	const UAVVehicleNetDefinition* Def = NetDefinition;
	const UWorld* World = GetWorld();
	UPrimitiveComponent* Root = GetRootPrimitive();
	if (!Owner || !Def || !World || !Root || !Owner->IsReplicatingMovement() || !Root->IsSimulatingPhysics())
	{
		return;
	}

	if (!Owner->GetReplicatedMovement().bRepPhysics)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	const bool bIsSimulatedProxy = (CurrentRole == EAVVehicleNetRole::SimulatedProxy);

	if (PollReplicatedMovement(Now))
	{
		// Medicion del error al llegar estado nuevo. El conductor local va ~RTT adelantado respecto al estado recibido.
		const float Lead = bIsSimulatedProxy ? 0.f : FMath::Clamp(GetLocalRoundTripSeconds(), 0.f, AVVehicleNetComponentPrivate::MaxAutonomousLeadSeconds);
		FVector TargetLocation;
		FQuat TargetRotation;
		ComputeExtrapolatedTarget(Lead, TargetLocation, TargetRotation);

		LastCorrectionError = static_cast<float>(FVector::Dist(TargetLocation, Root->GetComponentLocation()));
		MaxCorrectionError = FMath::Max(MaxCorrectionError, LastCorrectionError);

		// Con correccion del motor: solo intervenir en errores grandes (desync, reentrada de relevancia, tasa baja).
		if (bIsSimulatedProxy && !Def->bUseAVProxySmoothing && Def->bHardSnapLargeProxyErrors &&
			LastCorrectionError > Def->MaxSmoothingCorrection)
		{
			HardSnapToReplicated(Root, TargetLocation, TargetRotation);
		}
	}

	if (bIsSimulatedProxy && Def->bUseAVProxySmoothing)
	{
		ApplyAVProxySmoothing(Root, DeltaTime, Now);
	}
}

void UAVVehicleNetComponent::ApplyAVProxySmoothing(UPrimitiveComponent* Root, float DeltaTime, double Now)
{
	const UAVVehicleNetDefinition* Def = NetDefinition;
	if (!bHasRepMovement || !Def || DeltaTime <= 0.f)
	{
		return;
	}

	const float Extrapolation = FMath::Clamp(static_cast<float>(Now - LastRepReceiveTime), 0.f, Def->ProxyMaxExtrapolationTime);
	FVector TargetLocation;
	FQuat TargetRotation;
	ComputeExtrapolatedTarget(Extrapolation, TargetLocation, TargetRotation);

	const FVector CurrentLocation = Root->GetComponentLocation();
	const FQuat CurrentRotation = Root->GetComponentQuat();
	const float PositionError = static_cast<float>(FVector::Dist(TargetLocation, CurrentLocation));

	if (PositionError > Def->MaxSmoothingCorrection)
	{
		LastCorrectionError = PositionError;
		MaxCorrectionError = FMath::Max(MaxCorrectionError, PositionError);
		HardSnapToReplicated(Root, TargetLocation, TargetRotation);
		return;
	}

	const float AngularErrorDeg = FMath::RadiansToDegrees(static_cast<float>(CurrentRotation.AngularDistance(TargetRotation)));
	if (PositionError < Def->ProxySmoothingDeadZone && AngularErrorDeg < AVVehicleNetComponentPrivate::AngularDeadZoneDeg)
	{
		// Suficientemente cerca: no tocar el cuerpo (no despertarlo ni pelear con la simulacion local).
		return;
	}

	// Suavizado exponencial independiente del framerate.
	const float Alpha = 1.f - FMath::Exp(-FMath::Max(Def->ProxySmoothingSpeed, 0.1f) * DeltaTime);

	const FVector NewLocation = CurrentLocation + (TargetLocation - CurrentLocation) * Alpha;
	FQuat NewRotation = FQuat::Slerp(CurrentRotation, TargetRotation, Alpha);
	NewRotation.Normalize();
	Root->SetWorldLocationAndRotation(NewLocation, NewRotation, false, nullptr, ETeleportType::TeleportPhysics);

	const FVector CurrentLinearVelocity = Root->GetPhysicsLinearVelocity();
	const FVector CurrentAngularVelocity = Root->GetPhysicsAngularVelocityInDegrees();
	Root->SetPhysicsLinearVelocity(FMath::Lerp(CurrentLinearVelocity, FVector(LastRepMovement.LinearVelocity), Alpha));
	Root->SetPhysicsAngularVelocityInDegrees(FMath::Lerp(CurrentAngularVelocity, FVector(LastRepMovement.AngularVelocity), Alpha));
}

void UAVVehicleNetComponent::ResetCorrectionStats()
{
	LastCorrectionError = 0.f;
	MaxCorrectionError = 0.f;
	HardSnapCount = 0;
}

bool UAVVehicleNetComponent::ShouldLog() const
{
	const UAVVehicleNetSettings* Settings = UAVVehicleNetSettings::Get();
	return Settings && Settings->bLogNetChanges;
}
