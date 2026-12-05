// American Vice - P06 Reacciones fisicas a impactos.

#include "Reactions/AVImpactReactionComponent.h"
#include "Reactions/AVImpactReactionDefinition.h"
#include "Reactions/AVImpactReactionSettings.h"
#include "Reactions/AVHealthComponent.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/RichCurve.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

namespace AVImpactReactionPrivate
{
	/** cm/s -> km/h */
	static constexpr float CmPerSecToKmh = 0.036f;

	static bool IsFullRagdollState(EAVRagdollState State)
	{
		return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious || State == EAVRagdollState::Dead;
	}

	static float SanitizeScalar(float Value, float Min, float Max)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, Min, Max) : Min;
	}

	/** Direccion horizontal normalizada con fallback. */
	static FVector Horizontal(const FVector& V, const FVector& Fallback)
	{
		const FVector H = V.GetSafeNormal2D();
		return H.IsNearlyZero() ? Fallback.GetSafeNormal2D() : H;
	}

	/** Direccion horizontal levantada AngleDeg grados. */
	static FVector RaiseDirection(const FVector& Horizontal2D, float AngleDeg)
	{
		const float Rad = FMath::DegreesToRadians(FMath::Clamp(AngleDeg, 0.f, 89.f));
		return (Horizontal2D * FMath::Cos(Rad) + FVector::UpVector * FMath::Sin(Rad)).GetSafeNormal();
	}
}

UAVImpactReactionComponent::UAVImpactReactionComponent()
{
	// Solo tickea mientras espera aplicar un impulso al ragdoll completo.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UAVImpactReactionComponent::BeginPlay()
{
	Super::BeginPlay();

	CacheComponents();

	if (!Definition)
	{
		const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();
		if (Settings && !Settings->DefaultDefinition.IsNull())
		{
			// Asset chico y compartido: carga unica (despues queda en memoria).
			ResolvedSettingsDefinition = Settings->DefaultDefinition.LoadSynchronous();
		}
	}

	if (const UAVImpactReactionDefinition* Def = GetEffectiveDefinition())
	{
		RequestMontageLoad(*Def);
	}
}

void UAVImpactReactionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	MontageLoadHandle.Reset();
	PendingImpulse.Reset();
	Super::EndPlay(EndPlayReason);
}

void UAVImpactReactionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!PendingImpulse.IsSet())
	{
		SetComponentTickEnabled(false);
		return;
	}

	if (TryApplyPendingImpulse() || GetWorldTime() > PendingImpulse.GetValue().ExpireTime)
	{
		PendingImpulse.Reset();
		SetComponentTickEnabled(false);
	}
}

// ------------------------------------------------------------------------------------------------
// IAVImpactReceiver

bool UAVImpactReactionComponent::CanReactToImpact(const FAVImpactEvent& Event) const
{
	if (!bReactionsEnabled || !Event.IsValid())
	{
		return false;
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	// Dentro del vehiculo no hay reaccion fisica (el vehiculo recibe el impacto).
	if (const IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Owner))
	{
		if (Occupant->GetVehicleState() == EAVCharacterVehicleState::InVehicle)
		{
			return false;
		}
	}
	return true;
}

void UAVImpactReactionComponent::ReceiveImpact(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !bReactionsEnabled)
	{
		return;
	}

	const UAVImpactReactionDefinition* Def = GetEffectiveDefinition();
	if (!Def)
	{
		return;
	}

	FAVImpactEvent SafeEvent = SanitizeEvent(Event);
	const FReactionParams Params = ComputeParams(SafeEvent, *Def);
	SafeEvent.BodyZone = Params.Zone;   // los clientes no vuelven a resolver

	const bool bKilled = DamageResult.bKilledOrDestroyed || IsOwnerDead();
	const EAVImpactReactionResult Result = DecideResult(SafeEvent, DamageResult, Params, *Def);
	if (Result == EAVImpactReactionResult::None)
	{
		return;
	}

	ApplyAuthorityState(Result, Params, bKilled, *Def);

	// Fall/Launched/Knockout siempre se replican; lo cosmetico respeta el limite por segundo.
	if (IsFullRagdollResult(Result) || ConsumeReactionBudget(*Def))
	{
		MulticastImpactReaction(SafeEvent, Result);
	}

	UE_LOG(LogAVImpactReaction, Verbose, TEXT("%s ReceiveImpact type=%d zone=%d result=%d mag=%.1f killed=%d"),
		*GetNameSafe(Owner), static_cast<int32>(SafeEvent.Type), static_cast<int32>(Params.Zone),
		static_cast<int32>(Result), Params.Magnitude, bKilled ? 1 : 0);
}

