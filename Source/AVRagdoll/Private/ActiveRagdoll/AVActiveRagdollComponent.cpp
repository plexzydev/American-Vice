// American Vice - controlador de ragdoll activo (P05).

#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "ActiveRagdoll/AVRagdollProfile.h"
#include "ActiveRagdoll/AVRagdollSettings.h"
#include "ActiveRagdoll/AVRagdollBudgetSubsystem.h"
#include "Recovery/AVRagdollRecoveryComponent.h"
#include "AVLog.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Engine/CollisionProfile.h"
#include "CollisionQueryParams.h"
#include "Net/UnrealNetwork.h"

namespace AVActiveRagdollPrivate
{
	/** Orden de aplicacion de cadenas: las de abajo pisan a las de arriba (brazos y cabeza cuelgan del torso). */
	static const EAVBodyChain ChainApplyOrder[] = { EAVBodyChain::Torso, EAVBodyChain::Head, EAVBodyChain::Arms, EAVBodyChain::Legs };

	static const FAVRagdollStateProfile& GetEmptyStateProfile()
	{
		static const FAVRagdollStateProfile Empty;
		return Empty;
	}

	static constexpr int32 MaxPendingImpulses = 4;
	static constexpr int32 MaxBoneWalk = 64;
}

UAVActiveRagdollComponent::UAVActiveRagdollComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// Antes de la fisica: las fuerzas de proteccion/balance entran en el paso de simulacion de este frame.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	SetIsReplicatedByDefault(true);

	for (int32 Index = 0; Index < (int32)EAVBodyChain::Count; ++Index)
	{
		ChainMultipliers[Index] = 1.f;
		ChainMultiplierTimeLeft[Index] = 0.f;
	}

	bInitialized = false;
	bCollisionOverridden = false;
	bAnimTickOverridden = false;
	bMovementDisabledByRagdoll = false;
	bFrozen = false;
	bAnimsPausedByFreeze = false;
	bBudgetRevoked = false;
	bPendingRecovery = false;
	bDrivesDirty = false;
	bDrivesApplied = false;
	bWarnedMissingProfile = false;
	bWarnedNoPhysics = false;
}

void UAVActiveRagdollComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UAVActiveRagdollComponent, NetState);
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

void UAVActiveRagdollComponent::BeginPlay()
{
	Super::BeginPlay();

	SetComponentTickInterval(UAVRagdollSettings::Get()->ActiveTickInterval);
	ResolveProfile();
	TryAutoInitialize();
}

void UAVActiveRagdollComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this))
	{
		Budget->ReleaseSlot(this);
	}
	PendingImpulses.Reset();
	Super::EndPlay(EndPlayReason);
}

void UAVActiveRagdollComponent::TryAutoInitialize()
{
	if (bInitialized)
	{
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	// Fallback por si el duenio no llama InitializeRagdoll: malla del Character + primer UPhysicalAnimationComponent.
	USkeletalMeshComponent* FoundMesh = nullptr;
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		FoundMesh = Character->GetMesh();
	}
	if (!FoundMesh)
	{
		FoundMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	}
	if (FoundMesh)
	{
		InitializeRagdoll(FoundMesh, Owner->FindComponentByClass<UPhysicalAnimationComponent>());
	}
}

void UAVActiveRagdollComponent::InitializeRagdoll(USkeletalMeshComponent* InMesh, UPhysicalAnimationComponent* InPhysicalAnimation)
{
	if (!InMesh)
	{
		UE_LOG(LogAVRagdoll, Warning, TEXT("%s: InitializeRagdoll sin malla."), *GetNameSafe(GetOwner()));
		return;
	}
	if (bInitialized && Mesh == InMesh && PhysicalAnimation == InPhysicalAnimation)
	{
		return; // idempotente (auto-init + llamado de P10)
	}

	if (bInitialized && SimMode != EAVRagdollSimMode::None)
	{
		StopSimulation();
	}

	Mesh = InMesh;
	PhysicalAnimation = InPhysicalAnimation;
	bDrivesApplied = false;

	if (PhysicalAnimation)
	{
		PhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	}
	else
	{
		UE_LOG(LogAVRagdoll, Warning, TEXT("%s: sin UPhysicalAnimationComponent; el ragdoll funciona sin fuerza muscular."), *GetNameSafe(GetOwner()));
	}

	ResolveProfile();
	bInitialized = true;

	if (IsDedicatedServer() && !Mesh->bEnablePhysicsOnDedicatedServer)
	{
		UE_LOG(LogAVRagdoll, Warning, TEXT("%s: la malla no tiene bEnablePhysicsOnDedicatedServer; en servidor dedicado la capsula no seguira al ragdoll."),
			*GetNameSafe(GetOwner()));
	}

	// Estado replicado que llego antes de inicializar (join en progreso).
	if (!HasAuthority() && NetState.State != CurrentState && NetState.State != EAVRagdollState::Normal)
	{
		LastAppliedCounter = NetState.Counter;
		ApplyReplicatedState();
	}
}

void UAVActiveRagdollComponent::ResolveProfile()
{
	UAVRagdollProfile* Resolved = Profile;
	if (!Resolved)
	{
		const UAVRagdollSettings* Settings = UAVRagdollSettings::Get();
		if (!Settings->DefaultProfile.IsNull())
		{
			Resolved = Settings->DefaultProfile.LoadSynchronous();
		}
	}
	if (!Resolved)
	{
		if (!bWarnedMissingProfile)
		{
			bWarnedMissingProfile = true;
			UE_LOG(LogAVRagdoll, Warning, TEXT("%s: sin UAVRagdollProfile (componente ni Project Settings); se usan defaults de codigo."),
				*GetNameSafe(GetOwner()));
		}
		Resolved = GetMutableDefault<UAVRagdollProfile>();
	}
	ResolvedProfile = Resolved;
}

UAVRagdollProfile* UAVActiveRagdollComponent::GetProfile() const
{
	if (ResolvedProfile)
	{
		return ResolvedProfile;
	}
	return Profile ? Profile.Get() : GetMutableDefault<UAVRagdollProfile>();
}

const FAVRagdollStateProfile& UAVActiveRagdollComponent::GetStateProfile(EAVRagdollState State) const
{
	const UAVRagdollProfile* P = GetProfile();
	if (const FAVRagdollStateProfile* Found = P ? P->FindStateProfile(State) : nullptr)
	{
		return *Found;
	}
	// El asset no define el estado: usar el default de codigo.
	if (const FAVRagdollStateProfile* Fallback = GetDefault<UAVRagdollProfile>()->FindStateProfile(State))
	{
		return *Fallback;
	}
	return AVActiveRagdollPrivate::GetEmptyStateProfile();
}

// ------------------------------------------------------------------------------------------------
// Utilidades de red / estado
// ------------------------------------------------------------------------------------------------

bool UAVActiveRagdollComponent::HasAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

bool UAVActiveRagdollComponent::IsDedicatedServer() const
{
	return GetNetMode() == NM_DedicatedServer;
}

bool UAVActiveRagdollComponent::IsFullState(EAVRagdollState State)
{
	return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious || State == EAVRagdollState::Dead;
}

