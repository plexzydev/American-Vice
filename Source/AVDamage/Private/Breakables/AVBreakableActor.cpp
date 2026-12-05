// American Vice - base de objetos rompibles (P09).

#include "Breakables/AVBreakableActor.h"
#include "Breakables/AVBreakableDefinition.h"
#include "Breakables/AVBreakableSettings.h"
#include "Breakables/AVBreakableSubsystem.h"
#include "AVLog.h"
#include "AVImpactLibrary.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Net/UnrealNetwork.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace AVBreakablePrivate
{
	// km/h -> cm/s
	constexpr float KmhToCms = 100000.f / 3600.f;

	// Warning de definicion faltante: una sola vez por sesion.
	bool bWarnedMissingDefinition = false;
}

AAVBreakableActor::AAVBreakableActor()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// Red: replicado, dormido hasta el primer cambio (los del nivel ni siquiera se envian hasta romperse).
	bReplicates = true;
	NetDormancy = DORM_Initial;
	SetNetUpdateFrequency(2.f);
	SetMinNetUpdateFrequency(0.5f);
	SetNetCullDistanceSquared(FMath::Square(15000.f));

	SetCanBeDamaged(true);
}

void AAVBreakableActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AAVBreakableActor, BreakState);
}

// ---------------------------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------------------------

void AAVBreakableActor::ResolveDefinition()
{
	if (Definition)
	{
		ResolvedDefinition = Definition;
		return;
	}

	const UAVBreakableDefinition* Resolved = nullptr;
	if (const UAVBreakableSettings* Settings = UAVBreakableSettings::Get())
	{
		if (!Settings->DefaultDefinition.IsNull())
		{
			Resolved = Settings->DefaultDefinition.LoadSynchronous();
		}
	}

	if (!Resolved)
	{
		// Defaults de codigo (CDO de la definicion).
		Resolved = GetDefault<UAVBreakableDefinition>();
		if (!AVBreakablePrivate::bWarnedMissingDefinition)
		{
			AVBreakablePrivate::bWarnedMissingDefinition = true;
			UE_LOG(LogAVBreakables, Warning, TEXT("%s sin Definition ni DefaultDefinition en settings: se usan defaults de codigo (aviso unico)."), *GetName());
		}
	}

	ResolvedDefinition = Resolved;
}

const UAVBreakableDefinition* AAVBreakableActor::GetEffectiveDefinition() const
{
	if (ResolvedDefinition)
	{
		return ResolvedDefinition;
	}
	if (Definition)
	{
		return Definition;
	}
	return GetDefault<UAVBreakableDefinition>();
}

float AAVBreakableActor::GetMaxHealth() const
{
	return FMath::Max(0.f, GetEffectiveDefinition()->MaxHealth);
}

void AAVBreakableActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	ResolveDefinition();

	if (const UPrimitiveComponent* IntactComponent = GetIntactCollisionComponent())
	{
		IntactCollisionEnabled = IntactComponent->GetCollisionEnabled();
		IntactObjectType = IntactComponent->GetCollisionObjectType();
		IntactResponses = IntactComponent->GetCollisionResponseToChannels();
		bIntactCollisionCaptured = true;
	}

	if (HasAuthority())
	{
		if (const UAVBreakableSettings* Settings = UAVBreakableSettings::Get())
		{
			const float Frequency = FMath::Max(0.1f, Settings->NetUpdateFrequency);
			SetNetUpdateFrequency(Frequency);
			SetMinNetUpdateFrequency(FMath::Min(Frequency, 0.5f));
			SetNetCullDistanceSquared(FMath::Square(FMath::Max(1000.f, Settings->NetCullDistance)));
		}

		if (!IsBroken())
		{
			Health = GetMaxHealth();
		}
	}
}

void AAVBreakableActor::BeginPlay()
{
	Super::BeginPlay();

	ResolveDefinition();

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();

	if (UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this))
	{
		Subsystem->RegisterBreakable(this);
		Subsystem->RequestPreload(Def);
	}

	if (HasAuthority())
	{
		if (!IsBroken())
		{
			Health = GetMaxHealth();
		}

		// Actores spawneados en runtime: DORM_Initial no aplica, pasan a dormidos tras el primer envio.
		if (!IsNetStartupActor() && NetDormancy == DORM_Initial)
		{
			SetNetDormancy(DORM_DormantAll);
		}
	}

	if (UPrimitiveComponent* IntactComponent = GetIntactCollisionComponent())
	{
		if (HasAuthority())
		{
			// Deteccion de autos solo en servidor (los clientes reciben el resultado por BreakState).
			IntactComponent->OnComponentBeginOverlap.AddUniqueDynamic(this, &AAVBreakableActor::HandleIntactBeginOverlap);
			IntactComponent->OnComponentHit.AddUniqueDynamic(this, &AAVBreakableActor::HandleIntactHit);
		}

		if (!bLocallyBroken)
		{
			ApplyIntactCollision(IntactComponent);
		}
	}

	// Por si el estado llego antes de BeginPlay (cliente que entra tarde) o se rompio en construccion.
	ApplyBreakStateLocal();
}

void AAVBreakableActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimerHandle);
	}

	if (UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this))
	{
		// Los componentes se destruyen con el actor: solo devolver presupuesto.
		Subsystem->UnregisterDebrisOwnedBy(this, false);
		Subsystem->UnregisterBreakable(this);
	}

	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------
// Danio (servidor)
// ---------------------------------------------------------------------------------------------

FAVDamageResult AAVBreakableActor::ApplyImpact(const FAVImpactEvent& Event)
{
	FAVDamageResult Result;
	if (!HasAuthority() || IsBroken() || !Event.IsValid())
	{
		return Result;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	const float Multiplier = Def->GetDamageMultiplier(Event.Type);

	Result.bHandled = true;
	if (Multiplier <= 0.f)
	{
		// Inmune a este tipo de impacto.
		Result.RemainingHealthNormalized = GetMaxHealth() > 0.f ? Health / GetMaxHealth() : 1.f;
		return Result;
	}

	const float Damage = FMath::Max(0.f, Event.Damage * Multiplier);

	bool bForceBreak = false;

	// Choque de vehiculo (P08) o choque generico por encima de la velocidad de ruptura.
	if ((Event.Type == EAVImpactType::VehicleHit || Event.Type == EAVImpactType::Collision)
		&& Event.RelativeSpeed >= Def->VehicleBreakSpeedKmh * AVBreakablePrivate::KmhToCms)
	{
		bForceBreak = true;
	}

	// Impulso fuerte (explosiones, escopetazo cercano).
	if (Def->BreakImpulseThreshold > 0.f && Event.Impulse * Multiplier >= Def->BreakImpulseThreshold)
	{
		bForceBreak = true;
	}

	Health = FMath::Max(0.f, Health - Damage);
	Result.AppliedDamage = Damage;

	if (bForceBreak || (Damage > 0.f && Health <= 0.f))
	{
		Health = 0.f;
		Break(Event);
		Result.bKilledOrDestroyed = true;
	}

	const float MaxHealth = GetMaxHealth();
	Result.RemainingHealthNormalized = MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f;
	return Result;
}

void AAVBreakableActor::Break(const FAVImpactEvent& Cause)
{
	if (!HasAuthority() || IsBroken())
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();

	// Despertar antes de cambiar el estado replicado (luego vuelve a dormirse solo).
	FlushNetDormancy();

	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(RespawnTimerHandle);
	}

	const FVector CauseLocation = Cause.Location;
	const bool bHasLocation = Cause.IsValid() && !CauseLocation.IsNearlyZero();

	FVector Direction = Cause.Direction;
	if (!Direction.Normalize())
	{
		Direction = FVector::UpVector;
	}

	Health = 0.f;
	BreakState.bBroken = true;
	BreakState.ImpactLocation = bHasLocation ? CauseLocation : GetActorLocation();
	BreakState.ImpulseDirection = Direction;
	BreakState.ImpulseStrength = FMath::Max(0.f, Cause.Impulse);
	BreakState.Counter = static_cast<uint8>(BreakState.Counter + 1);
	BreakState.ServerTime = GetServerTimeSeconds();
	ForceNetUpdate();

	UE_LOG(LogAVBreakables, Verbose, TEXT("%s roto (tipo %d, impulso %.0f)."), *GetName(), static_cast<int32>(Cause.Type), BreakState.ImpulseStrength);

	// El servidor no recibe OnRep: simula local (listen server / standalone; en dedicado solo apaga colision).
	ApplyBreakStateLocal();

	if (World && Def->RespawnTime > 0.f)
	{
		World->GetTimerManager().SetTimer(RespawnTimerHandle, this, &AAVBreakableActor::ResetBreakable, Def->RespawnTime, false);
	}
}

void AAVBreakableActor::ResetBreakable()
{
	if (!HasAuthority())
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimerHandle);
	}

	Health = GetMaxHealth();

	if (!IsBroken())
	{
		return;
	}

	FlushNetDormancy();
	BreakState.bBroken = false;
	BreakState.ImpulseStrength = 0.f;
	BreakState.Counter = static_cast<uint8>(BreakState.Counter + 1);
	BreakState.ServerTime = GetServerTimeSeconds();
	ForceNetUpdate();

	ApplyBreakStateLocal();
}

