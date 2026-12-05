// American Vice - presupuesto local de cosmeticos del danio de vehiculos (P08): partes sueltas y FX de humo/fuego.
// No replica nada: cada maquina limita lo suyo segun UAVVehicleDamageSettings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AVVehicleDamageSubsystem.generated.h"

class AAVDetachedPartActor;

UCLASS()
class AVDAMAGE_API UAVVehicleDamageSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** Registra una parte; si se supera MaxDetachedParts destruye las mas viejas. */
	void RegisterDetachedPart(AAVDetachedPartActor* Part);
	void UnregisterDetachedPart(AAVDetachedPartActor* Part);

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	int32 GetActiveDetachedPartCount() const;

	/** Destruye todas las partes sueltas (cheats/tests). */
	UFUNCTION(BlueprintCallable, Category = "AV|VehicleDamage")
	void ClearAllDetachedParts();

	/** Slot de FX persistente (humo/fuego) por vehiculo. */
	bool TryAcquireFXSlot();
	void ReleaseFXSlot();

	UFUNCTION(BlueprintPure, Category = "AV|VehicleDamage")
	int32 GetActiveFXCount() const { return ActiveFXSlots; }

	static UAVVehicleDamageSubsystem* Get(const UObject* WorldContext);

private:
	/** Ordenadas de mas vieja a mas nueva. */
	TArray<TWeakObjectPtr<AAVDetachedPartActor>> ActiveParts;

	int32 ActiveFXSlots = 0;
};