bool UAVActiveRagdollComponent::IsRagdollActive() const
{
	return SimMode != EAVRagdollSimMode::None;
}

bool UAVActiveRagdollComponent::CanSimulatePhysicsHere()
{
	if (!Mesh || !Mesh->GetPhysicsAsset())
	{
		if (!bWarnedNoPhysics)
		{
			bWarnedNoPhysics = true;
			UE_LOG(LogAVRagdoll, Warning, TEXT("%s: la malla no tiene Physics Asset; no hay ragdoll."), *GetNameSafe(GetOwner()));
		}
		return false;
	}
	if (IsDedicatedServer() && !Mesh->bEnablePhysicsOnDedicatedServer)
	{
		return false;
	}
	return true;
}

int32 UAVActiveRagdollComponent::ComputeBudgetPriority() const
{
	const UAVRagdollSettings* Settings = UAVRagdollSettings::Get();
	int32 Priority = Settings->NpcPriority;
	if (const APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		if (Pawn->IsLocallyControlled())
		{
			Priority = Settings->LocallyControlledPriority;
		}
		else if (Pawn->IsPlayerControlled())
		{
			Priority = Settings->PlayerPriority;
		}
	}
	if (CurrentState == EAVRagdollState::Dead)
	{
		Priority -= Settings->DeadPriorityPenalty;
	}
	return Priority;
}

