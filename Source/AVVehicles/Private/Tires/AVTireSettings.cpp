// American Vice - ajustes globales de neumaticos (P01).

#include "Tires/AVTireSettings.h"
#include "Tires/AVTireDefinition.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/Class.h"

UAVTireSettings::UAVTireSettings()
{
	// Sin mapeo por defecto: los tipos de superficie del proyecto los define el arquitecto (DefaultEngine.ini).
	// Mientras tanto, bMatchSurfaceByMaterialName resuelve materiales tipo "PM_Asphalt", "PM_Grass", etc.
}

EAVSurfaceType UAVTireSettings::ResolveSurfaceType(const UPhysicalMaterial* PhysMaterial) const
{
	if (!PhysMaterial)
	{
		return EAVSurfaceType::Default;
	}

	if (const EAVSurfaceType* Found = PhysicalSurfaceMap.Find(PhysMaterial->SurfaceType))
	{
		return *Found;
	}

	if (bMatchSurfaceByMaterialName)
	{
		const UEnum* SurfaceEnum = StaticEnum<EAVSurfaceType>();
		if (SurfaceEnum)
		{
			const FString MaterialName = PhysMaterial->GetName();
			// NumEnums incluye el _MAX oculto; se saltea Default (indice 0).
			for (int32 Index = 1; Index < SurfaceEnum->NumEnums() - 1; ++Index)
			{
				const FString SurfaceName = SurfaceEnum->GetNameStringByIndex(Index);
				if (!SurfaceName.IsEmpty() && MaterialName.Contains(SurfaceName, ESearchCase::IgnoreCase))
				{
					return static_cast<EAVSurfaceType>(SurfaceEnum->GetValueByIndex(Index));
				}
			}
		}
	}

	return EAVSurfaceType::Default;
}
