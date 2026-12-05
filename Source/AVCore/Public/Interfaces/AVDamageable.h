// American Vice - interfaz de danio de gameplay. Propiedad: arquitecto.
// La implementan ACTORES o COMPONENTES (UAVImpactLibrary busca en ambos):
//   - UAVVehicleDamageComponent (P08), AAVBreakableActor (P09), UAVHealthComponent (P06).
// Solo se llama en el SERVIDOR (autoridad). El implementador replica su estado.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AVImpactTypes.h"
#include "AVDamageable.generated.h"

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class AVCORE_API UAVDamageable : public UInterface
{
	GENERATED_BODY()
};

class AVCORE_API IAVDamageable
{
	GENERATED_BODY()

public:
	/** Aplica el impacto (solo autoridad). Devuelve el resultado; bHandled=false si se ignoro. */
	virtual FAVDamageResult ApplyImpact(const FAVImpactEvent& Event) { return FAVDamageResult(); }

	/** Salud actual (para vehiculos: salud global). */
	virtual float GetHealth() const { return 0.f; }

	virtual float GetMaxHealth() const { return 0.f; }

	/** Muerto / destruido / roto. */
	virtual bool IsDestroyedOrDead() const { return false; }

	/** Si es false, ApplyImpact no se llama (invulnerable, cheat god, ya destruido). */
	virtual bool CanReceiveDamage() const { return true; }
};