void UAVActiveRagdollComponent::SetServerNetState(EAVRagdollState NewState, const FVector& InheritedVelocity)
{
	NetState.State = NewState;
	NetState.InheritedVelocity = FVector_NetQuantize10(InheritedVelocity);
	NetState.Counter = static_cast<uint8>(NetState.Counter + 1);
	LastAppliedCounter = NetState.Counter;

	// Cambio de estado poco frecuente: mandarlo ya (no espera al proximo NetUpdate).
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

void UAVActiveRagdollComponent::OnRep_NetState()
{
	if (!bInitialized)
	{
		// InitializeRagdoll aplica el estado pendiente.
		return;
	}
	if (NetState.Counter == LastAppliedCounter && NetState.State == CurrentState)
	{
		return;
	}
	LastAppliedCounter = NetState.Counter;
	ApplyReplicatedState();
}

void UAVActiveRagdollComponent::ApplyReplicatedState()
{
	switch (NetState.State)
	{
	case EAVRagdollState::Normal:
		if (CurrentState != EAVRagdollState::Normal && CurrentState != EAVRagdollState::HitReaction)
		{
			ApplyLocalState(EAVRagdollState::Normal, FVector::ZeroVector, -1.f);
		}
		break;

	case EAVRagdollState::Recovering:
		if (CurrentState != EAVRagdollState::Recovering)
		{
			ApplyLocalState(EAVRagdollState::Recovering, FVector::ZeroVector, -1.f);
		}
		break;

	case EAVRagdollState::HitReaction:
		break; // nunca se replica

	default:
		ApplyLocalState(NetState.State, NetState.InheritedVelocity, -1.f);
		break;
	}
}

bool UAVActiveRagdollComponent::ApplyLocalState(EAVRagdollState NewState, const FVector& InheritedVelocity, float Duration)
{
	if (!bInitialized)
	{
		TryAutoInitialize();
	}

	const EAVRagdollState OldState = CurrentState;
	const FAVRagdollStateProfile& StateProfile = GetStateProfile(NewState);
	float EffectiveDuration = Duration >= 0.f ? Duration : StateProfile.DefaultDuration;

	if (NewState == EAVRagdollState::HitReaction)
	{
		if (EffectiveDuration < 0.f)
		{
			EffectiveDuration = UAVRagdollSettings::Get()->FallbackHitReactionDuration;
		}
		// La hit reaction depende de conseguir simulacion parcial (presupuesto, distancia, dedicado).
		if (!EnterPartialSimulation())
		{
			return false;
		}
	}

	if (bFrozen)
	{
		Unfreeze();
	}

	CurrentState = NewState;
	StateElapsed = 0.f;
	StateDuration = EffectiveDuration;
	bBudgetRevoked = false;
	RevokedTime = 0.f;

	switch (NewState)
	{
	case EAVRagdollState::Normal:
		bPendingRecovery = false;
		BeginBlendOut();
		RestoreCharacterMovement();
		break;

	case EAVRagdollState::HitReaction:
		break;

	case EAVRagdollState::Falling:
	case EAVRagdollState::Unconscious:
	case EAVRagdollState::Dead:
		if (NewState == EAVRagdollState::Dead)
		{
			bPendingRecovery = false;
		}
		DisableCharacterMovement();
		if (!EnterFullSimulation(NewState, InheritedVelocity))
		{
			UE_LOG(LogAVRagdoll, Verbose, TEXT("%s: estado %d sin simulacion local (presupuesto/distancia/fisica)."),
				*GetNameSafe(GetOwner()), (int32)NewState);
		}
		break;

	case EAVRagdollState::Recovering:
		// La simulacion sigue hasta que P07 llame StopSimulationForRecovery (necesita la pose para el snapshot).
		bPendingRecovery = false;
		RecoveringWaitTime = 0.f;
		break;

	default:
		break;
	}

	if (OldState != NewState)
	{
		UE_LOG(LogAVRagdoll, Verbose, TEXT("%s: ragdoll %d -> %d"), *GetNameSafe(GetOwner()), (int32)OldState, (int32)NewState);
		OnRagdollStateChanged.Broadcast(OldState, NewState);
	}

	UpdateTickState();
	return true;
}

// ------------------------------------------------------------------------------------------------
// IAVRagdollInterface
// ------------------------------------------------------------------------------------------------

bool UAVActiveRagdollComponent::RequestRagdollState(EAVRagdollState NewState, float Duration)
{
	if (!bInitialized)
	{
		TryAutoInitialize();
	}

	if (NewState == EAVRagdollState::HitReaction)
	{
		// Local y cosmetico, en cualquier maquina (no en dedicado).
		if (IsFullState(CurrentState) || CurrentState == EAVRagdollState::Recovering || SimMode == EAVRagdollSimMode::Full)
		{
			return false;
		}
		return ApplyLocalState(EAVRagdollState::HitReaction, FVector::ZeroVector, Duration);
	}

	if (!HasAuthority())
	{
		return false;
	}

	switch (NewState)
	{
	case EAVRagdollState::Recovering:
		if (!IsFullState(CurrentState))
		{
			return false;
		}
		RequestRecovery();
		return CurrentState == EAVRagdollState::Recovering || bPendingRecovery;

	case EAVRagdollState::Normal:
		SetServerNetState(EAVRagdollState::Normal, FVector::ZeroVector);
		return ApplyLocalState(EAVRagdollState::Normal, FVector::ZeroVector, Duration);

	case EAVRagdollState::Falling:
	case EAVRagdollState::Unconscious:
	case EAVRagdollState::Dead:
	{
		// Muerto solo sale con Normal (revivir).
		if (CurrentState == EAVRagdollState::Dead && NewState != EAVRagdollState::Dead)
		{
			return false;
		}
		// Si ya hay ragdoll completo no se toca la velocidad; si no, hereda la del actor (caminando, corriendo).
		FVector Velocity = FVector::ZeroVector;
		if (SimMode != EAVRagdollSimMode::Full && GetOwner())
		{
			Velocity = GetOwner()->GetVelocity().GetClampedToMaxSize(GetProfile()->MaxInheritedSpeed);
		}
		SetServerNetState(NewState, Velocity);
		return ApplyLocalState(NewState, Velocity, Duration);
	}

	default:
		return false;
	}
}

void UAVActiveRagdollComponent::StartFullRagdoll(const FVector& InheritedVelocity)
{
	if (!HasAuthority())
	{
		return;
	}
	if (!bInitialized)
	{
		TryAutoInitialize();
	}

	const FVector Velocity = InheritedVelocity.GetClampedToMaxSize(GetProfile()->MaxInheritedSpeed);
	// Inconsciente/muerto siguen siendolo; el resto pasa a Falling.
	const EAVRagdollState Target = (CurrentState == EAVRagdollState::Dead || CurrentState == EAVRagdollState::Unconscious)
		? CurrentState : EAVRagdollState::Falling;

	SetServerNetState(Target, Velocity);
	ApplyLocalState(Target, Velocity, -1.f);
}

void UAVActiveRagdollComponent::RequestRecovery()
{
	if (!HasAuthority())
	{
		return;
	}
	if (CurrentState == EAVRagdollState::Dead)
	{
		// Revivir (P06 Revive / cheat): pasa a inconsciente (despierta el cuerpo congelado) y se levanta desde ahi.
		SetServerNetState(EAVRagdollState::Unconscious, FVector::ZeroVector);
		ApplyLocalState(EAVRagdollState::Unconscious, FVector::ZeroVector, -1.f);
	}
	if (CurrentState != EAVRagdollState::Falling && CurrentState != EAVRagdollState::Unconscious)
	{
		return;
	}
	bPendingRecovery = true;
	RecoveryRetryTimer = 0.f;
	TryStartRecovery();
	UpdateTickState();
}

void UAVActiveRagdollComponent::TryStartRecovery()
{
	if (!bPendingRecovery)
	{
		return;
	}
	if (CurrentState != EAVRagdollState::Falling && CurrentState != EAVRagdollState::Unconscious)
	{
		bPendingRecovery = false;
		return;
	}

	AActor* Owner = GetOwner();
	UAVRagdollRecoveryComponent* Recovery = Owner ? Owner->FindComponentByClass<UAVRagdollRecoveryComponent>() : nullptr;
	if (!Recovery)
	{
		// Sin P07: volver a animacion mezclando.
		bPendingRecovery = false;
		SetServerNetState(EAVRagdollState::Normal, FVector::ZeroVector);
		ApplyLocalState(EAVRagdollState::Normal, FVector::ZeroVector, -1.f);
		return;
	}

	if (Recovery->StartRecovery())
	{
		bPendingRecovery = false;
		// P07 puede haber llamado ya StopSimulationForRecovery (que pasa a Recovering).
		if (CurrentState != EAVRagdollState::Recovering)
		{
			SetServerNetState(EAVRagdollState::Recovering, FVector::ZeroVector);
			ApplyLocalState(EAVRagdollState::Recovering, FVector::ZeroVector, -1.f);
		}
	}
	else
	{
		RecoveryRetryTimer = UAVRagdollSettings::Get()->RecoveryRetryInterval;
	}
}

void UAVActiveRagdollComponent::ApplyRagdollImpulse(FName BoneName, const FVector& Impulse, bool bVelocityChange)
{
	if (Impulse.IsNearlyZero())
	{
		return;
	}
	if (SimMode != EAVRagdollSimMode::None && ApplyImpulseInternal(BoneName, Impulse, bVelocityChange))
	{
		return;
	}

	// Sin simulacion todavia (ej. el multicast de P06 llego antes del OnRep del estado): guardar un rato.
	const float Lifetime = UAVRagdollSettings::Get()->PendingImpulseLifetime;
	if (Lifetime <= 0.f || IsDedicatedServer())
	{
		return;
	}
	if (PendingImpulses.Num() >= AVActiveRagdollPrivate::MaxPendingImpulses)
	{
		PendingImpulses.RemoveAt(0);
	}
	FAVPendingRagdollImpulse& Pending = PendingImpulses.AddDefaulted_GetRef();
	Pending.BoneName = BoneName;
	Pending.Impulse = Impulse;
	Pending.TimeLeft = Lifetime;
	Pending.bVelocityChange = bVelocityChange;
	UpdateTickState();
}

// ------------------------------------------------------------------------------------------------
// Hit reactions / fuerza por cadena
// ------------------------------------------------------------------------------------------------

void UAVActiveRagdollComponent::PlayHitReaction(FName BoneName, const FVector& Impulse, float Duration)
{
	if (!bInitialized)
	{
		TryAutoInitialize();
	}
	if (!Mesh)
	{
		return;
	}

	// En ragdoll completo (o mezclando hacia afuera) solo se aplica el impulso.
	if (SimMode == EAVRagdollSimMode::Full || IsFullState(CurrentState) || CurrentState == EAVRagdollState::Recovering)
	{
		ApplyRagdollImpulse(BoneName, Impulse, false);
		return;
	}

	if (!ApplyLocalState(EAVRagdollState::HitReaction, FVector::ZeroVector, Duration))
	{
		return;
	}
	if (!Impulse.IsNearlyZero())
	{
		ApplyImpulseInternal(BoneName, Impulse, false);
	}
}

void UAVActiveRagdollComponent::SetChainStrengthMultiplier(EAVBodyChain Chain, float Multiplier, float Duration)
{
	const int32 Index = (int32)Chain;
	if (Index < 0 || Index >= (int32)EAVBodyChain::Count)
	{
		return;
	}
	ChainMultipliers[Index] = FMath::Max(0.f, Multiplier);
	ChainMultiplierTimeLeft[Index] = Duration > 0.f ? Duration : 0.f;
	bDrivesDirty = true;
	UpdateTickState();
}

void UAVActiveRagdollComponent::TickChainMultipliers(float DeltaTime)
{
	for (int32 Index = 0; Index < (int32)EAVBodyChain::Count; ++Index)
	{
		if (ChainMultiplierTimeLeft[Index] > 0.f)
		{
			ChainMultiplierTimeLeft[Index] -= DeltaTime;
			if (ChainMultiplierTimeLeft[Index] <= 0.f)
			{
				ChainMultiplierTimeLeft[Index] = 0.f;
				ChainMultipliers[Index] = 1.f;
				bDrivesDirty = true;
			}
		}
	}
}

bool UAVActiveRagdollComponent::AnyChainMultiplierTimed() const
{
	for (int32 Index = 0; Index < (int32)EAVBodyChain::Count; ++Index)
	{
		if (ChainMultiplierTimeLeft[Index] > 0.f)
		{
			return true;
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------------
// Recuperacion (P07)
// ------------------------------------------------------------------------------------------------

void UAVActiveRagdollComponent::StopSimulationForRecovery()
{
	if (CurrentState == EAVRagdollState::Dead)
	{
		return; // muerto no se levanta
	}

	if (HasAuthority() && NetState.State != EAVRagdollState::Recovering)
	{
		SetServerNetState(EAVRagdollState::Recovering, FVector::ZeroVector);
	}
	bPendingRecovery = false;

	if (CurrentState != EAVRagdollState::Recovering)
	{
		const EAVRagdollState OldState = CurrentState;
		CurrentState = EAVRagdollState::Recovering;
		StateElapsed = 0.f;
		StateDuration = -1.f;
		OnRagdollStateChanged.Broadcast(OldState, CurrentState);
	}

	StopSimulation();
	RecoveringWaitTime = 0.f;
	UpdateTickState();
}

void UAVActiveRagdollComponent::NotifyRecoveryFinished()
{
	if (CurrentState == EAVRagdollState::Dead)
	{
		return; // murio durante la recuperacion
	}
	if (HasAuthority() && NetState.State != EAVRagdollState::Normal)
	{
		SetServerNetState(EAVRagdollState::Normal, FVector::ZeroVector);
	}
	if (CurrentState != EAVRagdollState::Normal)
	{
		ApplyLocalState(EAVRagdollState::Normal, FVector::ZeroVector, -1.f);
	}
}

// ------------------------------------------------------------------------------------------------
// Simulacion
// ------------------------------------------------------------------------------------------------

bool UAVActiveRagdollComponent::EnterFullSimulation(EAVRagdollState NewState, const FVector& InheritedVelocity)
{
	if (!Mesh)
	{
		return false;
	}

	UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this);
	const FAVRagdollStateProfile& StateProfile = GetStateProfile(NewState);

	if (SimMode == EAVRagdollSimMode::Full)
	{
		// Ya en ragdoll: cambiar perfil de fuerzas, prioridad y, si viene, la velocidad.
		DriveState = NewState;
		BlendTarget = 1.f;
		BlendInTime = StateProfile.BlendInTime;
		if (!InheritedVelocity.IsNearlyZero())
		{
			Mesh->SetAllPhysicsLinearVelocity(InheritedVelocity, false);
		}
		Mesh->WakeAllRigidBodies();
		if (Budget)
		{
			Budget->RequestFullRagdollSlot(this, ComputeBudgetPriority());
		}
		ApplyDrives();
		return true;
	}

	if (!CanSimulatePhysicsHere())
	{
		return false;
	}

	// Proxies lejanos no simulan (el servidor siempre: la capsula sigue a la pelvis).
	if (!HasAuthority() && Budget && GetOwner() && !Budget->IsWithinSimulationDistance(GetOwner()->GetActorLocation()))
	{
		return false;
	}
	if (Budget && !Budget->RequestFullRagdollSlot(this, ComputeBudgetPriority()))
	{
		return false;
	}

	const bool bWasPartial = SimMode == EAVRagdollSimMode::Partial;

	ClearDrives();
	OverrideCollision(true);
	if (HasAuthority())
	{
		OverrideAnimTick();
	}

	Mesh->SetSimulatePhysics(true);
	if (!Mesh->IsAnySimulatingPhysics())
	{
		UE_LOG(LogAVRagdoll, Warning, TEXT("%s: no se pudo simular la malla (revisar Physics Asset / colision)."), *GetNameSafe(GetOwner()));
		Mesh->SetSimulatePhysics(false);
		RestoreCollision();
		RestoreAnimTick();
		if (Budget)
		{
			Budget->ReleaseSlot(this);
		}
		SimMode = EAVRagdollSimMode::None;
		BlendWeight = 0.f;
		return false;
	}

	if (!InheritedVelocity.IsNearlyZero())
	{
		// Desde parcial se suma (ya hay movimiento fisico); desde animacion se fija.
		Mesh->SetAllPhysicsLinearVelocity(InheritedVelocity, bWasPartial);
	}
	Mesh->WakeAllRigidBodies();

	SimMode = EAVRagdollSimMode::Full;
	DriveState = NewState;
	BlendInTime = StateProfile.BlendInTime;
	if (!bWasPartial)
	{
		BlendWeight = BlendInTime > 0.f ? 0.f : 1.f;
	}
	BlendTarget = 1.f;
	CapsuleFollowTimer = 0.f;

	ApplyBlendWeightToBodies();
	ApplyDrives();
	FlushPendingImpulses();
	return true;
}

bool UAVActiveRagdollComponent::EnterPartialSimulation()
{
	if (!Mesh || SimMode == EAVRagdollSimMode::Full)
	{
		return false;
	}

	const FAVRagdollStateProfile& StateProfile = GetStateProfile(EAVRagdollState::HitReaction);

	if (SimMode == EAVRagdollSimMode::Partial)
	{
		// Ya simulando (o mezclando hacia afuera): volver a subir.
		DriveState = EAVRagdollState::HitReaction;
		BlendTarget = 1.f;
		BlendInTime = StateProfile.BlendInTime;
		return true;
	}

	// Cosmetico: nunca en dedicado.
	if (IsDedicatedServer() || !CanSimulatePhysicsHere())
	{
		return false;
	}

	UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this);
	if (Budget && GetOwner() && !Budget->IsWithinSimulationDistance(GetOwner()->GetActorLocation()))
	{
		return false;
	}
	if (Budget && !Budget->RequestPartialSlot(this))
	{
		return false;
	}

	ClearDrives();
	OverrideCollision(false);

	// Simular las cadenas con peso > 0 (en orden: torso primero, luego sobreescriben cabeza/brazos/piernas).
	const UAVRagdollProfile* P = GetProfile();
	bool bAnySimulated = false;
	for (const EAVBodyChain Chain : AVActiveRagdollPrivate::ChainApplyOrder)
	{
		const FAVBoneList* Roots = P->FindChainRoots(Chain);
		if (!Roots)
		{
			continue;
		}
		const FAVRagdollChainStrength* Strength = StateProfile.Chains.Find(Chain);
		const bool bSimulate = Strength && Strength->PhysicsBlendWeight > 0.f;
		for (const FName& Root : Roots->Bones)
		{
			if (!Root.IsNone() && Mesh->GetBodyInstance(Root))
			{
				Mesh->SetAllBodiesBelowSimulatePhysics(Root, bSimulate, true);
				bAnySimulated |= bSimulate;
			}
		}
	}

	if (!bAnySimulated)
	{
		RestoreCollision();
		if (Budget)
		{
			Budget->ReleaseSlot(this);
		}
		return false;
	}

	SimMode = EAVRagdollSimMode::Partial;
	DriveState = EAVRagdollState::HitReaction;
	BlendInTime = StateProfile.BlendInTime;
	BlendWeight = BlendInTime > 0.f ? 0.f : 1.f;
	BlendTarget = 1.f;

	ApplyBlendWeightToBodies();
	ApplyDrives();
	FlushPendingImpulses();
	return true;
}

void UAVActiveRagdollComponent::StopSimulation()
{
	ClearDrives();

	if (Mesh && SimMode != EAVRagdollSimMode::None)
	{
		Mesh->SetSimulatePhysics(false);
		Mesh->SetAllBodiesSimulatePhysics(false);
		Mesh->ResetAllBodiesSimulatePhysics(); // respeta cuerpos "siempre simulados" del Physics Asset
		Mesh->SetAllBodiesPhysicsBlendWeight(0.f, true);
	}

	if (bAnimsPausedByFreeze && Mesh)
	{
		Mesh->bPauseAnims = false;
	}
	bAnimsPausedByFreeze = false;
	bFrozen = false;
	bBudgetRevoked = false;

	RestoreCollision();
	RestoreAnimTick();

	if (UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this))
	{
		Budget->ReleaseSlot(this);
	}

	SimMode = EAVRagdollSimMode::None;
	BlendWeight = 0.f;
	BlendTarget = 0.f;
	AppliedStrengthMultiplier = 1.f;
	if (PhysicalAnimation)
	{
		PhysicalAnimation->SetStrengthMultiplyer(1.f);
	}
}

void UAVActiveRagdollComponent::BeginBlendOut()
{
	if (SimMode == EAVRagdollSimMode::None)
	{
		return;
	}
	BlendOutTime = GetStateProfile(DriveState).BlendOutTime;
	BlendTarget = 0.f;
	if (BlendOutTime <= 0.f)
	{
		StopSimulation();
	}
}

void UAVActiveRagdollComponent::UpdateBlend(float DeltaTime)
{
	if (SimMode == EAVRagdollSimMode::None)
	{
		return;
	}
	if (BlendWeight != BlendTarget)
	{
		const float Time = BlendTarget > BlendWeight ? BlendInTime : BlendOutTime;
		BlendWeight = Time > 0.f ? FMath::FInterpConstantTo(BlendWeight, BlendTarget, DeltaTime, 1.f / Time) : BlendTarget;
		ApplyBlendWeightToBodies();
	}
	if (BlendTarget <= 0.f && BlendWeight <= KINDA_SMALL_NUMBER)
	{
		StopSimulation();
	}
}

void UAVActiveRagdollComponent::ApplyBlendWeightToBodies()
{
	if (!Mesh)
	{
		return;
	}
	if (SimMode == EAVRagdollSimMode::Full)
	{
		Mesh->SetAllBodiesPhysicsBlendWeight(BlendWeight, true);
	}
	else if (SimMode == EAVRagdollSimMode::Partial)
	{
		const UAVRagdollProfile* P = GetProfile();
		const FAVRagdollStateProfile& StateProfile = GetStateProfile(DriveState);
		for (const EAVBodyChain Chain : AVActiveRagdollPrivate::ChainApplyOrder)
		{
			const FAVBoneList* Roots = P->FindChainRoots(Chain);
			if (!Roots)
			{
				continue;
			}
			const FAVRagdollChainStrength* Strength = StateProfile.Chains.Find(Chain);
			const float Weight = Strength ? FMath::Clamp(Strength->PhysicsBlendWeight, 0.f, 1.f) * BlendWeight : 0.f;
			for (const FName& Root : Roots->Bones)
			{
				if (!Root.IsNone() && Mesh->GetBodyInstance(Root))
				{
					Mesh->SetAllBodiesBelowPhysicsBlendWeight(Root, Weight, false, true);
				}
			}
		}
	}
}

void UAVActiveRagdollComponent::ApplyDrives()
{
	bDrivesDirty = false;
	if (!PhysicalAnimation || !Mesh || SimMode == EAVRagdollSimMode::None)
	{
		return;
	}
	if (PhysicalAnimation->GetSkeletalMesh() != Mesh)
	{
		PhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	}

	const UAVRagdollProfile* P = GetProfile();
	const FAVRagdollStateProfile& StateProfile = GetStateProfile(DriveState);

	for (const EAVBodyChain Chain : AVActiveRagdollPrivate::ChainApplyOrder)
	{
		const FAVBoneList* Roots = P->FindChainRoots(Chain);
		if (!Roots)
		{
			continue;
		}
		const FAVRagdollChainStrength* Strength = StateProfile.Chains.Find(Chain);
		// En parcial, una cadena sin peso no simula: no hace falta motor.
		if (SimMode == EAVRagdollSimMode::Partial && (!Strength || Strength->PhysicsBlendWeight <= 0.f))
		{
			continue;
		}

		FPhysicalAnimationData Data; // sin entrada = motores en 0 (floja)
		if (Strength)
		{
			const float Mult = ChainMultipliers[(int32)Chain];
			Data.bIsLocalSimulation = Strength->bIsLocalSimulation;
			Data.OrientationStrength = Strength->OrientationStrength * Mult;
			Data.AngularVelocityStrength = Strength->AngularVelocityStrength * Mult;
			Data.PositionStrength = Strength->PositionStrength * Mult;
			Data.VelocityStrength = Strength->VelocityStrength * Mult;
			Data.MaxLinearForce = Strength->MaxLinearForce;
			Data.MaxAngularForce = Strength->MaxAngularForce;
		}

		for (const FName& Root : Roots->Bones)
		{
			if (!Root.IsNone() && Mesh->GetBodyInstance(Root))
			{
				PhysicalAnimation->ApplyPhysicalAnimationSettingsBelow(Root, Data, true);
				bDrivesApplied = true;
			}
		}
	}

	// Forzar a recalcular el multiplicador de fatiga.
	AppliedStrengthMultiplier = -1.f;
	UpdateStrengthMultiplier();
}

void UAVActiveRagdollComponent::ClearDrives()
{
	if (bDrivesApplied && PhysicalAnimation && Mesh)
	{
		// SetSkeletalMeshComponent borra todos los datos de motores y libera las restricciones.
		PhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	}
	bDrivesApplied = false;
}

void UAVActiveRagdollComponent::UpdateStrengthMultiplier()
{
	if (!PhysicalAnimation)
	{
		return;
	}
	const FAVRagdollStateProfile& StateProfile = GetStateProfile(DriveState);
	float Multiplier = 1.f;
	if (StateProfile.StrengthFadeTime > 0.f && CurrentState == DriveState)
	{
		Multiplier = FMath::Clamp(1.f - StateElapsed / StateProfile.StrengthFadeTime, 0.f, 1.f);
	}
	else if (CurrentState != DriveState && AppliedStrengthMultiplier >= 0.f)
	{
		return; // mezclando hacia afuera: no tocar
	}

	if (AppliedStrengthMultiplier < 0.f || FMath::Abs(Multiplier - AppliedStrengthMultiplier) > 0.02f
		|| (Multiplier <= 0.f && AppliedStrengthMultiplier > 0.f))
	{
		PhysicalAnimation->SetStrengthMultiplyer(Multiplier);
		AppliedStrengthMultiplier = Multiplier;
	}
}

void UAVActiveRagdollComponent::Freeze()
{
	if (bFrozen || !Mesh || SimMode != EAVRagdollSimMode::Full)
	{
		return;
	}
	if (HasAuthority())
	{
		UpdateServerCapsuleFollow(0.f, true);
	}

	// Sin motores los cuerpos pueden dormirse; dormidos casi no cuestan.
	ClearDrives();
	Mesh->PutAllRigidBodiesToSleep();

	if (CurrentState == EAVRagdollState::Dead && !Mesh->bPauseAnims)
	{
		Mesh->bPauseAnims = true;
		bAnimsPausedByFreeze = true;
	}

	if (UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this))
	{
		Budget->ReleaseSlot(this);
	}

	bFrozen = true;
	bBudgetRevoked = false;
	UpdateTickState();
}

