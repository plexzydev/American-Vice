// American Vice - utilidades de impacto compartidas. Propiedad: arquitecto.
// Punto UNICO de entrada para aplicar impactos: UAVImpactLibrary::ApplyImpactToActor (solo servidor).

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AVImpactTypes.h"
#include "AVImpactLibrary.generated.h"

class AActor;
class IAVRagdollInterface;
class IAVVehicleInterface;
class IAVVehicleOccupantInterface;
struct FHitResult;

UCLASS()
class AVCORE_API UAVImpactLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * [Autoridad] Aplica un impacto a un actor:
	 *  1) IAVDamageable::ApplyImpact en el actor y en todos sus componentes que la implementen (si CanReceiveDamage).
	 *  2) IAVImpactReceiver::ReceiveImpact en el actor y componentes (si CanReactToImpact), con el resultado acumulado.
	 * En clientes no hace nada y devuelve bHandled=false. Completa ServerTime si viene en 0.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Impact")
	static FAVDamageResult ApplyImpactToActor(AActor* Target, const FAVImpactEvent& Event);

	/** Crea un evento desde un FHitResult (bala, golpe). Direction se normaliza. */
	UFUNCTION(BlueprintPure, Category = "AV|Impact")
	static FAVImpactEvent MakeImpactFromHit(EAVImpactType Type, const FHitResult& Hit, const FVector& Direction,
		float Damage, float Impulse, AActor* Instigator, AActor* Causer, EAVCaliber Caliber = EAVCaliber::None);

	/** Zona del cuerpo por nombre de hueso del esqueleto SK_Mannequin (heuristica por defecto; P06 puede sobreescribir por datos). */
	UFUNCTION(BlueprintPure, Category = "AV|Impact")
	static EAVBodyZone GetDefaultBodyZoneForBone(FName BoneName);

	/** Cadena del ragdoll que corresponde a una zona. */
	UFUNCTION(BlueprintPure, Category = "AV|Impact")
	static EAVBodyChain GetBodyChainForZone(EAVBodyZone Zone);

	/** Zona de vehiculo desde una direccion LOCAL del vehiculo (punto de impacto - centro, en espacio local). */
	UFUNCTION(BlueprintPure, Category = "AV|Impact")
	static EAVVehicleZone GetVehicleZoneFromLocalDirection(const FVector& LocalDirection, float RoofDotThreshold = 0.7f);

	// ---- Busqueda de interfaces en actor o componentes (C++) ----
	static IAVRagdollInterface* FindRagdoll(const AActor* Actor);
	static IAVVehicleOccupantInterface* FindVehicleOccupant(const AActor* Actor);
	static IAVVehicleInterface* FindVehicle(AActor* Actor);
};
