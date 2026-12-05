// American Vice - P06 Reacciones a impactos: defaults del DataAsset.

#include "Reactions/AVImpactReactionDefinition.h"
#include "Animation/AnimMontage.h"

namespace AVImpactReactionDefinitionPrivate
{
	static FAVBulletReactionConfig MakeBullet(float BaseImpulse, float Duration, float StumbleChance, float FallChance, float Weaken)
	{
		FAVBulletReactionConfig Config;
		Config.ImpulseMultiplier = 1.f;
		Config.BaseImpulse = BaseImpulse;
		Config.HitReactionDuration = Duration;
		Config.StumbleChance = StumbleChance;
		Config.FallChance = FallChance;
		Config.ChainWeakenMultiplier = Weaken;
		Config.ChainWeakenDuration = Duration + 0.15f;
		return Config;
	}
}

UAVImpactReactionDefinition::UAVImpactReactionDefinition()
{
	using namespace AVImpactReactionDefinitionPrivate;

	// Impulsos exagerados a proposito (momento real de una bala es ~100x menor): la lectura visual manda.
	Bullets.Add(EAVCaliber::Pistol9mm,      MakeBullet(3000.f,  0.25f, 0.04f, 0.00f, 0.6f));
	Bullets.Add(EAVCaliber::Pistol45,       MakeBullet(3600.f,  0.28f, 0.06f, 0.00f, 0.55f));
	Bullets.Add(EAVCaliber::Revolver357,    MakeBullet(4800.f,  0.32f, 0.12f, 0.03f, 0.5f));
	Bullets.Add(EAVCaliber::SMG9mm,         MakeBullet(2600.f,  0.22f, 0.03f, 0.00f, 0.65f));
	Bullets.Add(EAVCaliber::Rifle556,       MakeBullet(5200.f,  0.32f, 0.10f, 0.02f, 0.5f));
	Bullets.Add(EAVCaliber::Rifle762,       MakeBullet(6800.f,  0.36f, 0.16f, 0.05f, 0.45f));
	Bullets.Add(EAVCaliber::Shotgun12Gauge, MakeBullet(11000.f, 0.45f, 0.45f, 0.22f, 0.35f));
	Bullets.Add(EAVCaliber::Sniper50,       MakeBullet(18000.f, 0.50f, 0.30f, 0.65f, 0.2f));
	DefaultBullet = MakeBullet(3000.f, 0.25f, 0.04f, 0.f, 0.6f);

	ZoneImpulseMultiplier.Add(EAVBodyZone::Head, 1.2f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::Neck, 1.f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::Chest, 1.f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::Abdomen, 1.f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::Pelvis, 0.9f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::LeftArm, 0.6f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::RightArm, 0.6f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::LeftHand, 0.4f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::RightHand, 0.4f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::LeftLeg, 0.8f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::RightLeg, 0.8f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::LeftFoot, 0.5f);
	ZoneImpulseMultiplier.Add(EAVBodyZone::RightFoot, 0.5f);

	// Piernas: mas chance de tropezar/caer. Brazos: casi nunca.
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::Head, 1.5f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::Pelvis, 1.3f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::LeftArm, 0.3f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::RightArm, 0.3f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::LeftHand, 0.2f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::RightHand, 0.2f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::LeftLeg, 2.f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::RightLeg, 2.f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::LeftFoot, 1.5f);
	ZoneReactionChanceMultiplier.Add(EAVBodyZone::RightFoot, 1.5f);
}

const FAVBulletReactionConfig& UAVImpactReactionDefinition::GetBulletConfig(EAVCaliber Caliber) const
{
	if (const FAVBulletReactionConfig* Found = Bullets.Find(Caliber))
	{
		return *Found;
	}
	return DefaultBullet;
}

float UAVImpactReactionDefinition::GetZoneImpulseMultiplier(EAVBodyZone Zone) const
{
	const float* Found = ZoneImpulseMultiplier.Find(Zone);
	return Found ? FMath::Max(0.f, *Found) : 1.f;
}

float UAVImpactReactionDefinition::GetZoneReactionChanceMultiplier(EAVBodyZone Zone) const
{
	const float* Found = ZoneReactionChanceMultiplier.Find(Zone);
	return Found ? FMath::Max(0.f, *Found) : 1.f;
}

const TSoftObjectPtr<UAnimMontage>& UAVImpactReactionDefinition::GetStumbleMontageForLocalDirection(const FVector& LocalPushDirection) const
{
	// Eje dominante del empuje en espacio local (X adelante, Y derecha).
	if (FMath::Abs(LocalPushDirection.X) >= FMath::Abs(LocalPushDirection.Y))
	{
		return LocalPushDirection.X >= 0.f ? StumbleForward : StumbleBackward;
	}
	return LocalPushDirection.Y >= 0.f ? StumbleRight : StumbleLeft;
}