void UAVActiveRagdollComponent::Unfreeze()
{
	if (!bFrozen)
	{
		return;
	}
	bFrozen = false;
	if (Mesh)
	{
		if (bAnimsPausedByFreeze)
		{
			Mesh->bPauseAnims = false;
		}
		if (SimMode == EAVRagdollSimMode::Full)
		{
			Mesh->WakeAllRigidBodies();
			if (UAVRagdollBudgetSubsystem* Budget = UAVRagdollBudgetSubsystem::Get(this))
			{
				Budget->RequestFullRagdollSlot(this, ComputeBudgetPriority());
			}
			bDrivesDirty = true;
		}
	}
	bAnimsPausedByFreeze = false;
}

void UAVActiveRagdollComponent::HandleBudgetSlotRevoked()
{
	if (SimMode == EAVRagdollSimMode::Partial)
	{
		// Parcial expulsado: cortar la hit reaction.
		StopSimulation();
		if (CurrentState == EAVRagdollState::HitReaction)
		{
			const EAVRagdollState OldState = CurrentState;
			CurrentState = EAVRagdollState::Normal;
			OnRagdollStateChanged.Broadcast(OldState, CurrentState);
		}
		UpdateTickState();
		return;
	}

	if (SimMode == EAVRagdollSimMode::Full && !bFrozen)
	{
		// Completo expulsado: congelar ya si esta quieto, si no al quedar quieto o tras un margen.
		if (IsAtRest())
		{
			Freeze();
		}
		else
		{
			bBudgetRevoked = true;
			RevokedTime = 0.f;
			UpdateTickState();
		}
	}
}

