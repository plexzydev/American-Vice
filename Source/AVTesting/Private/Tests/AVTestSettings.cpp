// American Vice - ajustes de pruebas automaticas (P19).

#include "Tests/AVTestSettings.h"
#include "Engine/SkeletalMesh.h"

UAVTestSettings::UAVTestSettings()
{
	// Respaldo: maniqui de la plantilla del proyecto (tiene PA_Mannequin). Reemplazar por el personaje propio cuando exista.
	FallbackCharacterMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")));
	SpecFloorMesh = FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube"));
}
