// American Vice - interfaz de vehiculo. Propiedad: arquitecto.
// La implementa AAVVehicleBase (P03). La usan P13 (entrar/salir), P10/P11 (animacion/IK), P17-P19 (bot, comandos, tests),
// P06/P08 (detectar atropellos) sin depender de AVVehicles ni de Chaos.
// Uso: if (IAVVehicleInterface* V = Cast<IAVVehicleInterface>(Actor)) { ... }
// Las funciones marcadas [Autoridad] solo hacen efecto en el servidor y devuelven false en clientes.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AVCoreTypes.h"
#include "AVVehicleTypes.h"
#include "AVVehicleInterface.generated.h"

class APawn;
class USkeletalMeshComponent;

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class AVCORE_API UAVVehicleInterface : public UInterface
{
	GENERATED_BODY()
};

class AVCORE_API IAVVehicleInterface
{
	GENERATED_BODY()

public:
	// ---- Identidad / estado ----
	virtual EAVVehicleClass GetVehicleClass() const { return EAVVehicleClass::Compact; }

	virtual USkeletalMeshComponent* GetVehicleMesh() const { return nullptr; }

	virtual FAVVehicleTelemetry GetTelemetry() const { return FAVVehicleTelemetry(); }

	/** Velocidad lineal en mundo (cm/s). */
	virtual FVector GetVehicleVelocity() const { return FVector::ZeroVector; }

	/** Destruido/explotado (P08): no se puede entrar. */
	virtual bool IsVehicleDestroyed() const { return false; }

	// ---- Asientos ----
	virtual TArray<FAVSeatInfo> GetSeats() const { return TArray<FAVSeatInfo>(); }

	virtual int32 GetNumSeats() const { return 0; }

	virtual int32 GetDriverSeatIndex() const { return INDEX_NONE; }

	virtual APawn* GetSeatOccupant(int32 SeatIndex) const { return nullptr; }

	/** INDEX_NONE si el pawn no ocupa asiento. */
	virtual int32 FindSeatIndexForPawn(const APawn* Pawn) const { return INDEX_NONE; }

	virtual bool IsSeatFree(int32 SeatIndex) const { return false; }

	/** Transform en mundo del asiento (socket + offset). */
	virtual FTransform GetSeatWorldTransform(int32 SeatIndex) const { return FTransform::Identity; }

	/** Socket de adjuncion del asiento (para AttachToComponent sobre GetVehicleMesh()). */
	virtual FName GetSeatAttachSocket(int32 SeatIndex) const { return NAME_None; }

	/** [Autoridad] Reserva el asiento mientras el personaje camina/abre/entra. Falla si esta ocupado o reservado por otro. */
	virtual bool ReserveSeat(APawn* Pawn, int32 SeatIndex) { return false; }

	/** [Autoridad] Libera la reserva (entrada cancelada). */
	virtual void CancelSeatReservation(APawn* Pawn) {}

	/** [Autoridad] Ocupa el asiento (al terminar de entrar). NO posee el vehiculo: eso lo hace P13. */
	virtual bool OccupySeat(APawn* Pawn, int32 SeatIndex) { return false; }

	/** [Autoridad] Libera el asiento que ocupa Pawn (al salir, ser sacado o morir). */
	virtual void VacateSeat(APawn* Pawn) {}

	// ---- Puertas ----
	virtual TArray<FAVDoorInfo> GetDoors() const { return TArray<FAVDoorInfo>(); }

	virtual EAVDoorState GetDoorState(int32 DoorIndex) const { return EAVDoorState::Closed; }

	/** Transform en mundo donde pararse para usar la puerta. */
	virtual FTransform GetDoorEntryWorldTransform(int32 DoorIndex) const { return FTransform::Identity; }

	/** [Autoridad] Cambia el estado de la puerta (replicado; el vehiculo anima el hueso). */
	virtual bool SetDoorState(int32 DoorIndex, EAVDoorState NewState) { return false; }

	// ---- Animacion / IK (P10, P11) ----
	/** Direccion normalizada [-1..1] para animar volante y manos. */
	virtual float GetSteeringNormalized() const { return 0.f; }

	/** Objetivos de IK de manos en el volante (mundo). Devuelve false si no hay volante (moto usa manillar igual). */
	virtual bool GetDriverHandIKTargets(FTransform& OutLeftHand, FTransform& OutRightHand) const { return false; }

	// ---- Control ----
	/** [Autoridad] Corta la entrada del conductor y frena (al salir el conductor o al ser sacado). */
	virtual void SetDriverInputBlocked(bool bBlocked) {}
};
