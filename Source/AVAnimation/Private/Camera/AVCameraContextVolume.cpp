// American Vice - volumen de contexto de camara (P11).

#include "Camera/AVCameraContextVolume.h"
#include "Camera/AVCameraVolumeSubsystem.h"
#include "Components/BrushComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"

AAVCameraContextVolume::AAVCameraContextVolume(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	if (UBrushComponent* BrushComp = GetBrushComponent())
	{
		// Sin colision (no bloquea la sonda de camara), pero con estado fisico para EncompassesPoint (igual que PostProcessVolume).
		BrushComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		BrushComp->bAlwaysCreatePhysicsState = true;
	}
	SetCanBeDamaged(false);
	bReplicates = false;
}

void AAVCameraContextVolume::BeginPlay()
{
	Super::BeginPlay();
	if (UAVCameraVolumeSubsystem* Subsystem = UAVCameraVolumeSubsystem::Get(this))
	{
		Subsystem->RegisterVolume(this);
	}
}

void AAVCameraContextVolume::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UAVCameraVolumeSubsystem* Subsystem = UAVCameraVolumeSubsystem::Get(this))
	{
		Subsystem->UnregisterVolume(this);
	}
	Super::EndPlay(EndPlayReason);
}
