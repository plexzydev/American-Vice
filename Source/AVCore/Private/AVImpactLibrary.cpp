// American Vice - utilidades de impacto. Propiedad: arquitecto.

#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVDamageable.h"
#include "Interfaces/AVImpactReceiver.h"
#include "Interfaces/AVRagdollInterface.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"

namespace AVImpactLibraryPrivate
{
	/** Junta el actor y sus componentes que implementan la interfaz pedida. */
	static void GatherImplementers(AActor* Target, TSubclassOf<UInterface> InterfaceClass, TArray<UObject*>& Out)
	{
		if (Target->GetClass()->ImplementsInterface(InterfaceClass))
		{
			Out.Add(Target);
		}
		for (UActorComponent* Component : Target->GetComponentsByInterface(InterfaceClass))
		{
			if (Component)
			{
				Out.Add(Component);
			}
		}
	}
}

FAVDamageResult UAVImpactLibrary::ApplyImpactToActor(AActor* Target, const FAVImpactEvent& Event)
{
	FAVDamageResult Total;
	if (!IsValid(Target) || !Event.IsValid() || !Target->HasAuthority())
	{
		return Total;
	}

	FAVImpactEvent FinalEvent = Event;
	if (FinalEvent.ServerTime <= 0.f)
	{
		if (const UWorld* World = Target->GetWorld())
		{
			const AGameStateBase* GameState = World->GetGameState();
			FinalEvent.ServerTime = GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : World->GetTimeSeconds();
		}
	}

	TArray<UObject*> Damageables;
	AVImpactLibraryPrivate::GatherImplementers(Target, UAVDamageable::StaticClass(), Damageables);
	for (UObject* Obj : Damageables)
	{
		if (IAVDamageable* Damageable = Cast<IAVDamageable>(Obj))
		{
			if (Damageable->CanReceiveDamage())
			{
				Total.Accumulate(Damageable->ApplyImpact(FinalEvent));
			}
		}
	}

	TArray<UObject*> Receivers;
	AVImpactLibraryPrivate::GatherImplementers(Target, UAVImpactReceiver::StaticClass(), Receivers);
	for (UObject* Obj : Receivers)
	{
		if (IAVImpactReceiver* Receiver = Cast<IAVImpactReceiver>(Obj))
		{
			if (Receiver->CanReactToImpact(FinalEvent))
			{
				Receiver->ReceiveImpact(FinalEvent, Total);
				Total.bHandled = true;
			}
		}
	}

	UE_LOG(LogAVCore, Verbose, TEXT("ApplyImpactToActor %s type=%d dmg=%.1f handled=%d"),
		*GetNameSafe(Target), static_cast<int32>(FinalEvent.Type), Total.AppliedDamage, Total.bHandled ? 1 : 0);
	return Total;
}

FAVImpactEvent UAVImpactLibrary::MakeImpactFromHit(EAVImpactType Type, const FHitResult& Hit, const FVector& Direction,
	float Damage, float Impulse, AActor* Instigator, AActor* Causer, EAVCaliber Caliber)
{
	FAVImpactEvent Event;
	Event.Type = Type;
	Event.Caliber = Caliber;
	Event.Damage = Damage;
	Event.Impulse = Impulse;
	Event.Location = Hit.ImpactPoint;
	Event.Direction = Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	Event.HitBone = Hit.BoneName;
	Event.BodyZone = GetDefaultBodyZoneForBone(Hit.BoneName);
	Event.Instigator = Instigator;
	Event.Causer = Causer;
	return Event;
}

