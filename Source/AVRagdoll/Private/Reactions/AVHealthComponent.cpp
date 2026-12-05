// American Vice - P06 Salud del personaje.

#include "Reactions/AVHealthComponent.h"
#include "Reactions/AVImpactReactionComponent.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVRagdollInterface.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

namespace AVHealthPrivate
{
	static constexpr float CmPerSecToKmh = 0.036f;

	static bool IsFullRagdollState(EAVRagdollState State)
	{
		return State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious || State == EAVRagdollState::Dead;
	}
}

UAVHealthComponent::UAVHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	ZoneDamageMultiplier.Add(EAVBodyZone::Head, 4.f);
	ZoneDamageMultiplier.Add(EAVBodyZone::Neck, 2.5f);
	ZoneDamageMultiplier.Add(EAVBodyZone::Chest, 1.f);
	ZoneDamageMultiplier.Add(EAVBodyZone::Abdomen, 1.f);
	ZoneDamageMultiplier.Add(EAVBodyZone::Pelvis, 1.f);
	ZoneDamageMultiplier.Add(EAVBodyZone::LeftArm, 0.6f);
	ZoneDamageMultiplier.Add(EAVBodyZone::RightArm, 0.6f);
	ZoneDamageMultiplier.Add(EAVBodyZone::LeftHand, 0.4f);
	ZoneDamageMultiplier.Add(EAVBodyZone::RightHand, 0.4f);
	ZoneDamageMultiplier.Add(EAVBodyZone::LeftLeg, 0.7f);
	ZoneDamageMultiplier.Add(EAVBodyZone::RightLeg, 0.7f);
	ZoneDamageMultiplier.Add(EAVBodyZone::LeftFoot, 0.5f);
	ZoneDamageMultiplier.Add(EAVBodyZone::RightFoot, 0.5f);

	// Las balas matan o hieren, no desmayan.
	KnockoutImpactTypes.Add(EAVImpactType::Melee);
	KnockoutImpactTypes.Add(EAVImpactType::VehicleHit);
	KnockoutImpactTypes.Add(EAVImpactType::Explosion);
	KnockoutImpactTypes.Add(EAVImpactType::Fall);
	KnockoutImpactTypes.Add(EAVImpactType::Collision);
}

void UAVHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		MaxHealth = FMath::Max(1.f, MaxHealth);
		Health = MaxHealth;
	}
}

void UAVHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAVHealthComponent, Health);
	DOREPLIFETIME(UAVHealthComponent, MaxHealth);
	DOREPLIFETIME(UAVHealthComponent, bInvulnerable);
	DOREPLIFETIME(UAVHealthComponent, LastKiller);
}

// ------------------------------------------------------------------------------------------------
// IAVDamageable

bool UAVHealthComponent::CanReceiveDamage() const
{
	return !bInvulnerable && Health > 0.f;
}

FAVDamageResult UAVHealthComponent::ApplyImpact(const FAVImpactEvent& Event)
{
	FAVDamageResult Result;
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !Event.IsValid() || !CanReceiveDamage())
	{
		return Result;
	}

	EAVBodyZone Zone = Event.BodyZone;
	if (Zone == EAVBodyZone::None && !Event.HitBone.IsNone())
	{
		const UAVImpactReactionComponent* Reaction = Owner->FindComponentByClass<UAVImpactReactionComponent>();
		Zone = Reaction ? Reaction->ResolveBodyZone(Event.HitBone) : UAVImpactLibrary::GetDefaultBodyZoneForBone(Event.HitBone);
	}

	const float Damage = ComputeDamage(Event, Zone);
	const float OldHealth = Health;
	if (Damage > 0.f)
	{
		SetHealthInternal(Health - Damage, Event.Instigator);
	}

	Result.bHandled = true;
	Result.AppliedDamage = Damage;
	Result.RemainingHealthNormalized = GetHealthNormalized();
	Result.bKilledOrDestroyed = OldHealth > 0.f && Health <= 0.f;
	Result.BodyZone = Zone;

	// Knockout: si hay componente de reaccion lo resuelve el (para combinar con lanzamientos); si no, aca.
	if (!Result.bKilledOrDestroyed && KnockoutImpactTypes.Contains(Event.Type) && IsKnockoutDamage(Damage)
		&& !Owner->FindComponentByClass<UAVImpactReactionComponent>())
	{
		if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Owner))
		{
			if (Ragdoll->GetRagdollState() != EAVRagdollState::Unconscious)
			{
				Ragdoll->RequestRagdollState(EAVRagdollState::Unconscious);
			}
		}
	}

	UE_LOG(LogAVImpactReaction, Verbose, TEXT("%s ApplyImpact type=%d zone=%d dmg=%.1f health=%.1f/%.1f"),
		*GetNameSafe(Owner), static_cast<int32>(Event.Type), static_cast<int32>(Zone), Damage, Health, MaxHealth);
	return Result;
}

