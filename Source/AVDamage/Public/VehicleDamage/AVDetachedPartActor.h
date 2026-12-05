// American Vice - parte de vehiculo suelta (P08). Actor LOCAL (no replicado), cosmetico, vida limitada y limite global
// (UAVVehicleDamageSubsystem). Cada maquina lo crea desde el estado replicado del UAVVehicleDamageComponent.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AVDetachedPartActor.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

UCLASS(Blueprintable)
class AVDAMAGE_API AAVDetachedPartActor : public AActor
{
	GENERATED_BODY()

public:
	AAVDetachedPartActor();

	/** Configura malla, material y velocidad inicial, y arranca la simulacion fisica local. */
	void InitializePart(FName InPartId, UStaticMesh* InMesh, UMaterialInterface* InMaterial, const FVector& LinearVelocity,
		const FVector& AngularVelocityDeg, float InLifetime, bool bCollideWithVehicles);

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	UStaticMeshComponent* GetPartMesh() const { return PartMesh; }

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	FName GetPartId() const { return PartId; }

	/** Hook para BP (sonido de desprendimiento, etc). */
	UFUNCTION(BlueprintImplementableEvent, Category = "AV|VehicleDamage")
	void OnPartInitialized();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AV|VehicleDamage")
	TObjectPtr<UStaticMeshComponent> PartMesh;

	UPROPERTY(Transient)
	FName PartId = NAME_None;
};