// ------------------------------------------------------------------------------------------------
// Colision / movimiento / animacion
// ------------------------------------------------------------------------------------------------

void UAVActiveRagdollComponent::OverrideCollision(bool bFull)
{
	if (!Mesh)
	{
		return;
	}
	if (!bCollisionOverridden)
	{
		SavedCollisionProfile = Mesh->GetCollisionProfileName();
		SavedCollisionEnabled = Mesh->GetCollisionEnabled();
		SavedObjectType = Mesh->GetCollisionObjectType();
		SavedCollisionResponses = Mesh->GetCollisionResponseToChannels();
		bCollisionOverridden = true;
	}

	const FName FullProfile = GetProfile()->FullRagdollCollisionProfile;
	if (bFull && !FullProfile.IsNone())
	{
		Mesh->SetCollisionProfileName(FullProfile);
	}
	// Los cuerpos QueryOnly no pueden simular: hace falta colision fisica.
	if (!CollisionEnabledHasPhysics(Mesh->GetCollisionEnabled()))
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
}

void UAVActiveRagdollComponent::RestoreCollision()
{
	if (!bCollisionOverridden || !Mesh)
	{
		bCollisionOverridden = false;
		return;
	}
	bCollisionOverridden = false;

	const bool bNamedProfile = !SavedCollisionProfile.IsNone() && SavedCollisionProfile != UCollisionProfile::CustomCollisionProfileName;
	if (bNamedProfile)
	{
		Mesh->SetCollisionProfileName(SavedCollisionProfile);
		if (Mesh->GetCollisionEnabled() != SavedCollisionEnabled)
		{
			Mesh->SetCollisionEnabled(SavedCollisionEnabled);
		}
	}
	else
	{
		Mesh->SetCollisionObjectType(SavedObjectType);
		Mesh->SetCollisionResponseToChannels(SavedCollisionResponses);
		Mesh->SetCollisionEnabled(SavedCollisionEnabled);
	}
}