float UAVHealthComponent::ComputeDamage(const FAVImpactEvent& Event, EAVBodyZone Zone) const
{
	float Damage = FMath::IsFinite(Event.Damage) ? FMath::Clamp(Event.Damage, 0.f, MaxDamagePerEvent) : 0.f;
	const float RelativeSpeed = FMath::IsFinite(Event.RelativeSpeed) ? FMath::Max(0.f, Event.RelativeSpeed) : 0.f;

	// Fallbacks cuando el emisor no calculo danio.
	if (Damage <= 0.f)
	{
		switch (Event.Type)
		{
		case EAVImpactType::VehicleHit:
			Damage = FMath::Max(0.f, RelativeSpeed * AVHealthPrivate::CmPerSecToKmh - VehicleHitMinSpeedKmh) * VehicleHitDamagePerKmh;
			break;
		case EAVImpactType::Fall:
		case EAVImpactType::Collision:
			Damage = FMath::Max(0.f, RelativeSpeed - FallDamageMinSpeed) * FallDamagePerSpeed;
			break;
		default:
			break;
		}
	}

	if (Event.Type == EAVImpactType::Explosion && bApplyExplosionFalloff && Event.Radius > UE_KINDA_SMALL_NUMBER)
	{
		const AActor* Owner = GetOwner();
		const float Distance = Owner ? FVector::Dist(Owner->GetActorLocation(), FVector(Event.Location)) : 0.f;
		const float Fraction = FMath::Clamp(1.f - Distance / Event.Radius, ExplosionMinDamageFraction, 1.f);
		Damage *= Fraction;
	}

	if (Event.Type == EAVImpactType::Bullet || Event.Type == EAVImpactType::Melee)
	{
		Damage *= GetZoneDamageMultiplier(Zone);
	}

	if (const float* TypeMultiplier = ImpactTypeDamageMultiplier.Find(Event.Type))
	{
		Damage *= FMath::Max(0.f, *TypeMultiplier);
	}

	return FMath::Clamp(Damage, 0.f, MaxDamagePerEvent);
}

// ------------------------------------------------------------------------------------------------
// Consultas

float UAVHealthComponent::GetHealthNormalized() const
{
	return MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f;
}

bool UAVHealthComponent::IsWounded() const
{
	return !IsDead() && GetHealthNormalized() < WoundedThresholdNormalized;
}

float UAVHealthComponent::GetWoundedAmount() const
{
	if (IsDead())
	{
		return 1.f;
	}
	if (WoundedThresholdNormalized <= 0.f)
	{
		return 0.f;
	}
	const float Normalized = GetHealthNormalized();
	if (Normalized >= WoundedThresholdNormalized)
	{
		return 0.f;
	}
	return FMath::Clamp(1.f - Normalized / WoundedThresholdNormalized, 0.f, 1.f);
}

bool UAVHealthComponent::IsKnockoutDamage(float AppliedDamage) const
{
	return KnockoutDamageThreshold > 0.f && AppliedDamage >= KnockoutDamageThreshold;
}

float UAVHealthComponent::GetZoneDamageMultiplier(EAVBodyZone Zone) const
{
	const float* Found = ZoneDamageMultiplier.Find(Zone);
	return Found ? FMath::Max(0.f, *Found) : 1.f;
}

// ------------------------------------------------------------------------------------------------
// Autoridad

void UAVHealthComponent::SetHealth(float NewHealth)
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority() && FMath::IsFinite(NewHealth))
	{
		SetHealthInternal(NewHealth, nullptr);
	}
}

void UAVHealthComponent::Revive()
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		SetHealthInternal(MaxHealth, nullptr);
	}
}

void UAVHealthComponent::SetInvulnerable(bool bInInvulnerable)
{
	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority() && bInvulnerable != bInInvulnerable)
	{
		bInvulnerable = bInInvulnerable;
		UE_LOG(LogAVImpactReaction, Log, TEXT("%s invulnerable=%d"), *GetNameSafe(Owner), bInvulnerable ? 1 : 0);
	}
}

void UAVHealthComponent::SetHealthInternal(float NewHealth, AActor* Killer)
{
	const float Clamped = FMath::Clamp(NewHealth, 0.f, MaxHealth);
	if (FMath::IsNearlyEqual(Clamped, Health))
	{
		return;
	}

	const float OldHealth = Health;
	Health = Clamped;
	OnHealthChanged.Broadcast(Health, Health - OldHealth);

	if (OldHealth > 0.f && Health <= 0.f)
	{
		LastKiller = Killer;
		HandleDeath(Killer);
	}
	else if (OldHealth <= 0.f && Health > 0.f)
	{
		LastKiller = nullptr;
		HandleRevive();
	}
}

void UAVHealthComponent::HandleDeath(AActor* Killer)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	UE_LOG(LogAVImpactReaction, Log, TEXT("%s murio (killer=%s)"), *GetNameSafe(Owner), *GetNameSafe(Killer));

	if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Owner))
	{
		Ragdoll->RequestRagdollState(EAVRagdollState::Dead);
	}

	// La muerte se ve rapido en todos los clientes.
	Owner->ForceNetUpdate();
	OnDeath.Broadcast(Killer);
}

void UAVHealthComponent::HandleRevive()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	UE_LOG(LogAVImpactReaction, Log, TEXT("%s revivio"), *GetNameSafe(Owner));

	// Desde ragdoll: levantarse (P05 -> P07).
	if (IAVRagdollInterface* Ragdoll = UAVImpactLibrary::FindRagdoll(Owner))
	{
		if (AVHealthPrivate::IsFullRagdollState(Ragdoll->GetRagdollState()))
		{
			Ragdoll->RequestRecovery();
		}
	}
	Owner->ForceNetUpdate();
}

// ------------------------------------------------------------------------------------------------
// Red

void UAVHealthComponent::OnRep_Health(float OldHealth)
{
	OnHealthChanged.Broadcast(Health, Health - OldHealth);
	if (OldHealth > 0.f && Health <= 0.f)
	{
		OnDeath.Broadcast(LastKiller);
	}
}
