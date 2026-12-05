// American Vice - perfil de ragdoll activo: defaults para SK_Mannequin.

#include "ActiveRagdoll/AVRagdollProfile.h"

UAVRagdollProfile::UAVRagdollProfile()
{
	// Cadenas del esqueleto SK_Mannequin (contrato P05).
	ChainRootBones.Add(EAVBodyChain::Legs, FAVBoneList({ FName(TEXT("thigh_l")), FName(TEXT("thigh_r")) }));
	ChainRootBones.Add(EAVBodyChain::Torso, FAVBoneList({ FName(TEXT("spine_01")) }));
	ChainRootBones.Add(EAVBodyChain::Arms, FAVBoneList({ FName(TEXT("upperarm_l")), FName(TEXT("upperarm_r")) }));
	ChainRootBones.Add(EAVBodyChain::Head, FAVBoneList({ FName(TEXT("neck_01")) }));

	// Normal: animacion pura.
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::Normal);
		P.BlendInTime = 0.f;
		P.BlendOutTime = 0.2f;
		P.bSimulateFullBody = false;
	}

	// Golpeado: parcial, torso/brazos/cabeza siguen la animacion con fuerza media; piernas animadas; balance.
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::HitReaction);
		P.Chains.Add(EAVBodyChain::Torso, FAVRagdollChainStrength(1500.f, 150.f, 0.45f));
		P.Chains.Add(EAVBodyChain::Head, FAVRagdollChainStrength(900.f, 90.f, 0.6f));
		P.Chains.Add(EAVBodyChain::Arms, FAVRagdollChainStrength(900.f, 90.f, 0.75f));
		P.BlendInTime = 0.05f;
		P.BlendOutTime = 0.3f;
		P.DefaultDuration = 0.35f;
		P.bSimulateFullBody = false;
		P.bBalance = true;
		P.BalanceStrength = 40.f;
	}

	// Cayendo: completo, musculos activos (brazos fuertes para protegerse), fatiga en 3 s.
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::Falling);
		P.Chains.Add(EAVBodyChain::Torso, FAVRagdollChainStrength(700.f, 70.f, 1.f));
		P.Chains.Add(EAVBodyChain::Head, FAVRagdollChainStrength(500.f, 50.f, 1.f));
		P.Chains.Add(EAVBodyChain::Arms, FAVRagdollChainStrength(1000.f, 100.f, 1.f));
		P.Chains.Add(EAVBodyChain::Legs, FAVRagdollChainStrength(400.f, 40.f, 1.f));
		P.BlendInTime = 0.1f;
		P.BlendOutTime = 0.35f;
		P.DefaultDuration = -1.f; // P07 decide cuando levantarse (reposo)
		P.bSimulateFullBody = true;
		P.bProtectiveArms = true;
		P.StrengthFadeTime = 3.f;
	}

	// Inconsciente: completo y casi flojo (un minimo de tono para que no se doble de forma imposible).
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::Unconscious);
		P.Chains.Add(EAVBodyChain::Torso, FAVRagdollChainStrength(60.f, 10.f, 1.f));
		P.Chains.Add(EAVBodyChain::Head, FAVRagdollChainStrength(40.f, 8.f, 1.f));
		P.Chains.Add(EAVBodyChain::Arms, FAVRagdollChainStrength(20.f, 5.f, 1.f));
		P.Chains.Add(EAVBodyChain::Legs, FAVRagdollChainStrength(20.f, 5.f, 1.f));
		P.BlendInTime = 0.05f;
		P.BlendOutTime = 0.35f;
		P.DefaultDuration = -1.f;
		P.bSimulateFullBody = true;
	}

	// Levantandose: P07 controla (la simulacion se apaga con StopSimulationForRecovery).
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::Recovering);
		P.BlendInTime = 0.f;
		P.BlendOutTime = 0.f;
		P.bSimulateFullBody = true;
	}

	// Muerto: completo sin musculos.
	{
		FAVRagdollStateProfile& P = States.Add(EAVRagdollState::Dead);
		P.BlendInTime = 0.05f;
		P.BlendOutTime = 0.35f;
		P.DefaultDuration = -1.f;
		P.bSimulateFullBody = true;
	}
}
