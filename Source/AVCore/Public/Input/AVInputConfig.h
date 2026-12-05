// American Vice - configuracion de entrada compartida (Enhanced Input). Propiedad: arquitecto.
// La usan: AAVCharacter (P10, contexto a pie), AAVVehicleBase (P03, contexto vehiculo) y el bot (P17, que inyecta
// entradas sobre ESTAS MISMAS acciones). Si no hay asset configurado se construye un default en codigo (teclado+gamepad)
// para que el juego y los bots funcionen sin assets.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVInputConfig.generated.h"

class UInputAction;
class UInputMappingContext;

/** Acciones logicas del juego. Agregar SOLO al final. */
UENUM(BlueprintType)
enum class EAVInputAction : uint8
{
	Move,              // Axis2D (X derecha, Y adelante)
	Look,              // Axis2D (X yaw, Y pitch)
	Jump,              // Bool (tambien dispara traversal P12)
	Sprint,            // Bool (mantener)
	Crouch,            // Bool (alternar)
	Aim,               // Bool (mantener)
	Fire,              // Bool
	Interact,          // Bool: entrar/salir de vehiculo (P13)
	VehicleThrottle,   // Axis1D [0..1]
	VehicleBrake,      // Axis1D [0..1] (reversa)
	VehicleSteer,      // Axis1D [-1..1]
	VehicleHandbrake,  // Bool
	VehicleLook,       // Axis2D camara del vehiculo
	VehicleExit,       // Bool: salir (en contexto vehiculo)
	VehicleHorn,       // Bool
	VehicleAirControl, // Axis2D (X roll, Y pitch) en el aire
	CameraSwitchShoulder // Bool: cambiar hombro de la camara (P11, contexto a pie)
};

UCLASS(BlueprintType)
class AVCORE_API UAVInputConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Accion logica -> InputAction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TMap<EAVInputAction, TObjectPtr<UInputAction>> Actions;

	/** Contexto a pie (lo agrega P10 al poseer el personaje). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> OnFootMappingContext;

	/** Contexto vehiculo (lo agrega P03 al poseer el vehiculo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> VehicleMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	int32 OnFootContextPriority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	int32 VehicleContextPriority = 1;

	/** nullptr si la accion no esta configurada. Las acciones Bool del default no tienen triggers: usar ETriggerEvent::Started/Completed. */
	UFUNCTION(BlueprintPure, Category = "Input")
	UInputAction* FindAction(EAVInputAction Action) const;

	/**
	 * Resuelve la config a usar: Override si es valido; si no, UAVCoreSettings::DefaultInputConfig;
	 * si no, (y bUseCodeDefaultInputWhenMissing) un default transitorio creado en codigo. Nunca devuelve nullptr
	 * salvo que todo este deshabilitado.
	 */
	static const UAVInputConfig* Resolve(const UAVInputConfig* Override = nullptr);

	/** Default creado en codigo (teclado/mouse + gamepad). Cacheado y protegido del GC. */
	static const UAVInputConfig* GetCodeDefault();
};