void UAVActiveRagdollComponent::OverrideAnimTick()
{
	// En servidor la malla puede no refrescar huesos si no se renderiza; P07 y la capsula necesitan la pose real.
	if (!Mesh || bAnimTickOverridden)
	{
		return;
	}
	SavedAnimTickOption = static_cast<uint8>(Mesh->VisibilityBasedAnimTickOption);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	bAnimTickOverridden = true;
}

void UAVActiveRagdollComponent::RestoreAnimTick()
{
	if (!bAnimTickOverridden)
	{
		return;
	}
	bAnimTickOverridden = false;
	if (Mesh)
	{
		Mesh->VisibilityBasedAnimTickOption = static_cast<EVisibilityBasedAnimTickOption>(SavedAnimTickOption);
	}
}

void UAVActiveRagdollComponent::DisableCharacterMovement()
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	if (Movement->MovementMode != MOVE_None)
	{
		Movement->SetMovementMode(MOVE_None);
	}
	bMovementDisabledByRagdoll = true;
}

void UAVActiveRagdollComponent::RestoreCharacterMovement()
{
	if (!bMovementDisabledByRagdoll)
	{
		return;
	}
	bMovementDisabledByRagdoll = false;
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	// Si P07 ya puso Walking no se toca; si sigue en None, Falling aterriza solo al piso.
	if (Movement && Movement->MovementMode == MOVE_None)
	{
		Movement->SetMovementMode(MOVE_Falling);
	}
}

void UAVActiveRagdollComponent::UpdateServerCapsuleFollow(float DeltaTime, bool bForce)
{
	if (!HasAuthority() || SimMode != EAVRagdollSimMode::Full || (bFrozen && !bForce) || !Mesh)
	{
		return;
	}

	CapsuleFollowTimer -= DeltaTime;
	if (!bForce && CapsuleFollowTimer > 0.f)
	{
		return;
	}
	const UAVRagdollProfile* P = GetProfile();
	CapsuleFollowTimer = P->CapsuleFollowInterval;

	ACharacter* Character = Cast<ACharacter>(GetOwner());
	UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return;
	}

	// Capsula sobre el piso debajo de la pelvis: asi la posicion replicada (y la relevancia) es razonable.
	const FVector Pelvis = GetPelvisLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	FVector Target = Pelvis;

	if (P->CapsuleGroundTraceDistance > 0.f)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AVRagdollCapsuleFollow), false, Character);
		const FVector End = Pelvis - FVector(0.f, 0.f, P->CapsuleGroundTraceDistance);
		if (World->LineTraceSingleByChannel(Hit, Pelvis, End, P->CapsuleGroundTraceChannel, Params))
		{
			Target.Z = Hit.ImpactPoint.Z + HalfHeight;
		}
	}

	if (FVector::DistSquared(Target, Character->GetActorLocation()) > 1.f)
	{
		// Sin teleport: los cuerpos simulados (en espacio mundo) no se mueven con la capsula.
		Character->SetActorLocation(Target, false, nullptr, ETeleportType::None);
	}
}

// ------------------------------------------------------------------------------------------------
// Fuerzas activas
// ------------------------------------------------------------------------------------------------

