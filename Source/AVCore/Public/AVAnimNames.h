// American Vice - nombres compartidos de animacion (slots de montaje, warp targets, snapshots). Propiedad: arquitecto.
// El AnimBP del personaje (P10) DEBE tener estos slots; P06/P07/P12/P13 reproducen montajes en ellos.

#pragma once

#include "CoreMinimal.h"

struct AVCORE_API FAVAnimNames
{
	// ---- Slots de montaje ----
	/** Cuerpo completo: levantarse (P07), traversal (P12), entrar/salir de vehiculo (P13), tropezar (P06). */
	static const FName SlotFullBody;
	/** Cuerpo superior: gestos, recarga, telefono (capas P11). */
	static const FName SlotUpperBody;
	/** Aditivo: reacciones de golpe leves (P06). */
	static const FName SlotAdditive;

	// ---- Pose snapshot ----
	/** Snapshot de la pose del ragdoll antes de levantarse (P07 lo guarda, el AnimBP de P10 lo lee). */
	static const FName RagdollPoseSnapshot;

	// ---- Warp targets (UMotionWarpingComponent) ----
	static const FName WarpTraversalBegin;   // P12: borde frontal del obstaculo
	static const FName WarpTraversalMiddle;  // P12: borde trasero / punto alto
	static const FName WarpTraversalLand;    // P12: aterrizaje
	static const FName WarpVehicleDoor;      // P13: punto frente a la puerta
	static const FName WarpVehicleSeat;      // P13: asiento

	// ---- Camara ----
	/** Tag del UAVCameraComponent (P11) del personaje. AAVVehicleBase (P03) busca en el conductor un UCameraComponent
	 *  con este tag para delegarle la vista (CalcCamera) sin depender de AVAnimation. */
	static const FName CameraComponentTag;
};
