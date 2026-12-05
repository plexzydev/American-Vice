// American Vice - interfaz de ocupante de vehiculo. Propiedad: arquitecto.
// La implementa UAVVehicleInteractionComponent (P13) en el personaje. La usa AAVVehicleBase (P03) para pedir
// la salida del conductor (el input de salir llega al vehiculo poseido) y para expulsar ocupantes (explosion, vuelco).
// Busqueda: Pawn->FindComponentByInterface<IAVVehicleOccupantInterface>().

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AVCoreTypes.h"
#include "AVVehicleOccupantInterface.generated.h"

class AActor;
class APawn;

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class AVCORE_API UAVVehicleOccupantInterface : public UInterface
{
	GENERATED_BODY()
};

class AVCORE_API IAVVehicleOccupantInterface
{
	GENERATED_BODY()

public:
	virtual bool IsInVehicle() const { return false; }

	virtual AActor* GetCurrentVehicle() const { return nullptr; }

	virtual int32 GetCurrentSeatIndex() const { return INDEX_NONE; }

	virtual EAVCharacterVehicleState GetVehicleState() const { return EAVCharacterVehicleState::None; }

	/**
	 * [Autoridad] El vehiculo pide que este ocupante salga (input de salir del conductor).
	 * El ocupante decide salida normal o salto (segun velocidad y sus datos) y vuelve a poseer al personaje.
	 */
	virtual void HandleExitRequest(AActor* Vehicle) {}

	/**
	 * [Autoridad] Expulsion forzada (explosion, vuelco, teletransporte de debug).
	 * bRagdoll=true -> sale en ragdoll (P05) heredando Velocity.
	 */
	virtual void ForceExitVehicle(bool bRagdoll, const FVector& Velocity) {}

	/** [Autoridad] Otro pawn lo esta sacando del asiento (carjack). Debe pasar a BeingJacked y salir. */
	virtual void HandleBeingJacked(APawn* Jacker) {}
};