void UAVImpactReactionComponent::MulticastImpactReaction_Implementation(const FAVImpactEvent& Event, EAVImpactReactionResult Result)
{
	if (!bReactionsEnabled)
	{
		return;
	}
	SimulateReactionLocal(SanitizeEvent(Event), Result);
}

EAVImpactReactionResult UAVImpactReactionComponent::SimulateImpactLocal(const FAVImpactEvent& Event)
{
	if (!bReactionsEnabled || !Event.IsValid() || !GetOwner())
	{
		return EAVImpactReactionResult::None;
	}

	const UAVImpactReactionDefinition* Def = GetEffectiveDefinition();
	if (!Def)
	{
		return EAVImpactReactionResult::None;
	}

	FAVImpactEvent SafeEvent = SanitizeEvent(Event);
	const FReactionParams Params = ComputeParams(SafeEvent, *Def);
	SafeEvent.BodyZone = Params.Zone;

	FAVDamageResult NoDamage;
	NoDamage.bKilledOrDestroyed = IsOwnerDead();
	const EAVImpactReactionResult Result = DecideResult(SafeEvent, NoDamage, Params, *Def);
	if (Result == EAVImpactReactionResult::None)
	{
		return Result;
	}

	if (GetOwner()->HasAuthority())
	{
		ApplyAuthorityState(Result, Params, NoDamage.bKilledOrDestroyed, *Def);
	}
	SimulateReactionLocal(SafeEvent, Result);
	return Result;
}

EAVBodyZone UAVImpactReactionComponent::ResolveBodyZone(FName BoneName) const
{
	if (BoneName.IsNone())
	{
		return EAVBodyZone::None;
	}
	if (const UAVImpactReactionDefinition* Def = GetEffectiveDefinition())
	{
		if (const EAVBodyZone* Found = Def->BoneZoneOverrides.Find(BoneName))
		{
			return *Found;
		}
	}
	return UAVImpactLibrary::GetDefaultBodyZoneForBone(BoneName);
}

const UAVImpactReactionDefinition* UAVImpactReactionComponent::GetEffectiveDefinition() const
{
	if (Definition)
	{
		return Definition;
	}
	if (ResolvedSettingsDefinition)
	{
		return ResolvedSettingsDefinition;
	}
	if (!bWarnedMissingDefinition)
	{
		bWarnedMissingDefinition = true;
		UE_LOG(LogAVImpactReaction, Warning, TEXT("%s: sin UAVImpactReactionDefinition (componente ni settings); usando defaults de codigo."),
			*GetNameSafe(GetOwner()));
	}
	return GetDefault<UAVImpactReactionDefinition>();
}

// ------------------------------------------------------------------------------------------------
// Calculo

FAVImpactEvent UAVImpactReactionComponent::SanitizeEvent(const FAVImpactEvent& Event) const
{
	using namespace AVImpactReactionPrivate;

	const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();
	const float MaxImpulse = Settings ? Settings->MaxAcceptedImpulse : 500000.f;
	const float MaxSpeed = Settings ? Settings->MaxAcceptedRelativeSpeed : 20000.f;

	FAVImpactEvent Out = Event;
	Out.Impulse = SanitizeScalar(Event.Impulse, 0.f, MaxImpulse);
	Out.RelativeSpeed = SanitizeScalar(Event.RelativeSpeed, 0.f, MaxSpeed);
	Out.Radius = SanitizeScalar(Event.Radius, 0.f, 100000.f);
	Out.Damage = SanitizeScalar(Event.Damage, 0.f, 1000000.f);

	const AActor* Owner = GetOwner();
	const FVector OwnerLocation = Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
	if (Out.Location.ContainsNaN())
	{
		Out.Location = OwnerLocation;
	}

	FVector Dir = FVector(Event.Direction);
	Dir = Dir.ContainsNaN() ? FVector::ZeroVector : Dir.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		// Sin direccion: desde el punto de impacto hacia el personaje.
		Dir = (OwnerLocation - FVector(Out.Location)).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			Dir = Owner ? -Owner->GetActorForwardVector() : FVector::ForwardVector;
		}
	}
	Out.Direction = Dir;
	return Out;
}

