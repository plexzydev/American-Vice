// American Vice - presupuesto local de cosmeticos del danio de vehiculos (P08).

#include "VehicleDamage/AVVehicleDamageSubsystem.h"
#include "VehicleDamage/AVDetachedPartActor.h"
#include "VehicleDamage/AVVehicleDamageSettings.h"
#include "Engine/World.h"

void UAVVehicleDamageSubsystem::Deinitialize()
{
	ActiveParts.Reset();
	ActiveFXSlots = 0;
	Super::Deinitialize();
}

void UAVVehicleDamageSubsystem::RegisterDetachedPart(AAVDetachedPartActor* Part)
{
	if (!IsValid(Part))
	{
		return;
	}

	ActiveParts.RemoveAll([](const TWeakObjectPtr<AAVDetachedPartActor>& Ptr) { return !Ptr.IsValid(); });
	ActiveParts.AddUnique(Part);

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const int32 MaxParts = Settings ? FMath::Max(0, Settings->MaxDetachedParts) : 12;

	// Se sacan del array ANTES de destruir (Destroy -> EndPlay -> Unregister).
	while (ActiveParts.Num() > MaxParts)
	{
		AAVDetachedPartActor* Oldest = ActiveParts[0].Get();
		ActiveParts.RemoveAt(0);
		if (IsValid(Oldest))
		{
			Oldest->Destroy();
		}
	}
}

void UAVVehicleDamageSubsystem::UnregisterDetachedPart(AAVDetachedPartActor* Part)
{
	ActiveParts.RemoveAll([Part](const TWeakObjectPtr<AAVDetachedPartActor>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Part;
	});
}

int32 UAVVehicleDamageSubsystem::GetActiveDetachedPartCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AAVDetachedPartActor>& Ptr : ActiveParts)
	{
		Count += Ptr.IsValid() ? 1 : 0;
	}
	return Count;
}

void UAVVehicleDamageSubsystem::ClearAllDetachedParts()
{
	TArray<TWeakObjectPtr<AAVDetachedPartActor>> Parts = MoveTemp(ActiveParts);
	ActiveParts.Reset();
	for (const TWeakObjectPtr<AAVDetachedPartActor>& Ptr : Parts)
	{
		if (AAVDetachedPartActor* Part = Ptr.Get())
		{
			Part->Destroy();
		}
	}
}

bool UAVVehicleDamageSubsystem::TryAcquireFXSlot()
{
	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const int32 MaxFX = Settings ? FMath::Max(0, Settings->MaxActiveVehicleFX) : 16;
	if (ActiveFXSlots >= MaxFX)
	{
		return false;
	}
	++ActiveFXSlots;
	return true;
}

void UAVVehicleDamageSubsystem::ReleaseFXSlot()
{
	ActiveFXSlots = FMath::Max(0, ActiveFXSlots - 1);
}

UAVVehicleDamageSubsystem* UAVVehicleDamageSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UAVVehicleDamageSubsystem>() : nullptr;
}
