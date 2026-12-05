// American Vice - interfaz del ragdoll activo. Propiedad: arquitecto.
// La implementa UAVActiveRagdollComponent (P05). Usuarios: P06, P07, P10, P13, P17-P19 y cualquier sistema
// que necesite tirar al personaje sin depender de AVRagdoll (ej. AVVehicles al explotar con ocupantes).
// Busqueda: Actor->FindComponentByInterface<IAVRagdollInterface>() o UAVImpactLibrary::FindRagdoll(Actor).
// Red: el estado lo decide el servidor y se replica; ApplyRagdollImpulse es local (cosmetico, cada maquina).

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AVCoreTypes.h"
#include "AVRagdollInterface.generated.h"

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class AVCORE_API UAVRagdollInterface : public UInterface
{
	GENERATED_BODY()
};

class AVCORE_API IAVRagdollInterface
{
	GENERATED_BODY()

public:
	virtual EAVRagdollState GetRagdollState() const { return EAVRagdollState::Normal; }

	/** true si hay simulacion completa (Falling/Unconscious/Dead) o parcial activa. */
	virtual bool IsRagdollActive() const { return false; }

	/**
	 * Pide un cambio de estado. En servidor: aplica y replica. En cliente: solo se acepta HitReaction
	 * (cosmetico local); el resto se ignora y devuelve false.
	 * @param Duration segundos antes de volver/recuperarse automaticamente (<0 = usar el perfil).
	 */
	virtual bool RequestRagdollState(EAVRagdollState NewState, float Duration = -1.f) { return false; }

	/** Impulso sobre un hueso (local, cada maquina). bVelocityChange ignora la masa. */
	virtual void ApplyRagdollImpulse(FName BoneName, const FVector& Impulse, bool bVelocityChange = false) {}

	/** Ragdoll completo heredando una velocidad (saltar de un auto, ser lanzado). Solo servidor (replica). */
	virtual void StartFullRagdoll(const FVector& InheritedVelocity) {}

	/** Pide levantarse (delegado a P07). Solo servidor. */
	virtual void RequestRecovery() {}

	/** Peso de mezcla fisica global [0..1] (para AnimBP / debug). */
	virtual float GetPhysicsBlendWeight() const { return 0.f; }
};