UAVImpactReactionComponent::FReactionParams UAVImpactReactionComponent::ComputeParams(const FAVImpactEvent& Event,
	const UAVImpactReactionDefinition& Def) const
{
	using namespace AVImpactReactionPrivate;

	FReactionParams Params;
	Params.Zone = Event.BodyZone != EAVBodyZone::None ? Event.BodyZone : ResolveBodyZone(Event.HitBone);
	Params.Bone = Event.HitBone.IsNone() ? Def.DefaultImpulseBone : Event.HitBone;

	const AActor* Owner = GetOwner();
	const FVector OwnerLocation = Owner ? Owner->GetActorLocation() : FVector(Event.Location);
	const FVector OwnerForward = Owner ? Owner->GetActorForwardVector() : FVector::ForwardVector;
	const FVector Dir = FVector(Event.Direction);
	Params.PushDirection = Horizontal(Dir, -OwnerForward);

	switch (Event.Type)
	{
	case EAVImpactType::Bullet:
	{
		const FAVBulletReactionConfig& Config = Def.GetBulletConfig(Event.Caliber);
		const float Base = Event.Impulse > 0.f ? Event.Impulse : Config.BaseImpulse;
		Params.Magnitude = Base * Config.ImpulseMultiplier * Def.GetZoneImpulseMultiplier(Params.Zone);
		Params.BoneImpulse = Dir * Params.Magnitude;
		Params.HitReactionDuration = Config.HitReactionDuration;
		Params.ChainWeakenMultiplier = Config.ChainWeakenMultiplier;
		Params.ChainWeakenDuration = Config.ChainWeakenDuration;
		break;
	}
	case EAVImpactType::Melee:
	{
		const float Base = Event.Impulse > 0.f ? Event.Impulse : Def.MeleeBaseImpulse;
		Params.Magnitude = Base * Def.GetZoneImpulseMultiplier(Params.Zone);
		Params.BoneImpulse = Dir * Params.Magnitude;
		Params.HitReactionDuration = Def.MeleeHitReactionDuration;
		Params.ChainWeakenMultiplier = Def.DefaultBullet.ChainWeakenMultiplier;
		Params.ChainWeakenDuration = Def.MeleeHitReactionDuration + 0.1f;
		break;
	}
	case EAVImpactType::Explosion:
	{
		const FAVExplosionReactionConfig& Config = Def.Explosion;
		const FVector ToOwner = OwnerLocation - FVector(Event.Location);
		const float Distance = ToOwner.Size();

		float Falloff = 1.f;
		if (Event.Radius > UE_KINDA_SMALL_NUMBER)
		{
			const float Alpha = FMath::Clamp(Distance / Event.Radius, 0.f, 1.f);
			const FRichCurve* Curve = Config.FalloffByDistance.GetRichCurveConst();
			Falloff = (Curve && Curve->GetNumKeys() > 0) ? FMath::Clamp(Curve->Eval(Alpha, 1.f - Alpha), 0.f, 4.f) : (1.f - Alpha);
		}

		Params.PushDirection = Horizontal(ToOwner, Dir.IsNearlyZero() ? -OwnerForward : Dir);
		const FVector LaunchDir = (Params.PushDirection + FVector::UpVector * Config.UpwardBias).GetSafeNormal();
		Params.Magnitude = Event.Impulse * Falloff;
		// El impulso del hueso es solo un extra (la velocidad de lanzamiento hace el trabajo).
		Params.BoneImpulse = LaunchDir * FMath::Min(Params.Magnitude, Config.StumbleImpulseThreshold);
		const float Speed = Params.Magnitude / FMath::Max(1.f, Def.AssumedBodyMassKg);
		Params.LaunchVelocity = LaunchDir * FMath::Min(Speed, Config.MaxLaunchSpeed);
		Params.HitReactionDuration = 0.4f;
		Params.ChainWeakenMultiplier = 0.5f;
		Params.ChainWeakenDuration = 0.5f;
		if (Event.HitBone.IsNone())
		{
			Params.Zone = EAVBodyZone::Chest;
		}
		break;
	}
	case EAVImpactType::VehicleHit:
	{
		const FAVVehicleHitReactionConfig& Config = Def.VehicleHit;
		const float Kmh = Event.RelativeSpeed * CmPerSecToKmh;
		Params.Magnitude = Kmh;
		Params.PushDirection = Horizontal(Dir, OwnerLocation - FVector(Event.Location));
		Params.BoneImpulse = Params.PushDirection * (Config.BoneImpulsePerKmh * Kmh);
		Params.HitReactionDuration = 0.4f;
		Params.ChainWeakenMultiplier = 0.3f;
		Params.ChainWeakenDuration = 0.6f;

		// Velocidad heredada determinista (no depende del azar): cada maquina obtiene la misma.
		if (Kmh >= Config.LaunchSpeedKmh)
		{
			const float Speed = FMath::Min(Event.RelativeSpeed * Config.LaunchImpulseScale, Config.MaxLaunchSpeed);
			Params.LaunchVelocity = RaiseDirection(Params.PushDirection, Config.LaunchUpAngleDeg) * Speed;
		}
		else if (Kmh >= Config.FallSpeedKmh)
		{
			const float Speed = FMath::Min(Event.RelativeSpeed * Config.FallVelocityScale, Config.MaxLaunchSpeed);
			Params.LaunchVelocity = RaiseDirection(Params.PushDirection, Config.FallUpAngleDeg) * Speed;
		}
		if (Event.HitBone.IsNone())
		{
			Params.Zone = EAVBodyZone::Pelvis;
		}
		break;
	}
	case EAVImpactType::Fall:
	case EAVImpactType::Collision:
	{
		Params.Magnitude = Event.RelativeSpeed;
		Params.BoneImpulse = Dir * Event.Impulse;
		Params.HitReactionDuration = 0.35f;
		Params.ChainWeakenMultiplier = 0.4f;
		Params.ChainWeakenDuration = 0.5f;
		if (Event.Type == EAVImpactType::Collision && Event.RelativeSpeed >= Def.FallLandingRagdollSpeed)
		{
			// Choque contra algo en movimiento: hereda parte de la velocidad.
			Params.LaunchVelocity = Dir * (Event.RelativeSpeed * Def.VehicleHit.FallVelocityScale);
		}
		break;
	}
	case EAVImpactType::Fire:
	{
		Params.Magnitude = Event.Damage;
		Params.BoneImpulse = Dir * Event.Impulse;
		Params.HitReactionDuration = 0.3f;
		break;
	}
	default:
		break;
	}

	if (Params.BoneImpulse.ContainsNaN())
	{
		Params.BoneImpulse = FVector::ZeroVector;
	}
	if (Params.LaunchVelocity.ContainsNaN())
	{
		Params.LaunchVelocity = FVector::ZeroVector;
	}
	return Params;
}

