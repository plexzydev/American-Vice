// American Vice - registro de volumenes de contexto de camara (P11). Los volumenes se registran solos en BeginPlay;
// la camara consulta FindContextAt cada InteriorCheckInterval (no por frame, no itera actores del mundo).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Camera/AVCameraTypes.h"
#include "AVCameraVolumeSubsystem.generated.h"

class AAVCameraContextVolume;

UCLASS()
class AVANIMATION_API UAVCameraVolumeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UAVCameraVolumeSubsystem* Get(const UObject* WorldContext);

	void RegisterVolume(AAVCameraContextVolume* Volume);
	void UnregisterVolume(AAVCameraContextVolume* Volume);

	/** Contexto del volumen habilitado de mayor prioridad que contiene el punto. false si ninguno. */
	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	bool FindContextAt(const FVector& Point, EAVCameraContext& OutContext) const;

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	int32 GetNumRegisteredVolumes() const { return Volumes.Num(); }

private:
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AAVCameraContextVolume>> Volumes;
};