float AAVBreakableActor::GetServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.f;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return static_cast<float>(GameState->GetServerWorldTimeSeconds());
	}
	return static_cast<float>(World->GetTimeSeconds());
}

// ---------------------------------------------------------------------------------------------
// Vehiculos (servidor)
// ---------------------------------------------------------------------------------------------

void AAVBreakableActor::HandleIntactBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	TryBreakFromVehicle(OtherActor);
}

void AAVBreakableActor::HandleIntactHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	TryBreakFromVehicle(OtherActor);
}

void AAVBreakableActor::TryBreakFromVehicle(AActor* OtherActor)
{
	if (!HasAuthority() || IsBroken() || !OtherActor || OtherActor == this)
	{
		return;
	}

	IAVVehicleInterface* Vehicle = UAVImpactLibrary::FindVehicle(OtherActor);
	if (!Vehicle)
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	if (Def->GetDamageMultiplier(EAVImpactType::VehicleHit) <= 0.f)
	{
		return;
	}

	const FVector Velocity = Vehicle->GetVehicleVelocity();
	const float SpeedCms = static_cast<float>(Velocity.Size());
	if (SpeedCms < Def->VehicleBreakSpeedKmh * AVBreakablePrivate::KmhToCms)
	{
		return;
	}

	float VehicleMassKg = 1500.f;
	if (USkeletalMeshComponent* VehicleMesh = Vehicle->GetVehicleMesh())
	{
		if (VehicleMesh->IsSimulatingPhysics())
		{
			VehicleMassKg = FMath::Max(1.f, VehicleMesh->GetMass());
			if (Def->VehicleSpeedLossFraction > 0.f)
			{
				// Frena un poco al vehiculo (cambio de velocidad, independiente de la masa).
				VehicleMesh->AddImpulse(-Velocity * Def->VehicleSpeedLossFraction, NAME_None, true);
			}
		}
	}

	FAVImpactEvent Event;
	Event.Type = EAVImpactType::VehicleHit;
	Event.Damage = GetMaxHealth();
	// Momento transferido al objeto: lo que pierde el auto (con un minimo para que las piezas vuelen).
	Event.Impulse = VehicleMassKg * SpeedCms * FMath::Max(Def->VehicleSpeedLossFraction, 0.05f);
	Event.Location = GetActorLocation();
	Event.Direction = Velocity.GetSafeNormal();
	Event.RelativeSpeed = SpeedCms;
	Event.Instigator = Vehicle->GetSeatOccupant(Vehicle->GetDriverSeatIndex());
	Event.Causer = OtherActor;
	Event.ServerTime = GetServerTimeSeconds();

	Break(Event);
}

// ---------------------------------------------------------------------------------------------
// Estado local (cada maquina)
// ---------------------------------------------------------------------------------------------

void AAVBreakableActor::OnRep_BreakState()
{
	ApplyBreakStateLocal();
}

void AAVBreakableActor::ApplyBreakStateLocal()
{
	if (BreakState.bBroken)
	{
		if (bLocallyBroken && LastAppliedCounter == BreakState.Counter)
		{
			return;
		}

		// Hubo un reset intermedio que no vimos: volver a intacto antes de la nueva ruptura.
		if (bLocallyBroken)
		{
			RestoreIntactLocal();
		}

		bLocallyBroken = true;
		LastAppliedCounter = BreakState.Counter;
		SimulateBreakLocal(BreakState);
		OnBreakStateChanged.Broadcast(this, true);
	}
	else
	{
		LastAppliedCounter = BreakState.Counter;
		if (!bLocallyBroken)
		{
			return;
		}

		bLocallyBroken = false;
		RestoreIntactLocal();
		OnBreakStateChanged.Broadcast(this, false);
	}
}

void AAVBreakableActor::SimulateBreakLocal(const FAVBreakState& State)
{
	// Base: solo efectos (FX + sonido). Las piezas/fractura las agregan las subclases.
	if (!ShouldSimulateDebris(State))
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	const FVector Location = State.ImpactLocation;

	if (!Def->BreakFX.IsNull())
	{
		// Precargado en BeginPlay (RequestPreload); la carga sincronica es solo el caso raro.
		UNiagaraSystem* FX = Def->BreakFX.Get();
		if (!FX)
		{
			FX = Def->BreakFX.LoadSynchronous();
		}
		if (FX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FX, Location, FVector(State.ImpulseDirection).Rotation());
		}
	}

	if (!Def->BreakSound.IsNull())
	{
		USoundBase* Sound = Def->BreakSound.Get();
		if (!Sound)
		{
			Sound = Def->BreakSound.LoadSynchronous();
		}
		if (Sound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, FRotator::ZeroRotator);
		}
	}
}