EAVImpactReactionResult UAVImpactReactionComponent::DecideResult(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult,
	const FReactionParams& Params, const UAVImpactReactionDefinition& Def)
{
	EAVImpactReactionResult Result = EAVImpactReactionResult::None;

	switch (Event.Type)
	{
	case EAVImpactType::Bullet:
	{
		const FAVBulletReactionConfig& Config = Def.GetBulletConfig(Event.Caliber);
		const float ChanceScale = Def.GetZoneReactionChanceMultiplier(Params.Zone);
		Result = EAVImpactReactionResult::Flinch;
		if (FMath::FRand() < Config.FallChance * ChanceScale)
		{
			Result = EAVImpactReactionResult::Fall;
		}
		else if (FMath::FRand() < Config.StumbleChance * ChanceScale)
		{
			Result = EAVImpactReactionResult::Stumble;
		}

		// Rafagas: el impulso acumulado (con decaimiento) termina tirando al personaje.
		if (Def.BulletStaggerFallThreshold > 0.f)
		{
			const double Now = GetWorldTime();
			const float Elapsed = static_cast<float>(FMath::Max(0.0, Now - LastStaggerUpdateTime));
			LastStaggerUpdateTime = Now;
			BulletStaggerAccumulator = FMath::Max(0.f, BulletStaggerAccumulator - Def.BulletStaggerDecayPerSecond * Elapsed);
			BulletStaggerAccumulator += Params.Magnitude;

			if (BulletStaggerAccumulator >= Def.BulletStaggerFallThreshold)
			{
				Result = EAVImpactReactionResult::Fall;
			}
			else if (BulletStaggerAccumulator >= Def.BulletStaggerFallThreshold * Def.BulletStaggerStumbleFraction
				&& Result == EAVImpactReactionResult::Flinch)
			{
				Result = EAVImpactReactionResult::Stumble;
			}
			if (Result == EAVImpactReactionResult::Fall)
			{
				BulletStaggerAccumulator = 0.f;
			}
		}
		break;
	}
	case EAVImpactType::Melee:
		if (Def.MeleeFallImpulse > 0.f && Params.Magnitude >= Def.MeleeFallImpulse)
		{
			Result = EAVImpactReactionResult::Fall;
		}
		else if (Params.Magnitude >= Def.MeleeStumbleImpulse)
		{
			Result = EAVImpactReactionResult::Stumble;
		}
		else
		{
			Result = EAVImpactReactionResult::Flinch;
		}
		break;

	case EAVImpactType::Explosion:
		if (Params.Magnitude >= Def.Explosion.RagdollImpulseThreshold)
		{
			Result = EAVImpactReactionResult::Launched;
		}
		else if (Params.Magnitude >= Def.Explosion.StumbleImpulseThreshold)
		{
			Result = EAVImpactReactionResult::Stumble;
		}
		else if (Params.Magnitude > UE_KINDA_SMALL_NUMBER)
		{
			Result = EAVImpactReactionResult::Flinch;
		}
		break;

	case EAVImpactType::VehicleHit:
		if (Params.Magnitude >= Def.VehicleHit.LaunchSpeedKmh)
		{
			Result = EAVImpactReactionResult::Launched;
		}
		else if (Params.Magnitude >= Def.VehicleHit.FallSpeedKmh)
		{
			Result = EAVImpactReactionResult::Fall;
		}
		else if (Params.Magnitude >= Def.VehicleHit.StumbleSpeedKmh)
		{
			Result = EAVImpactReactionResult::Stumble;
		}
		else
		{
			Result = EAVImpactReactionResult::Flinch;
		}
		break;

	case EAVImpactType::Fall:
	case EAVImpactType::Collision:
		if (Params.Magnitude >= Def.FallLandingRagdollSpeed)
		{
			Result = EAVImpactReactionResult::Fall;
		}
		else if (Params.Magnitude >= Def.FallLandingStumbleSpeed)
		{
			Result = EAVImpactReactionResult::Stumble;
		}
		break;

	case EAVImpactType::Fire:
		Result = Event.Damage > 0.f ? EAVImpactReactionResult::Flinch : EAVImpactReactionResult::None;
		break;

	default:
		break;
	}

	const bool bKilled = DamageResult.bKilledOrDestroyed || IsOwnerDead();

	// Knockout por danio de un solo golpe (umbral en UAVHealthComponent). Launched tiene prioridad.
	if (!bKilled && Result != EAVImpactReactionResult::Launched)
	{
		if (const UAVHealthComponent* Health = CachedHealth.Get())
		{
			if (Health->KnockoutImpactTypes.Contains(Event.Type) && Health->IsKnockoutDamage(DamageResult.AppliedDamage))
			{
				Result = EAVImpactReactionResult::Knockout;
			}
		}
	}

	// Muerto o ya en ragdoll completo: todo lo leve pasa a impulso sobre el ragdoll.
	bool bAlreadyFullRagdoll = false;
	if (const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner()))
	{
		bAlreadyFullRagdoll = AVImpactReactionPrivate::IsFullRagdollState(Ragdoll->GetRagdollState());
	}
	if (bKilled || bAlreadyFullRagdoll)
	{
		if (Result == EAVImpactReactionResult::Flinch || Result == EAVImpactReactionResult::Stumble
			|| (bKilled && Result == EAVImpactReactionResult::Knockout))
		{
			Result = EAVImpactReactionResult::Fall;
		}
		else if (bKilled && Result == EAVImpactReactionResult::None && DamageResult.AppliedDamage > 0.f)
		{
			Result = EAVImpactReactionResult::Fall;
		}
	}
	return Result;
}

