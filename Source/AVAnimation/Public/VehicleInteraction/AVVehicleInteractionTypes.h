// American Vice - tipos de entrar/salir de vehiculos (P13).
// Montajes por clase de vehiculo y lado, estado replicado del personaje respecto al vehiculo y motivos de rechazo.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVCoreTypes.h"
#include "AVVehicleInteractionTypes.generated.h"

class UAnimMontage;
class AActor;

/** Montajes de un lado del vehiculo. Todos en el slot FAVAnimNames::SlotFullBody. Cualquiera puede faltar (se usa la duracion por defecto). */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVVehicleEntryAnims
{
	GENERATED_BODY()

	/** Abrir la puerta parado frente a ella (warp FAVAnimNames::WarpVehicleDoor). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> OpenDoor;

	/** Subir al asiento desde la puerta abierta (warp FAVAnimNames::WarpVehicleSeat). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> Enter;

	/** Bajar del asiento hasta la puerta (warp FAVAnimNames::WarpVehicleDoor = punto de salida). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> Exit;

	/** Sacar al ocupante (lo reproduce el que roba, parado en la puerta). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> JackDriver;

	/** Ser sacado del asiento (lo reproduce la victima). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> BeingJacked;

	/** Impulso de salto antes del ragdoll (opcional; dura lo que JumpOutRagdollDelay). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TSoftObjectPtr<UAnimMontage> JumpOut;
};

/** Montajes de una clase de vehiculo, por lado de la puerta. */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVVehicleClassEntryAnims
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	FAVVehicleEntryAnims Left;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	FAVVehicleEntryAnims Right;

	/**
	 * Offset de la raiz del personaje sentado respecto al transform del asiento (espacio del asiento).
	 * Ajusta la altura/postura de la pose sentada por clase (ej. moto mas alta, camion mas lejos).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|VehicleInteraction")
	FVector SeatedRootOffset = FVector::ZeroVector;
};

/** Motivo de rechazo de una entrada (servidor -> cliente que la pidio). */
UENUM(BlueprintType)
enum class EAVVehicleEntryRejectReason : uint8
{
	None,
	InvalidVehicle,
	TooFar,
	VehicleDestroyed,
	VehicleMoving,
	SeatUnavailable,
	DoorLocked,
	Busy,
	RateLimited,
	NotAllowed,
	Timeout,
	Cancelled
};

/**
 * Estado replicado del personaje respecto a vehiculos (UAVVehicleInteractionComponent::NetState).
 * Lo escribe solo el servidor. Counter cambia en cada transicion para que los clientes detecten re-entradas
 * y ejecuten las acciones de una sola vez (montajes, teletransportes).
 */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVVehicleInteractionNetState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	EAVCharacterVehicleState State = EAVCharacterVehicleState::None;

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	TObjectPtr<AActor> Vehicle = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	int32 SeatIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	int32 DoorIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	uint8 Counter = 0;

	/** Tiempo de servidor (AGameStateBase::GetServerWorldTimeSeconds) al entrar al estado: sincroniza montajes en clientes. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	float StateStartServerTime = 0.f;

	// ---- Extras (P13) ----

	/** El asiento es el del conductor (evita consultar asientos en clientes). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	bool bIsDriverSeat = false;

	/** Lado de la puerta usada (elige los montajes Left/Right). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	EAVVehicleSide EntrySide = EAVVehicleSide::Left;

	/** Hay ubicacion de salida calculada por el servidor (salida, salto, expulsion, entrada abortada). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	bool bHasExitLocation = false;

	/** Centro de la capsula al terminar de salir (todas las maquinas teletransportan ahi una sola vez). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	FVector_NetQuantize10 ExitLocation = FVector_NetQuantize10(0.0, 0.0, 0.0);

	UPROPERTY(BlueprintReadOnly, Category = "AV|VehicleInteraction")
	float ExitYaw = 0.f;
};