void UAVActiveRagdollComponent::ApplyProtectiveArms(const FAVRagdollStateProfile& StateProfile, float DeltaTime)
{
	if (!StateProfile.bProtectiveArms || SimMode != EAVRagdollSimMode::Full || bFrozen || !Mesh)
	{
		return;
	}

	const UAVRagdollProfile* P = GetProfile();
	const FVector PelvisVelocity = GetPelvisVelocity();
	const float Speed = static_cast<float>(PelvisVelocity.Size());
	if (Speed < P->ProtectiveArmsMinSpeed)
	{
		return; // ya en el piso / quieto: no protege
	}

	const float Strength = FMath::Clamp(AppliedStrengthMultiplier, 0.f, 1.f) * BlendWeight;
	if (Strength <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	FBodyInstance* AnchorBody = Mesh->GetBodyInstance(P->ProtectiveArmsAnchorBone);
	if (!AnchorBody)
	{
		AnchorBody = Mesh->GetBodyInstance(P->PelvisBone);
	}
	if (!AnchorBody)
	{
		return;
	}
	const FVector Anchor = AnchorBody->GetUnrealWorldTransform().GetLocation();

	// Direccion de la caida (con sesgo al piso): ahi van las manos.
	FVector FallDir = (PelvisVelocity / Speed + FVector(0.f, 0.f, -P->ProtectiveArmsDownBias)).GetSafeNormal();
	if (FallDir.IsNearlyZero())
	{
		FallDir = FVector::DownVector;
	}
	FVector Side = FVector::CrossProduct(FallDir, FVector::UpVector).GetSafeNormal();
	if (Side.IsNearlyZero())
	{
		Side = Mesh->GetRightVector();
	}

	auto DriveHand = [&](FName HandBone)
	{
		if (HandBone.IsNone())
		{
			return;
		}
		FBodyInstance* HandBody = Mesh->GetBodyInstance(HandBone);
		if (!HandBody || !HandBody->IsInstanceSimulatingPhysics())
		{
			return;
		}
		const FVector HandLocation = HandBody->GetUnrealWorldTransform().GetLocation();
		// Cada mano va a su lado (no cruzar brazos).
		const float SideSign = FVector::DotProduct(HandLocation - Anchor, Side) >= 0.f ? 1.f : -1.f;
		const FVector Target = Anchor + FallDir * P->ProtectiveArmsReach + Side * (SideSign * P->ProtectiveArmsSideOffset);
		const FVector RelativeVelocity = HandBody->GetUnrealWorldVelocity() - PelvisVelocity;

		FVector Acceleration = (Target - HandLocation) * P->ProtectiveArmsStiffness - RelativeVelocity * P->ProtectiveArmsDamping;
		Acceleration = Acceleration.GetClampedToMaxSize(P->ProtectiveArmsMaxAcceleration) * Strength;
		Mesh->AddForce(Acceleration, HandBone, /*bAccelChange=*/true);
	};

	DriveHand(P->LeftHandBone);
	DriveHand(P->RightHandBone);
}

void UAVActiveRagdollComponent::ApplyBalance(const FAVRagdollStateProfile& StateProfile)
{
	if (!StateProfile.bBalance || StateProfile.BalanceStrength <= 0.f || SimMode == EAVRagdollSimMode::None || bFrozen || !Mesh)
	{
		return;
	}

	const UAVRagdollProfile* P = GetProfile();

	// Cuerpo de equilibrio: pelvis si simula; si no (parcial) la raiz del torso.
	FName BalanceBone = P->PelvisBone;
	FBodyInstance* BalanceBody = Mesh->GetBodyInstance(BalanceBone);
	if (!BalanceBody || !BalanceBody->IsInstanceSimulatingPhysics())
	{
		BalanceBody = nullptr;
		if (const FAVBoneList* TorsoRoots = P->FindChainRoots(EAVBodyChain::Torso))
		{
			for (const FName& Root : TorsoRoots->Bones)
			{
				FBodyInstance* Candidate = Root.IsNone() ? nullptr : Mesh->GetBodyInstance(Root);
				if (Candidate && Candidate->IsInstanceSimulatingPhysics())
				{
					BalanceBody = Candidate;
					BalanceBone = Root;
					break;
				}
			}
		}
	}
	if (!BalanceBody)
	{
		return;
	}

	const FVector BodyLocation = BalanceBody->GetUnrealWorldTransform().GetLocation();
	FVector HeadLocation;
	if (FBodyInstance* HeadBody = Mesh->GetBodyInstance(P->HeadBone))
	{
		HeadLocation = HeadBody->GetUnrealWorldTransform().GetLocation();
	}
	else if (Mesh->GetBoneIndex(P->HeadBone) != INDEX_NONE)
	{
		HeadLocation = Mesh->GetBoneLocation(P->HeadBone);
	}
	else
	{
		return;
	}

	const FVector CurrentUp = (HeadLocation - BodyLocation).GetSafeNormal();
	if (CurrentUp.IsNearlyZero())
	{
		return;
	}

	// Torque hacia la vertical (eje = current x up, angulo real) con amortiguacion.
	const FVector Axis = FVector::CrossProduct(CurrentUp, FVector::UpVector);
	const float SinAngle = static_cast<float>(Axis.Size());
	const float CosAngle = static_cast<float>(FVector::DotProduct(CurrentUp, FVector::UpVector));
	const float Angle = FMath::Atan2(SinAngle, CosAngle);
	FVector AngularAcceleration = FVector::ZeroVector;
	if (SinAngle > KINDA_SMALL_NUMBER)
	{
		AngularAcceleration = (Axis / SinAngle) * (Angle * StateProfile.BalanceStrength);
	}
	AngularAcceleration -= BalanceBody->GetUnrealWorldAngularVelocityInRadians() * P->BalanceDamping;
	AngularAcceleration = AngularAcceleration.GetClampedToMaxSize(P->BalanceMaxAngularAcceleration) * BlendWeight;

	Mesh->AddTorqueInRadians(AngularAcceleration, BalanceBone, /*bAccelChange=*/true);
}

// ------------------------------------------------------------------------------------------------
// Consultas
// ------------------------------------------------------------------------------------------------

FVector UAVActiveRagdollComponent::GetPelvisLocation() const
{
	if (Mesh)
	{
		const FName PelvisBone = GetProfile()->PelvisBone;
		if (const FBodyInstance* Body = Mesh->GetBodyInstance(PelvisBone))
		{
			if (Body->IsValidBodyInstance())
			{
				return Body->GetUnrealWorldTransform().GetLocation();
			}
		}
		if (Mesh->GetBoneIndex(PelvisBone) != INDEX_NONE)
		{
			return Mesh->GetBoneLocation(PelvisBone);
		}
		return Mesh->GetComponentLocation();
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

FVector UAVActiveRagdollComponent::GetPelvisVelocity() const
{
	if (Mesh && SimMode != EAVRagdollSimMode::None)
	{
		if (const FBodyInstance* Body = Mesh->GetBodyInstance(GetProfile()->PelvisBone))
		{
			if (Body->IsInstanceSimulatingPhysics())
			{
				return Body->GetUnrealWorldVelocity();
			}
		}
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetVelocity() : FVector::ZeroVector;
}

bool UAVActiveRagdollComponent::IsAtRest() const
{
	if (SimMode != EAVRagdollSimMode::Full || bFrozen)
	{
		return true;
	}
	const float Threshold = GetProfile()->RestLinearSpeedThreshold;
	return GetPelvisVelocity().SizeSquared() <= FMath::Square(Threshold);
}

FName UAVActiveRagdollComponent::FindSimulatedBone(FName BoneName) const
{
	if (!Mesh)
	{
		return NAME_None;
	}
	const UAVRagdollProfile* P = GetProfile();

	// Subir por la jerarquia hasta un cuerpo simulado.
	FName Current = BoneName.IsNone() ? P->PelvisBone : BoneName;
	for (int32 Guard = 0; Guard < AVActiveRagdollPrivate::MaxBoneWalk && !Current.IsNone(); ++Guard)
	{
		if (const FBodyInstance* Body = Mesh->GetBodyInstance(Current))
		{
			if (Body->IsInstanceSimulatingPhysics())
			{
				return Current;
			}
		}
		Current = Mesh->GetParentBone(Current);
	}

	// Ej. golpe en pierna con piernas animadas: usar la primera raiz simulada (torso primero).
	for (const EAVBodyChain Chain : AVActiveRagdollPrivate::ChainApplyOrder)
	{
		if (const FAVBoneList* Roots = P->FindChainRoots(Chain))
		{
			for (const FName& Root : Roots->Bones)
			{
				const FBodyInstance* Body = Root.IsNone() ? nullptr : Mesh->GetBodyInstance(Root);
				if (Body && Body->IsInstanceSimulatingPhysics())
				{
					return Root;
				}
			}
		}
	}
	return NAME_None;
}

bool UAVActiveRagdollComponent::ApplyImpulseInternal(FName BoneName, const FVector& Impulse, bool bVelocityChange)
{
	if (!Mesh || Impulse.IsNearlyZero())
	{
		return false;
	}
	const FName Target = FindSimulatedBone(BoneName);
	if (Target.IsNone())
	{
		return false;
	}
	if (bFrozen)
	{
		Unfreeze();
		UpdateTickState();
	}
	Mesh->AddImpulse(Impulse, Target, bVelocityChange);
	return true;
}

void UAVActiveRagdollComponent::FlushPendingImpulses()
{
	if (PendingImpulses.Num() == 0)
	{
		return;
	}
	// Copia: ApplyImpulseInternal no agrega pendientes, pero mejor no iterar el array que se resetea.
	TArray<FAVPendingRagdollImpulse, TInlineAllocator<4>> ToApply = MoveTemp(PendingImpulses);
	PendingImpulses.Reset();
	for (const FAVPendingRagdollImpulse& Pending : ToApply)
	{
		ApplyImpulseInternal(Pending.BoneName, Pending.Impulse, Pending.bVelocityChange);
	}
}

void UAVActiveRagdollComponent::TickPendingImpulses(float DeltaTime)
{
	if (PendingImpulses.Num() == 0)
	{
		return;
	}
	for (FAVPendingRagdollImpulse& Pending : PendingImpulses)
	{
		Pending.TimeLeft -= DeltaTime;
	}
	PendingImpulses.RemoveAll([](const FAVPendingRagdollImpulse& Pending) { return Pending.TimeLeft <= 0.f; });
}

// ------------------------------------------------------------------------------------------------
// Tick
// ------------------------------------------------------------------------------------------------

bool UAVActiveRagdollComponent::NeedsTick() const
{
	if (PendingImpulses.Num() > 0 || AnyChainMultiplierTimed())
	{
		return true;
	}
	if (bDrivesDirty && SimMode != EAVRagdollSimMode::None)
	{
		return true;
	}
	if (SimMode != EAVRagdollSimMode::None && !bFrozen)
	{
		return true;
	}
	if (CurrentState == EAVRagdollState::HitReaction)
	{
		return true;
	}
	if (HasAuthority() && (CurrentState == EAVRagdollState::Falling || CurrentState == EAVRagdollState::Unconscious)
		&& (StateDuration >= 0.f || bPendingRecovery))
	{
		return true;
	}
	return false;
}

void UAVActiveRagdollComponent::UpdateTickState()
{
	const bool bShouldTick = NeedsTick();
	if (IsComponentTickEnabled() != bShouldTick)
	{
		SetComponentTickEnabled(bShouldTick);
	}
}

void UAVActiveRagdollComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const UAVRagdollSettings* Settings = UAVRagdollSettings::Get();

	TickChainMultipliers(DeltaTime);
	if (bDrivesDirty)
	{
		ApplyDrives();
	}
	TickPendingImpulses(DeltaTime);

	StateElapsed += DeltaTime;
	UpdateBlend(DeltaTime);

	// Fuerzas activas (solo con el perfil del estado actual aplicado).
	if (SimMode != EAVRagdollSimMode::None && !bFrozen && CurrentState == DriveState)
	{
		const FAVRagdollStateProfile& StateProfile = GetStateProfile(DriveState);
		UpdateStrengthMultiplier();
		ApplyProtectiveArms(StateProfile, DeltaTime);
		ApplyBalance(StateProfile);
	}

	// Temporizadores por estado.
	switch (CurrentState)
	{
	case EAVRagdollState::HitReaction:
		if (StateDuration >= 0.f && StateElapsed >= StateDuration)
		{
			ApplyLocalState(EAVRagdollState::Normal, FVector::ZeroVector, -1.f);
		}
		break;

	case EAVRagdollState::Falling:
	case EAVRagdollState::Unconscious:
		if (HasAuthority())
		{
			if (!bPendingRecovery && StateDuration >= 0.f && StateElapsed >= StateDuration)
			{
				RequestRecovery();
			}
			else if (bPendingRecovery)
			{
				RecoveryRetryTimer -= DeltaTime;
				if (RecoveryRetryTimer <= 0.f)
				{
					TryStartRecovery();
				}
			}
		}
		break;

	case EAVRagdollState::Dead:
	{
		const float FreezeTime = Settings->DeadFreezeTime;
		if (FreezeTime > 0.f && SimMode == EAVRagdollSimMode::Full && !bFrozen && StateElapsed >= FreezeTime
			&& (IsAtRest() || StateElapsed >= FreezeTime * 2.f))
		{
			Freeze();
		}
		break;
	}

	case EAVRagdollState::Recovering:
		// Seguridad: si P07 no apaga la simulacion, se apaga sola.
		if (SimMode != EAVRagdollSimMode::None)
		{
			RecoveringWaitTime += DeltaTime;
			if (RecoveringWaitTime >= Settings->RecoveryStopTimeout)
			{
				UE_LOG(LogAVRagdoll, Verbose, TEXT("%s: Recovering sin StopSimulationForRecovery; se apaga la simulacion."), *GetNameSafe(GetOwner()));
				StopSimulation();
			}
		}
		break;

	default:
		break;
	}

	// Expulsado del presupuesto: congelar al quedar quieto o tras el margen.
	if (bBudgetRevoked && SimMode == EAVRagdollSimMode::Full && !bFrozen)
	{
		RevokedTime += DeltaTime;
		if (IsAtRest() || RevokedTime >= Settings->RevokedFreezeGraceTime)
		{
			Freeze();
		}
	}

	UpdateServerCapsuleFollow(DeltaTime, false);
	UpdateTickState();
}