void UAVImpactReactionComponent::ApplyAuthorityState(EAVImpactReactionResult Result, const FReactionParams& Params, bool bKilled,
	const UAVImpactReactionDefinition& Def)
{
	// Muerto: UAVHealthComponent ya pidio Dead; aca no se cambia el estado.
	if (bKilled)
	{
		return;
	}

	IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner());
	if (!Ragdoll)
	{
		return;
	}

	const EAVRagdollState State = Ragdoll->GetRagdollState();
	if (State == EAVRagdollState::Dead)
	{
		return;
	}

	switch (Result)
	{
	case EAVImpactReactionResult::Fall:
		if (!Params.LaunchVelocity.IsNearlyZero())
		{
			Ragdoll->StartFullRagdoll(Params.LaunchVelocity);
		}
		else if (!AVImpactReactionPrivate::IsFullRagdollState(State))
		{
			Ragdoll->RequestRagdollState(EAVRagdollState::Falling, Def.FallStateDuration);
		}
		break;

	case EAVImpactReactionResult::Launched:
		Ragdoll->StartFullRagdoll(Params.LaunchVelocity);
		break;

	case EAVImpactReactionResult::Knockout:
		if (State != EAVRagdollState::Unconscious)
		{
			Ragdoll->RequestRagdollState(EAVRagdollState::Unconscious, Def.KnockoutStateDuration);
		}
		break;

	default:
		// Flinch / Stumble: cosmetico local (el empuje de capsula se hace en la simulacion local).
		break;
	}
}

