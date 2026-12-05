// American Vice - datos de entrar/salir de vehiculos (P13).

#include "VehicleInteraction/AVVehicleEntryDefinition.h"
#include "Animation/AnimMontage.h"

UAVVehicleEntryDefinition::UAVVehicleEntryDefinition()
{
	// Los autos de Chaos usan el perfil "Vehicle"; PhysicsBody cubre vehiculos con perfiles custom.
	SearchObjectChannels.Add(ECC_Vehicle);
	SearchObjectChannels.Add(ECC_PhysicsBody);
}

const FAVVehicleClassEntryAnims* UAVVehicleEntryDefinition::FindClassAnims(EAVVehicleClass VehicleClass) const
{
	if (const FAVVehicleClassEntryAnims* Found = Anims.Find(VehicleClass))
	{
		return Found;
	}
	return Anims.Find(EAVVehicleClass::Compact);
}

TSoftObjectPtr<UAnimMontage> UAVVehicleEntryDefinition::GetMontageForState(EAVVehicleClass VehicleClass, EAVVehicleSide Side, EAVCharacterVehicleState State) const
{
	const FAVVehicleClassEntryAnims* ClassAnims = FindClassAnims(VehicleClass);
	if (!ClassAnims)
	{
		return TSoftObjectPtr<UAnimMontage>();
	}

	const FAVVehicleEntryAnims& SideAnims = (Side == EAVVehicleSide::Right) ? ClassAnims->Right : ClassAnims->Left;
	switch (State)
	{
	case EAVCharacterVehicleState::OpeningDoor: return SideAnims.OpenDoor;
	case EAVCharacterVehicleState::Jacking:     return SideAnims.JackDriver;
	case EAVCharacterVehicleState::Entering:    return SideAnims.Enter;
	case EAVCharacterVehicleState::Exiting:     return SideAnims.Exit;
	case EAVCharacterVehicleState::BeingJacked: return SideAnims.BeingJacked;
	case EAVCharacterVehicleState::JumpingOut:  return SideAnims.JumpOut;
	default:                                    return TSoftObjectPtr<UAnimMontage>();
	}
}

FVector UAVVehicleEntryDefinition::GetSeatedRootOffset(EAVVehicleClass VehicleClass) const
{
	const FAVVehicleClassEntryAnims* ClassAnims = FindClassAnims(VehicleClass);
	return ClassAnims ? ClassAnims->SeatedRootOffset : FVector::ZeroVector;
}

void UAVVehicleEntryDefinition::GatherMontagePaths(TArray<FSoftObjectPath>& OutPaths) const
{
	auto AddPath = [&OutPaths](const TSoftObjectPtr<UAnimMontage>& Montage)
	{
		if (!Montage.IsNull())
		{
			OutPaths.AddUnique(Montage.ToSoftObjectPath());
		}
	};

	auto AddSide = [&AddPath](const FAVVehicleEntryAnims& Side)
	{
		AddPath(Side.OpenDoor);
		AddPath(Side.Enter);
		AddPath(Side.Exit);
		AddPath(Side.JackDriver);
		AddPath(Side.BeingJacked);
		AddPath(Side.JumpOut);
	};

	for (const TPair<EAVVehicleClass, FAVVehicleClassEntryAnims>& Pair : Anims)
	{
		AddSide(Pair.Value.Left);
		AddSide(Pair.Value.Right);
	}
}
