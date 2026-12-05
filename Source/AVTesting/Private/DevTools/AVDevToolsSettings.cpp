// American Vice - P18: defaults de los ajustes de herramientas de desarrollo.

#include "DevTools/AVDevToolsSettings.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"

UAVDevToolsSettings::UAVDevToolsSettings()
{
	// Mapas de prueba de P19 (Tools/Unreal/TestMaps/create_test_maps.py).
	MapAliases.Add(TEXT("drivetrack"), TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/AV/TestMaps/L_AV_DriveTrack.L_AV_DriveTrack"))));
	MapAliases.Add(TEXT("fallfield"), TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/AV/TestMaps/L_AV_FallField.L_AV_FallField"))));
	MapAliases.Add(TEXT("destruction"), TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/AV/TestMaps/L_AV_DestructionZone.L_AV_DestructionZone"))));
	MapAliases.Add(TEXT("animroom"), TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/AV/TestMaps/L_AV_AnimRoom.L_AV_AnimRoom"))));

	// Auto de prueba (lo crea el usuario o create_test_content.py de P19).
	VehicleClasses.Add(TEXT("testcar"), TSoftClassPtr<APawn>(FSoftObjectPath(TEXT("/Game/AV/Vehicles/TestCar/BP_AV_TestCar.BP_AV_TestCar_C"))));
}