// ------------------------------------------------------------------------------------------------
// Simulacion local

void UAVImpactReactionComponent::SimulateReactionLocal(const FAVImpactEvent& Event, EAVImpactReactionResult Result)
{
	const UAVImpactReactionDefinition* Def = GetEffectiveDefinition();
	if (!Def || !GetOwner())
	{
		return;
	}

	LastResult = Result;
	const FReactionParams Params = ComputeParams(Event, *Def);
	const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();
	const float CosmeticDistance = Settings ? Settings->MaxCosmeticReactionDistance : 5000.f;

	switch (Result)
	{
	case EAVImpactReactionResult::Flinch:
		if (ShouldSimulateCosmetics(CosmeticDistance))
		{
			PlayFlinch(Params);
		}
		break;

	case EAVImpactReactionResult::Stumble:
		PlayStumble(Event, Params, *Def, ShouldSimulateCosmetics(CosmeticDistance));
		break;

	case EAVImpactReactionResult::Fall:
	case EAVImpactReactionResult::Launched:
	case EAVImpactReactionResult::Knockout:
		// Tambien en servidor: la pelvis simulada arrastra la capsula (P05).
		QueueFullRagdollImpulse(Result, Params);
		break;

	default:
		break;
	}

	OnImpactReaction.Broadcast(Event, Result);
}

void UAVImpactReactionComponent::PlayFlinch(const FReactionParams& Params)
{
	if (!CachedRagdoll.IsValid())
	{
		CacheComponents();
	}

	UAVActiveRagdollComponent* Ragdoll = CachedRagdoll.Get();
	if (!Ragdoll)
	{
		return;
	}

	if (AVImpactReactionPrivate::IsFullRagdollState(Ragdoll->GetRagdollState()))
	{
		// Ya en ragdoll completo: impulso directo.
		Ragdoll->ApplyRagdollImpulse(Params.Bone, Params.BoneImpulse, false);
		return;
	}

	Ragdoll->PlayHitReaction(Params.Bone, Params.BoneImpulse, Params.HitReactionDuration);
	if (Params.ChainWeakenMultiplier < 1.f && Params.ChainWeakenDuration > 0.f)
	{
		Ragdoll->SetChainStrengthMultiplier(UAVImpactLibrary::GetBodyChainForZone(Params.Zone),
			Params.ChainWeakenMultiplier, Params.ChainWeakenDuration);
	}
}

