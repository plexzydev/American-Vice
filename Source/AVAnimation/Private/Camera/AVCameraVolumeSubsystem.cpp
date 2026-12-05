// American Vice - registro de volumenes de contexto de camara (P11).

#include "Camera/AVCameraVolumeSubsystem.h"
#include "Camera/AVCameraContextVolume.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

UAVCameraVolumeSubsystem* UAVCameraVolumeSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = (WorldContext && GEngine) ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UAVCameraVolumeSubsystem>() : nullptr;
}

void UAVCameraVolumeSubsystem::RegisterVolume(AAVCameraContextVolume* Volume)
{
	if (!Volume)
	{
		return;
	}
	// Limpia entradas muertas de paso (lista chica).
	Volumes.RemoveAllSwap([](const TWeakObjectPtr<AAVCameraContextVolume>& Entry) { return !Entry.IsValid(); });
	Volumes.AddUnique(TWeakObjectPtr<AAVCameraContextVolume>(Volume));
}

void UAVCameraVolumeSubsystem::UnregisterVolume(AAVCameraContextVolume* Volume)
{
	Volumes.RemoveAllSwap([Volume](const TWeakObjectPtr<AAVCameraContextVolume>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Volume;
	});
}

bool UAVCameraVolumeSubsystem::FindContextAt(const FVector& Point, EAVCameraContext& OutContext) const
{
	const AAVCameraContextVolume* Best = nullptr;
	for (const TWeakObjectPtr<AAVCameraContextVolume>& Entry : Volumes)
	{
		const AAVCameraContextVolume* Volume = Entry.Get();
		if (!Volume || !Volume->bVolumeEnabled)
		{
			continue;
		}
		if (Best && Volume->Priority <= Best->Priority)
		{
			continue;
		}
		if (Volume->EncompassesPoint(Point, 0.f, nullptr))
		{
			Best = Volume;
		}
	}
	if (Best)
	{
		OutContext = Best->Context;
		return true;
	}
	return false;
}