void AAVBreakableActor::RestoreIntactLocal()
{
	if (UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this))
	{
		Subsystem->UnregisterDebrisOwnedBy(this, true);
	}
}

void AAVBreakableActor::CleanupDebrisPiece(UPrimitiveComponent* Piece)
{
	if (Piece && Piece->GetOwner() == this)
	{
		Piece->DestroyComponent();
	}
}

bool AAVBreakableActor::ShouldSimulateDebris(const FAVBreakState& State) const
{
	const UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}

	// Clientes: no reproducir rupturas viejas (entrada tarde o relevancia recuperada).
	if (!HasAuthority())
	{
		const AGameStateBase* GameState = World->GetGameState();
		if (!GameState)
		{
			return false;
		}
		const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
		const float Window = Settings ? Settings->LateJoinEffectsWindowSeconds : 2.f;
		const double Age = GameState->GetServerWorldTimeSeconds() - static_cast<double>(State.ServerTime);
		if (Age > Window)
		{
			return false;
		}
	}

	const UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this);
	if (!Subsystem)
	{
		return false;
	}

	const FVector Location = FVector(State.ImpactLocation).IsNearlyZero() ? GetActorLocation() : FVector(State.ImpactLocation);
	return Subsystem->IsWithinDebrisDistance(Location);
}

FVector AAVBreakableActor::ComputeDebrisVelocity(const FAVBreakState& State, float MassKg, FRandomStream& Stream) const
{
	const UAVBreakableDefinition* Def = GetEffectiveDefinition();

	FVector Direction = State.ImpulseDirection;
	if (!Direction.Normalize())
	{
		Direction = FVector::UpVector;
	}
	Direction += FVector::UpVector * Def->DebrisUpwardBias;
	Direction += Stream.VRand() * Def->DebrisRandomSpread;
	if (!Direction.Normalize())
	{
		Direction = FVector::UpVector;
	}

	const float MinSpeed = FMath::Max(0.f, Def->MinDebrisSpeed);
	const float MaxSpeed = FMath::Max(MinSpeed, Def->MaxDebrisSpeed);
	float Speed = State.ImpulseStrength * Def->PieceImpulseScale / FMath::Max(MassKg, 0.1f);
	Speed = FMath::Clamp(Speed, MinSpeed, MaxSpeed) * static_cast<float>(Stream.FRandRange(0.8, 1.2));

	return Direction * Speed;
}

int32 AAVBreakableActor::GetDebrisSeed(const FAVBreakState& State) const
{
	return static_cast<int32>(HashCombine(GetTypeHash(GetFName()), static_cast<uint32>(State.Counter)));
}

void AAVBreakableActor::ApplyIntactCollision(UPrimitiveComponent* Component) const
{
	if (!Component)
	{
		return;
	}

	const ECollisionEnabled::Type Enabled = IntactCollisionEnabled.GetValue() == ECollisionEnabled::NoCollision
		? ECollisionEnabled::QueryAndPhysics
		: IntactCollisionEnabled.GetValue();

	// Restaurar tipo y respuestas originales (ConfigureDebrisCollision pudo cambiarlos).
	if (bIntactCollisionCaptured)
	{
		Component->SetCollisionObjectType(IntactObjectType.GetValue());
		Component->SetCollisionResponseToChannels(IntactResponses);
	}
	Component->SetCollisionEnabled(Enabled);

	if (!bAutoConfigureCollision)
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	if (Def->bBlockVehiclesUntilBroken)
	{
		// Muro: bloquea; la ruptura llega por ApplyImpact (VehicleHit de P08).
		Component->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);
	}
	else
	{
		// Poste/caja: el auto lo atraviesa y el servidor lo rompe por overlap.
		Component->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Overlap);
		Component->SetGenerateOverlapEvents(true);
	}
}

void AAVBreakableActor::ConfigureDebrisCollision(UPrimitiveComponent* Component)
{
	if (!Component)
	{
		return;
	}

	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	const bool bPawns = Settings && Settings->bDebrisCollidesWithPawns;
	const bool bVehicles = Settings && Settings->bDebrisCollidesWithVehicles;

	// Piezas cosmeticas: solo fisica, sin queries (no frenan balas ni camara).
	Component->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Component->SetCollisionObjectType(ECC_PhysicsBody);
	Component->SetCollisionResponseToAllChannels(ECR_Block);
	Component->SetCollisionResponseToChannel(ECC_Pawn, bPawns ? ECR_Block : ECR_Ignore);
	Component->SetCollisionResponseToChannel(ECC_Vehicle, bVehicles ? ECR_Block : ECR_Ignore);
	Component->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Component->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Component->SetGenerateOverlapEvents(false);
	Component->SetNotifyRigidBodyCollision(false);
}
