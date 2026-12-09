// American Vice - ayudas de editor para el contenido de prueba (P19). Las llama Tools/Unreal/TestMaps/create_test_content.py.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AVTestContentLibrary.generated.h"

class USkeletalMesh;

UCLASS()
class AVTESTING_API UAVTestContentLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Rehace el PhysicsAsset de la malla como chasis de vehiculo: UN solo cuerpo (caja) en ChassisBone y sin constraints.
	 * Chaos Vehicles simula solo el cuerpo raiz; las ruedas son raycasts, asi que no deben tener cuerpo propio.
	 * (El importador FBX genera un ragdoll de varios cuerpos unidos por constraints.)
	 * BoxCenter/BoxExtent en cm, en espacio de componente (X adelante, Z arriba), aunque el hueso este rotado. Solo editor.
	 * Devuelve false si no pudo.
	 */
	UFUNCTION(BlueprintCallable, Category = "AV|Tests|Content")
	static bool BuildVehicleChassisPhysics(USkeletalMesh* Mesh, FName ChassisBone, FVector BoxCenter, FVector BoxExtent);
};