void UAVImpactReactionComponent::PlayStumble(const FAVImpactEvent& Event, const FReactionParams& Params,
	const UAVImpactReactionDefinition& Def, bool bCosmetic)
{
	AActor* Owner = GetOwner();
	ACharacter* Character = Cast<ACharacter>(Owner);
	const ENetRole Role = GetOwnerRole();
	const bool bMovementOwner = Role == ROLE_Authority || Role == ROLE_AutonomousProxy;

	// Empuje de capsula: servidor y cliente duenio aplican lo mismo (el CMC corrige diferencias).
	if (Character && bMovementOwner && Def.StumblePushSpeed > 0.f)
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->AddImpulse(Params.PushDirection * Def.StumblePushSpeed, true);
		}
	}

	if (!CachedRagdoll.IsValid())
	{
		CacheComponents();
	}

	if (bCosmetic)
	{
		if (UAVActiveRagdollComponent* Ragdoll = CachedRagdoll.Get())
		{
			if (!AVImpactReactionPrivate::IsFullRagdollState(Ragdoll->GetRagdollState()))
			{
				Ragdoll->PlayHitReaction(Params.Bone, Params.BoneImpulse * Def.StumbleImpulseScale, Def.StumbleDuration);
				Ragdoll->SetChainStrengthMultiplier(EAVBodyChain::Legs, Def.StumbleLegStrength, Def.StumbleDuration);
				const EAVBodyChain HitChain = UAVImpactLibrary::GetBodyChainForZone(Params.Zone);
				if (HitChain != EAVBodyChain::Legs && Params.ChainWeakenMultiplier < 1.f)
				{
					Ragdoll->SetChainStrengthMultiplier(HitChain, Params.ChainWeakenMultiplier, Def.StumbleDuration);
				}
			}
		}
	}

	// Montaje: siempre en servidor/duenio (posible root motion); en proxies solo cerca.
	const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();
	const float MontageDistance = Settings ? Settings->MaxStumbleMontageDistance : 3000.f;
	const bool bPlayMontage = bMovementOwner || (bCosmetic && ShouldSimulateCosmetics(MontageDistance));
	if (!bPlayMontage || !Owner)
	{
		return;
	}

	const FVector LocalPush = Owner->GetActorTransform().InverseTransformVectorNoScale(Params.PushDirection);
	UAnimMontage* Montage = Def.GetStumbleMontageForLocalDirection(LocalPush).Get();
	if (!Montage)
	{
		return;   // sin montaje (o aun cargando): queda el tropiezo fisico
	}

	if (USkeletalMeshComponent* Mesh = GetOwnerMesh())
	{
		if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
		{
			if (!AnimInstance->Montage_IsPlaying(Montage))
			{
				AnimInstance->Montage_Play(Montage, 1.f);
			}
		}
	}
}

void UAVImpactReactionComponent::QueueFullRagdollImpulse(EAVImpactReactionResult Result, const FReactionParams& Params)
{
	const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();

	FPendingImpulse Pending;
	Pending.Bone = Params.Bone;
	Pending.Impulse = Params.BoneImpulse;
	// Si el cuerpo esta muerto P05 no hereda velocidad: la aplicamos nosotros al activarse.
	Pending.DeadLaunchVelocity = (Result == EAVImpactReactionResult::Launched || Result == EAVImpactReactionResult::Fall)
		? Params.LaunchVelocity : FVector::ZeroVector;
	Pending.ExpireTime = GetWorldTime() + (Settings ? Settings->PendingImpulseTimeout : 0.6f);
	PendingImpulse = Pending;

	// El estado de P05 puede llegar despues que el evento (red): reintentar unos ticks.
	if (TryApplyPendingImpulse())
	{
		PendingImpulse.Reset();
		return;
	}
	SetComponentTickInterval(Settings ? Settings->PendingImpulseTickInterval : 0.03f);
	SetComponentTickEnabled(true);
}

bool UAVImpactReactionComponent::TryApplyPendingImpulse()
{
	if (!PendingImpulse.IsSet())
	{
		return true;
	}

	IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner());
	if (!Ragdoll)
	{
		return true;   // nada que hacer
	}

	const EAVRagdollState State = Ragdoll->GetRagdollState();
	if (!AVImpactReactionPrivate::IsFullRagdollState(State) || !Ragdoll->IsRagdollActive())
	{
		return false;
	}

	const FPendingImpulse& Pending = PendingImpulse.GetValue();
	if (!Pending.Impulse.IsNearlyZero())
	{
		Ragdoll->ApplyRagdollImpulse(Pending.Bone, Pending.Impulse, false);
	}

	if (State == EAVRagdollState::Dead && !Pending.DeadLaunchVelocity.IsNearlyZero())
	{
		if (USkeletalMeshComponent* Mesh = GetOwnerMesh())
		{
			const UAVImpactReactionDefinition* Def = GetEffectiveDefinition();
			const FName RootBone = Def ? Def->DefaultImpulseBone : FName(TEXT("pelvis"));
			if (Mesh->GetBoneIndex(RootBone) != INDEX_NONE)
			{
				Mesh->AddImpulseToAllBodiesBelow(Pending.DeadLaunchVelocity, RootBone, true, true);
			}
		}
	}
	return true;
}

