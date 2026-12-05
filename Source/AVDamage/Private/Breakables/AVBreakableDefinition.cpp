// American Vice - definicion de rompibles (P09).

#include "Breakables/AVBreakableDefinition.h"
#include "Breakables/AVBreakableSettings.h"

UAVBreakableDefinition::UAVBreakableDefinition()
{
	// Defaults razonables para objetos de calle livianos (todo editable en el asset).
	DamageMultipliers.Add(EAVImpactType::Bullet, 1.f);
	DamageMultipliers.Add(EAVImpactType::Melee, 1.f);
	DamageMultipliers.Add(EAVImpactType::Explosion, 3.f);
	DamageMultipliers.Add(EAVImpactType::VehicleHit, 1.f);
	DamageMultipliers.Add(EAVImpactType::Collision, 1.f);
	DamageMultipliers.Add(EAVImpactType::Fall, 0.f);
	DamageMultipliers.Add(EAVImpactType::Fire, 0.5f);
}

float UAVBreakableDefinition::GetDamageMultiplier(EAVImpactType Type) const
{
	if (const float* Found = DamageMultipliers.Find(Type))
	{
		return FMath::Max(0.f, *Found);
	}
	return 1.f;
}

float UAVBreakableDefinition::GetEffectiveDebrisLifetime() const
{
	if (DebrisLifetime > 0.f)
	{
		return DebrisLifetime;
	}
	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	return Settings ? FMath::Max(0.5f, Settings->DefaultDebrisLifetime) : 15.f;
}
