// American Vice - datos de entrar/salir de vehiculos (P13).
// Un asset compartido por todos los personajes (o uno por tipo de personaje). Sin asset se usan los defaults del CDO.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "AVCoreTypes.h"
#include "VehicleInteraction/AVVehicleInteractionTypes.h"
#include "AVVehicleEntryDefinition.generated.h"

class UAnimMontage;

UCLASS(BlueprintType)
class AVANIMATION_API UAVVehicleEntryDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVVehicleEntryDefinition();

	// ---- Animaciones ----

	/** Montajes por clase de vehiculo. Si falta la clase se usa Compact; si falta el montaje, la duracion por defecto (sin animacion). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anims")
	TMap<EAVVehicleClass, FAVVehicleClassEntryAnims> Anims;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anims", meta = (ClampMin = "0.1"))
	float MontagePlayRate = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anims", meta = (ClampMin = "0"))
	float MontageBlendOutTime = 0.2f;

	/** Precargar (async) todos los montajes al iniciar el componente. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anims")
	bool bPreloadMontages = true;

	/** Si un montaje no termino de cargar cuando se necesita, cargarlo sincronico (posible tiron). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anims")
	bool bAllowSyncLoadFallback = true;

	// ---- Busqueda ----

	/** Radio de busqueda de vehiculos y de puntos de entrada (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Search", meta = (ClampMin = "50"))
	float SearchRadius = 600.f;

	/** Canales de objeto de los vehiculos para el overlap de busqueda. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Search")
	TArray<TEnumAsByte<ECollisionChannel>> SearchObjectChannels;

	/** Penalidad (cm) de puntaje para asientos de pasajero (preferir conducir). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Search", meta = (ClampMin = "0"))
	float PassengerSeatPenalty = 150.f;

	/** Penalidad (cm) de puntaje para asientos ocupados (robo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Search", meta = (ClampMin = "0"))
	float CarjackPenalty = 250.f;

	/** Velocidad maxima del vehiculo (km/h) para empezar o continuar una entrada. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Search", meta = (ClampMin = "0"))
	float MaxEnterVehicleSpeedKmh = 8.f;

	// ---- Caminar a la puerta ----

	/** Distancia 2D a la que el personaje se considera en la puerta (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "5"))
	float DoorAcceptanceRadius = 40.f;

	/** Tolerancia extra del servidor sobre DoorAcceptanceRadius (latencia/correcciones). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "0"))
	float ServerArrivalTolerance = 20.f;

	/** Diferencia de altura maxima con el punto de entrada para aceptar la llegada (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "10"))
	float ArrivalHeightTolerance = 150.f;

	/** Tiempo maximo para llegar a la puerta (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "0.5"))
	float WalkToDoorTimeout = 4.f;

	/** Escala del input de movimiento al caminar solo hacia la puerta (1 = velocidad de trote del config). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "0.1", ClampMax = "1"))
	float WalkToDoorInputScale = 1.f;

	/** Margen alrededor de la caja del vehiculo para rodearlo cuando la puerta esta del otro lado (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "0"))
	float AvoidanceMargin = 70.f;

	/** Asientos sin puerta (moto): distancia lateral del punto de subida al asiento (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WalkToDoor", meta = (ClampMin = "0"))
	float NoDoorSideOffset = 80.f;

	// ---- Estados ----

	/** Tiempo maximo de seguridad en cualquier estado de transicion (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0.5"))
	float StateTimeout = 5.f;

	/** Duraciones si falta el montaje (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DefaultOpenDoorDuration = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DefaultJackDuration = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DefaultEnterDuration = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DefaultExitDuration = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DefaultBeingJackedDuration = 1.2f;

	/** Demora entre "Closing" y "Closed" de la puerta (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0"))
	float DoorCloseDelay = 0.6f;

	/** Intervalo de chequeo del servidor mientras esta sentado (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States", meta = (ClampMin = "0.05"))
	float InVehicleCheckInterval = 0.25f;

	// ---- Red ----

	/** Intervalo minimo entre pedidos del cliente (s, anti spam de RPC). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Network", meta = (ClampMin = "0"))
	float MinRequestInterval = 0.25f;

	/** Factor sobre SearchRadius que el servidor acepta al validar la distancia de un pedido. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Network", meta = (ClampMin = "1"))
	float ServerDistanceTolerance = 1.5f;

	/** Tiempo maximo de la prediccion local (caminar hacia la puerta) esperando la respuesta del servidor (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Network", meta = (ClampMin = "0"))
	float PredictionTimeout = 1.f;

	// ---- Salida / salto ----

	/** Por encima de esta velocidad la salida es un salto con ragdoll (km/h). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JumpOutMinSpeedKmh = 25.f;

	/** Fraccion de la velocidad del vehiculo que hereda el ragdoll al saltar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0", ClampMax = "1.5"))
	float JumpOutInheritVelocityScale = 0.8f;

	/** Velocidad lateral (hacia afuera) del salto (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JumpOutSideSpeed = 300.f;

	/** Velocidad vertical del salto (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JumpOutUpSpeed = 150.f;

	/**
	 * Demora entre salir del asiento y activar el ragdoll (s). Separa la replicacion del desadjunte de la del ragdoll
	 * (el ragdoll empieza fuera del auto en todas las maquinas). Durante la demora el personaje vuela con la velocidad del salto.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JumpOutRagdollDelay = 0.1f;

	/** Tiempo en JumpingOut despues de activar el ragdoll antes de volver a None (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JumpOutStateDuration = 0.3f;

	/** Radio libre requerido en el punto de salida (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "5"))
	float ExitClearanceRadius = 40.f;

	/** Canal que bloquea al personaje para el chequeo de espacio libre. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit")
	TEnumAsByte<ECollisionChannel> ExitClearanceChannel = ECC_Pawn;

	/** Canal del trace de piso del punto de salida. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit")
	TEnumAsByte<ECollisionChannel> ExitGroundTraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float ExitGroundTraceUp = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float ExitGroundTraceDown = 250.f;

	/** Altura sobre el vehiculo del ultimo recurso de salida (techo) (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float RoofExitHeight = 250.f;

	/** Distancia extra hacia afuera donde cae la victima de un robo (el ladron ocupa el punto de la puerta) (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit", meta = (ClampMin = "0"))
	float JackedVictimExitOffset = 90.f;

	// ---- Robo (carjack) ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Carjack")
	bool bAllowCarjack = true;

	/** Permitir sacar a jugadores reales (no solo NPCs). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Carjack")
	bool bAllowJackingPlayers = true;

	/** Permitir sacar pasajeros (ademas del conductor). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Carjack")
	bool bAllowJackingPassengers = true;

	// ---- Consultas ----

	/** Montajes de la clase (o de Compact si falta). nullptr si el mapa esta vacio. */
	const FAVVehicleClassEntryAnims* FindClassAnims(EAVVehicleClass VehicleClass) const;

	/** Montaje (soft) que corresponde a un estado del personaje para una clase y lado. Nulo si no hay. */
	TSoftObjectPtr<UAnimMontage> GetMontageForState(EAVVehicleClass VehicleClass, EAVVehicleSide Side, EAVCharacterVehicleState State) const;

	/** Offset de la raiz sentada para la clase. */
	FVector GetSeatedRootOffset(EAVVehicleClass VehicleClass) const;

	/** Rutas de todos los montajes configurados (para precarga). */
	void GatherMontagePaths(TArray<FSoftObjectPath>& OutPaths) const;
};
