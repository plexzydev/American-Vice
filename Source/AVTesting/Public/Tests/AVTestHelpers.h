// American Vice - utilidades compartidas por functional tests y specs (P19).
// Resolucion de contenido de prueba (UAVTestSettings / UAVDevToolsSettings), spawn de personaje/vehiculo,
// y controladores simples de manejo (seguir rumbo, seguir circulo, mantener velocidad).

#pragma once

#include "CoreMinimal.h"

class UWorld;
class UClass;
class AActor;
class AAVCharacter;
class AAVVehicleBase;
class UAVCharacterAnimInstance;
class USkeletalMeshComponent;

struct AVTESTING_API FAVTestHelpers
{
	/** Clase de personaje: UAVTestSettings::TestCharacterClass o AAVCharacter. Nunca nula. */
	static UClass* ResolveTestCharacterClass();

	/** Clase de vehiculo: UAVTestSettings::TestVehicleClass, UAVDevToolsSettings::VehicleClasses[Id] o AAVVehicleBase. Nunca nula. */
	static UClass* ResolveTestVehicleClass();

	/**
	 * Spawnea el personaje de prueba. Asegura malla (respaldo de settings), AnimInstance derivada de
	 * UAVCharacterAnimInstance (si bEnsureAVAnimInstance) y tick de animacion aunque no se renderice.
	 * bSpawnAIController: lo posee un AIController (necesario para que el CMC procese movimiento).
	 */
	static AAVCharacter* SpawnTestCharacter(UWorld* World, const FTransform& Transform, bool bSpawnAIController, bool bEnsureAVAnimInstance = true);

	/** Spawnea el vehiculo de prueba (Chaos acepta entrada sin controlador). bSpawnAIController: lo posee un AIController. */
	static AAVVehicleBase* SpawnTestVehicle(UWorld* World, const FTransform& Transform, bool bSpawnAIController);

	/** true si el vehiculo tiene malla con PhysicsAsset y ruedas (si no, Chaos no puede simular). */
	static bool HasDrivableVehicleContent(const AAVVehicleBase* Vehicle, FString& OutReason);

	/** true si la malla del personaje tiene PhysicsAsset (ragdoll posible). */
	static bool HasRagdollContent(const AAVCharacter* Character, FString& OutReason);

	/** AnimInstance principal si deriva de UAVCharacterAnimInstance (nullptr si no). */
	static UAVCharacterAnimInstance* GetAVAnimInstance(const AAVCharacter* Character);

	/** Aplica entrada cruda al vehiculo (SetRawDriverInput de P03). */
	static void DriveVehicle(AAVVehicleBase* Vehicle, float Throttle, float Brake, float Steering, bool bHandbrake = false);

	/** Direccion [-1..1] para apuntar el frente del vehiculo hacia TargetLocation (angulo / MaxSteerAngleDeg). */
	static float ComputeSteeringToward(const AActor* Vehicle, const FVector& TargetLocation, float MaxSteerAngleDeg);

	/** Direccion [-1..1] para mantener un rumbo en mundo (yaw en grados). */
	static float ComputeSteeringForHeading(const AActor* Vehicle, float DesiredYawDeg, float Gain);

	/** Acelerador/freno para mantener una velocidad (km/h). OutThrottle/OutBrake en [0..1]. */
	static void ComputeSpeedControl(float CurrentKmh, float TargetKmh, float Gain, float& OutThrottle, float& OutBrake);

	/** cm/s -> km/h */
	static float CmPerSecToKmh(float CmPerSec) { return CmPerSec * 0.036f; }
};
