// American Vice - volumen que fuerza un contexto de camara (interiores, tuneles, estacionamientos) (P11).
// Sin colision; se registra en UAVCameraVolumeSubsystem (no se itera el mundo). Cada maquina lo tiene (actor del nivel),
// no replica nada.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Volume.h"
#include "Camera/AVCameraTypes.h"
#include "AVCameraContextVolume.generated.h"

UCLASS(ClassGroup = (AV), hidecategories = (Navigation))
class AVANIMATION_API AAVCameraContextVolume : public AVolume
{
	GENERATED_BODY()

public:
	AAVCameraContextVolume(const FObjectInitializer& ObjectInitializer);

	//~ AActor
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~

	/** Contexto base que impone el volumen (reemplaza Street/Interior; Vehiculo/Apuntado/Ragdoll siguen teniendo prioridad). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Camera")
	EAVCameraContext Context = EAVCameraContext::Interior;

	/** Con volumenes superpuestos gana el de mayor prioridad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Camera")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Camera")
	bool bVolumeEnabled = true;
};
