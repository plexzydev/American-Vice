// American Vice - definicion de danio por vehiculo (P08).

#include "VehicleDamage/AVVehicleDamageDefinition.h"

UAVVehicleDamageDefinition::UAVVehicleDamageDefinition()
{
	// Defaults utiles sin asset: frente/atras mas resistentes, techo debil. Morphs con nombres convencionales.
	auto MakeZone = [](float InMaxHealth, const TCHAR* MorphName, const FVector& MaxDisplacement)
	{
		FAVZoneDamageConfig Config;
		Config.MaxHealth = InMaxHealth;
		Config.MorphTargets.Add(FName(MorphName));
		Config.MaxBoneDisplacement = MaxDisplacement;
		return Config;
	};

	Zones.Add(EAVVehicleZone::Front, MakeZone(300.f, TEXT("Damage_Front"), FVector(-20.f, 0.f, -4.f)));
	Zones.Add(EAVVehicleZone::Rear, MakeZone(300.f, TEXT("Damage_Rear"), FVector(20.f, 0.f, -4.f)));
	Zones.Add(EAVVehicleZone::Left, MakeZone(200.f, TEXT("Damage_Left"), FVector(0.f, 12.f, 0.f)));
	Zones.Add(EAVVehicleZone::Right, MakeZone(200.f, TEXT("Damage_Right"), FVector(0.f, -12.f, 0.f)));
	Zones.Add(EAVVehicleZone::Roof, MakeZone(150.f, TEXT("Damage_Roof"), FVector(0.f, 0.f, -15.f)));

	ImpactTypeDamageScale.Add(EAVImpactType::Bullet, 1.f);
	ImpactTypeDamageScale.Add(EAVImpactType::Melee, 0.25f);
	ImpactTypeDamageScale.Add(EAVImpactType::Explosion, 1.f);
	ImpactTypeDamageScale.Add(EAVImpactType::VehicleHit, 1.f);
	ImpactTypeDamageScale.Add(EAVImpactType::Fall, 1.f);
	ImpactTypeDamageScale.Add(EAVImpactType::Collision, 1.f);
	ImpactTypeDamageScale.Add(EAVImpactType::Fire, 1.f);
}

const FAVZoneDamageConfig& UAVVehicleDamageDefinition::GetZoneConfig(EAVVehicleZone Zone) const
{
	if (const FAVZoneDamageConfig* Found = Zones.Find(Zone))
	{
		return *Found;
	}
	static const FAVZoneDamageConfig DefaultConfig;
	return DefaultConfig;
}

float UAVVehicleDamageDefinition::GetImpactTypeScale(EAVImpactType Type) const
{
	if (const float* Found = ImpactTypeDamageScale.Find(Type))
	{
		return FMath::Max(0.f, *Found);
	}
	return 1.f;
}
