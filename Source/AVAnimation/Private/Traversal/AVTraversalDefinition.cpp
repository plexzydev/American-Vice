// American Vice - datos de traversal (P12).

#include "Traversal/AVTraversalDefinition.h"

UAVTraversalDefinition::UAVTraversalDefinition()
{
	BuildDefaultActions(Actions);
}

void UAVTraversalDefinition::BuildDefaultActions(TArray<FAVTraversalActionConfig>& OutActions)
{
	OutActions.Reset();

	// Valla / obstaculo delgado: se pasa por encima y se cae del otro lado.
	{
		FAVTraversalActionConfig& Vault = OutActions.AddDefaulted_GetRef();
		Vault.Type = EAVTraversalType::Vault;
		Vault.MinHeight = 50.f;
		Vault.MaxHeight = 125.f;
		Vault.MinDepth = 0.f;
		Vault.MaxDepth = 60.f;
		Vault.MaxApproachDistance = 75.f;
		Vault.MinApproachSpeed = 0.f;
		Vault.bRequiresBackFloor = true;
		Vault.bAllowedInAir = false;
		Vault.FallbackDuration = 0.55f;
	}
	// Muro bajo / plataforma: se trepa y se queda arriba.
	{
		FAVTraversalActionConfig& MantleLow = OutActions.AddDefaulted_GetRef();
		MantleLow.Type = EAVTraversalType::MantleLow;
		MantleLow.MinHeight = 50.f;
		MantleLow.MaxHeight = 125.f;
		MantleLow.MinDepth = 30.f;
		MantleLow.MaxDepth = 100000.f;
		MantleLow.MaxApproachDistance = 75.f;
		MantleLow.bRequiresBackFloor = false;
		MantleLow.bAllowedInAir = false;
		MantleLow.FallbackDuration = 0.6f;
	}
	// Muro alto: se agarra del borde y sube (tambien al caer).
	{
		FAVTraversalActionConfig& MantleHigh = OutActions.AddDefaulted_GetRef();
		MantleHigh.Type = EAVTraversalType::MantleHigh;
		MantleHigh.MinHeight = 125.f;
		MantleHigh.MaxHeight = 230.f;
		MantleHigh.MinDepth = 30.f;
		MantleHigh.MaxDepth = 100000.f;
		MantleHigh.MaxApproachDistance = 60.f;
		MantleHigh.bRequiresBackFloor = false;
		MantleHigh.bAllowedInAir = true;
		MantleHigh.FallbackDuration = 0.9f;
	}
	// Bajar de un borde controladamente.
	{
		FAVTraversalActionConfig& DropDown = OutActions.AddDefaulted_GetRef();
		DropDown.Type = EAVTraversalType::DropDown;
		DropDown.MinHeight = 90.f;
		DropDown.MaxHeight = 350.f;
		DropDown.MinDepth = 0.f;
		DropDown.MaxDepth = 100000.f;
		DropDown.MaxApproachDistance = 50.f;
		DropDown.bRequiresBackFloor = true;
		DropDown.bAllowedInAir = false;
		DropDown.FallbackDuration = 0.35f;
	}
}

const FAVTraversalActionConfig* UAVTraversalDefinition::FindMatchingAction(EAVTraversalType Type, float Height, float Depth, bool bHasBackFloor, float Tolerance) const
{
	if (Type == EAVTraversalType::None)
	{
		return nullptr;
	}

	const float Tol = FMath::Max(0.f, Tolerance);
	for (const FAVTraversalActionConfig& Action : Actions)
	{
		if (Action.Type != Type)
		{
			continue;
		}
		if (Height < Action.MinHeight - Tol || Height > Action.MaxHeight + Tol)
		{
			continue;
		}
		if (Depth < Action.MinDepth - Tol || Depth > Action.MaxDepth + Tol)
		{
			continue;
		}
		if (Action.bRequiresBackFloor && !bHasBackFloor)
		{
			continue;
		}
		return &Action;
	}
	return nullptr;
}

bool UAVTraversalDefinition::GetWallHeightRange(float& OutMin, float& OutMax) const
{
	bool bFound = false;
	OutMin = TNumericLimits<float>::Max();
	OutMax = 0.f;
	for (const FAVTraversalActionConfig& Action : Actions)
	{
		if (Action.Type == EAVTraversalType::Vault || Action.Type == EAVTraversalType::MantleLow || Action.Type == EAVTraversalType::MantleHigh)
		{
			OutMin = FMath::Min(OutMin, Action.MinHeight);
			OutMax = FMath::Max(OutMax, Action.MaxHeight);
			bFound = true;
		}
	}
	if (!bFound)
	{
		OutMin = 0.f;
	}
	return bFound && OutMax > OutMin;
}

bool UAVTraversalDefinition::GetDropHeightRange(float& OutMin, float& OutMax) const
{
	bool bFound = false;
	OutMin = TNumericLimits<float>::Max();
	OutMax = 0.f;
	for (const FAVTraversalActionConfig& Action : Actions)
	{
		if (Action.Type == EAVTraversalType::DropDown)
		{
			OutMin = FMath::Min(OutMin, Action.MinHeight);
			OutMax = FMath::Max(OutMax, Action.MaxHeight);
			bFound = true;
		}
	}
	if (!bFound)
	{
		OutMin = 0.f;
	}
	return bFound && OutMax > OutMin;
}
