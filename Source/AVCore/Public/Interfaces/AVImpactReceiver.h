// American Vice - interfaz de reaccion FISICA a impactos (no danio). Propiedad: arquitecto.
// La implementa UAVImpactReactionComponent (P06) en personajes. Puede implementarla cualquier actor/componente.
// Flujo: el servidor llama ReceiveImpact (via UAVImpactLibrary). El implementador replica el evento
// (NetMulticast Unreliable) y cada maquina simula la reaccion localmente.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AVImpactTypes.h"
#include "AVImpactReceiver.generated.h"

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class AVCORE_API UAVImpactReceiver : public UInterface
{
	GENERATED_BODY()
};

class AVCORE_API IAVImpactReceiver
{
	GENERATED_BODY()

public:
	/** Llamado en el servidor con el impacto ya validado. Se llama DESPUES de IAVDamageable::ApplyImpact. */
	virtual void ReceiveImpact(const FAVImpactEvent& Event, const FAVDamageResult& DamageResult) {}

	/** Si es false, no hay reaccion fisica (ej. dentro de un vehiculo con la puerta cerrada). */
	virtual bool CanReactToImpact(const FAVImpactEvent& Event) const { return true; }
};