EAVBodyZone UAVImpactLibrary::GetDefaultBodyZoneForBone(FName BoneName)
{
	if (BoneName.IsNone())
	{
		return EAVBodyZone::None;
	}

	// Heuristica por nombre para el esqueleto SK_Mannequin (UE5).
	const FString Bone = BoneName.ToString().ToLower();
	const bool bLeft = Bone.EndsWith(TEXT("_l"));

	if (Bone.StartsWith(TEXT("head")))
	{
		return EAVBodyZone::Head;
	}
	if (Bone.StartsWith(TEXT("neck")))
	{
		return EAVBodyZone::Neck;
	}
	if (Bone.StartsWith(TEXT("hand")) || Bone.Contains(TEXT("thumb")) || Bone.Contains(TEXT("index")) || Bone.Contains(TEXT("middle"))
		|| Bone.Contains(TEXT("ring")) || Bone.Contains(TEXT("pinky")))
	{
		return bLeft ? EAVBodyZone::LeftHand : EAVBodyZone::RightHand;
	}
	if (Bone.StartsWith(TEXT("clavicle")) || Bone.StartsWith(TEXT("upperarm")) || Bone.StartsWith(TEXT("lowerarm")))
	{
		return bLeft ? EAVBodyZone::LeftArm : EAVBodyZone::RightArm;
	}
	if (Bone.StartsWith(TEXT("foot")) || Bone.StartsWith(TEXT("ball")))
	{
		return bLeft ? EAVBodyZone::LeftFoot : EAVBodyZone::RightFoot;
	}
	if (Bone.StartsWith(TEXT("thigh")) || Bone.StartsWith(TEXT("calf")))
	{
		return bLeft ? EAVBodyZone::LeftLeg : EAVBodyZone::RightLeg;
	}
	if (Bone.StartsWith(TEXT("pelvis")) || Bone.StartsWith(TEXT("root")))
	{
		return EAVBodyZone::Pelvis;
	}
	if (Bone == TEXT("spine_01") || Bone == TEXT("spine_02"))
	{
		return EAVBodyZone::Abdomen;
	}
	if (Bone.StartsWith(TEXT("spine")))
	{
		return EAVBodyZone::Chest;
	}
	return EAVBodyZone::Chest;
}

EAVBodyChain UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone Zone)
{
	switch (Zone)
	{
	case EAVBodyZone::Head:
	case EAVBodyZone::Neck:
		return EAVBodyChain::Head;
	case EAVBodyZone::LeftArm:
	case EAVBodyZone::RightArm:
	case EAVBodyZone::LeftHand:
	case EAVBodyZone::RightHand:
		return EAVBodyChain::Arms;
	case EAVBodyZone::LeftLeg:
	case EAVBodyZone::RightLeg:
	case EAVBodyZone::LeftFoot:
	case EAVBodyZone::RightFoot:
		return EAVBodyChain::Legs;
	default:
		return EAVBodyChain::Torso;
	}
}

EAVVehicleZone UAVImpactLibrary::GetVehicleZoneFromLocalDirection(const FVector& LocalDirection, float RoofDotThreshold)
{
	const FVector Dir = LocalDirection.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return EAVVehicleZone::Front;
	}
	if (Dir.Z >= RoofDotThreshold)
	{
		return EAVVehicleZone::Roof;
	}
	if (FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y))
	{
		return Dir.X >= 0.f ? EAVVehicleZone::Front : EAVVehicleZone::Rear;
	}
	return Dir.Y >= 0.f ? EAVVehicleZone::Right : EAVVehicleZone::Left;
}

IAVRagdollInterface* UAVImpactLibrary::FindRagdoll(const AActor* Actor)
{
	if (!Actor)
	{
		return nullptr;
	}
	if (IAVRagdollInterface* Direct = Cast<IAVRagdollInterface>(const_cast<AActor*>(Actor)))
	{
		return Direct;
	}
	return Cast<IAVRagdollInterface>(Actor->FindComponentByInterface(UAVRagdollInterface::StaticClass()));
}

IAVVehicleOccupantInterface* UAVImpactLibrary::FindVehicleOccupant(const AActor* Actor)
{
	if (!Actor)
	{
		return nullptr;
	}
	if (IAVVehicleOccupantInterface* Direct = Cast<IAVVehicleOccupantInterface>(const_cast<AActor*>(Actor)))
	{
		return Direct;
	}
	return Cast<IAVVehicleOccupantInterface>(Actor->FindComponentByInterface(UAVVehicleOccupantInterface::StaticClass()));
}

IAVVehicleInterface* UAVImpactLibrary::FindVehicle(AActor* Actor)
{
	return Cast<IAVVehicleInterface>(Actor);
}