// ------------------------------------------------------------------------------------------------
// Utilidades

bool UAVImpactReactionComponent::ShouldSimulateCosmetics(float MaxDistance) const
{
	const UWorld* World = GetWorld();
	const AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return false;
	}

	if (World->GetNetMode() == NM_DedicatedServer)
	{
		const UAVImpactReactionSettings* Settings = UAVImpactReactionSettings::Get();
		return Settings && Settings->bSimulateCosmeticsOnDedicatedServer;
	}

	if (MaxDistance <= 0.f)
	{
		return true;
	}

	const APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->IsLocalController())
	{
		return true;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
	return FVector::DistSquared(ViewLocation, Owner->GetActorLocation()) <= FMath::Square(MaxDistance);
}

bool UAVImpactReactionComponent::IsOwnerDead() const
{
	if (const UAVHealthComponent* Health = CachedHealth.Get())
	{
		return Health->IsDead();
	}
	if (const IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(GetOwner()))
	{
		return Ragdoll->GetRagdollState() == EAVRagdollState::Dead;
	}
	return false;
}

bool UAVImpactReactionComponent::IsFullRagdollResult(EAVImpactReactionResult Result) const
{
	return Result == EAVImpactReactionResult::Fall || Result == EAVImpactReactionResult::Launched
		|| Result == EAVImpactReactionResult::Knockout;
}

bool UAVImpactReactionComponent::ConsumeReactionBudget(const UAVImpactReactionDefinition& Def)
{
	if (Def.MaxReactionsPerSecond <= 0.f)
	{
		return true;   // sin limite
	}

	const double Now = GetWorldTime();
	if (Now - ReactionWindowStart >= 1.0)
	{
		ReactionWindowStart = Now;
		ReactionsInWindow = 0;
	}

	const int32 MaxInWindow = FMath::Max(1, FMath::CeilToInt(Def.MaxReactionsPerSecond));
	if (ReactionsInWindow >= MaxInWindow)
	{
		return false;
	}
	++ReactionsInWindow;
	return true;
}

void UAVImpactReactionComponent::CacheComponents()
{
	if (AActor* Owner = GetOwner())
	{
		CachedRagdoll = Owner->FindComponentByClass<UAVActiveRagdollComponent>();
		CachedHealth = Owner->FindComponentByClass<UAVHealthComponent>();
	}
}

void UAVImpactReactionComponent::RequestMontageLoad(const UAVImpactReactionDefinition& Def)
{
	TArray<FSoftObjectPath> Paths;
	for (const TSoftObjectPtr<UAnimMontage>* Montage : { &Def.StumbleForward, &Def.StumbleBackward, &Def.StumbleLeft, &Def.StumbleRight })
	{
		if (!Montage->IsNull() && !Montage->Get())
		{
			Paths.AddUnique(Montage->ToSoftObjectPath());
		}
	}

	if (Paths.Num() == 0)
	{
		return;
	}
	if (!UAssetManager::IsInitialized())
	{
		UE_LOG(LogAVImpactReaction, Warning, TEXT("%s: AssetManager no inicializado; montajes de tropiezo sin cargar."), *GetNameSafe(GetOwner()));
		return;
	}

	// Carga asincrona: hasta que termine, el tropiezo es solo fisico.
	FStreamableAsyncLoadParams LoadParams;
	LoadParams.TargetsToStream = MoveTemp(Paths);
	MontageLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(LoadParams), TEXT("AVImpactReactionMontages"));
}

USkeletalMeshComponent* UAVImpactReactionComponent::GetOwnerMesh() const
{
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		return Character->GetMesh();
	}
	if (const UAVActiveRagdollComponent* Ragdoll = CachedRagdoll.Get())
	{
		return Ragdoll->GetMesh();
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

double UAVImpactReactionComponent::GetWorldTime() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}
