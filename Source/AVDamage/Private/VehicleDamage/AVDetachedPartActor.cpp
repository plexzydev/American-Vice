// American Vice - parte de vehiculo suelta (P08). Local, no replicada.

#include "VehicleDamage/AVDetachedPartActor.h"
#include "VehicleDamage/AVVehicleDamageSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

AAVDetachedPartActor::AAVDetachedPartActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);

	PartMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PartMesh"));
	SetRootComponent(PartMesh);
	PartMesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	PartMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	PartMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	PartMesh->SetGenerateOverlapEvents(false);
	PartMesh->SetCanEverAffectNavigation(false);
}

void AAVDetachedPartActor::InitializePart(FName InPartId, UStaticMesh* InMesh, UMaterialInterface* InMaterial, const FVector& LinearVelocity,
	const FVector& AngularVelocityDeg, float InLifetime, bool bCollideWithVehicles)
{
	PartId = InPartId;
	if (!PartMesh || !InMesh)
	{
		Destroy();
		return;
	}

	PartMesh->SetStaticMesh(InMesh);
	if (InMaterial)
	{
		const int32 NumMaterials = PartMesh->GetNumMaterials();
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			PartMesh->SetMaterial(Index, InMaterial);
		}
	}

	PartMesh->SetCollisionResponseToChannel(ECC_Vehicle, bCollideWithVehicles ? ECR_Block : ECR_Ignore);
	PartMesh->SetSimulatePhysics(true);
	if (PartMesh->IsSimulatingPhysics())
	{
		PartMesh->SetPhysicsLinearVelocity(LinearVelocity);
		PartMesh->SetPhysicsAngularVelocityInDegrees(AngularVelocityDeg);
	}

	if (InLifetime > 0.f)
	{
		SetLifeSpan(InLifetime);
	}

	OnPartInitialized();
}

void AAVDetachedPartActor::BeginPlay()
{
	Super::BeginPlay();
	if (UAVVehicleDamageSubsystem* Subsystem = UAVVehicleDamageSubsystem::Get(this))
	{
		Subsystem->RegisterDetachedPart(this);
	}
}

void AAVDetachedPartActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UAVVehicleDamageSubsystem* Subsystem = UAVVehicleDamageSubsystem::Get(this))
	{
		Subsystem->UnregisterDetachedPart(this);
	}
	Super::EndPlay(EndPlayReason);
}
