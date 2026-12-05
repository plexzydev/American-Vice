// American Vice - tipos del danio de vehiculos (P08).

#pragma once

#include "CoreMinimal.h"
#include "AVCoreTypes.h"
#include "AVVehicleDamageTypes.generated.h"

class UStaticMesh;
class UMaterialInterface;

/** Limites duros de las mascaras replicadas. */
namespace AVVehicleDamage
{
	static constexpr int32 MaxWheels = 8;      // uint8 PuncturedWheelsMask
	static constexpr int32 MaxParts = 32;      // uint32 DetachedPartsMask
	static constexpr int32 MaxGlass = 32;      // uint32 BrokenGlassMask
	static constexpr int32 NumZones = static_cast<int32>(EAVVehicleZone::Count);
}

/** Como se deforma visualmente la carroceria. */
UENUM(BlueprintType)
enum class EAVDeformationMode : uint8
{
	None,
	MorphTargets,       // SetMorphTarget por zona (codigo puro)
	BoneDisplacement    // offsets por hueso que el AnimBP del vehiculo aplica (Transform (Modify) Bone)
};

/** Estado de fuego replicado (se guarda como uint8 en el estado de red). */
UENUM(BlueprintType)
enum class EAVVehicleFireState : uint8
{
	None,
	Smoking,     // motor muy danado
	Burning,     // en llamas: explota tras FireTimeToExplode
	Destroyed    // ya exploto (chatarra)
};

/** Configuracion de una zona de danio. */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVZoneDamageConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "1.0"))
	float MaxHealth = 100.f;

	/** Multiplicador del danio de choques (Collision/VehicleHit/Fall) en esta zona. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float CollisionDamageScale = 1.f;

	/** Multiplicador del danio de balas en esta zona. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float BulletDamageScale = 1.f;

	/** Morph targets que crecen con el danio de la zona (modo MorphTargets). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deformation")
	TArray<FName> MorphTargets;

	/** Huesos que se desplazan con el danio de la zona (modo BoneDisplacement). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deformation")
	TArray<FName> DeformBones;

	/** Desplazamiento maximo (espacio de componente, cm) con la zona en 0 de salud. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deformation")
	FVector MaxBoneDisplacement = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deformation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxMorphWeight = 1.f;
};

/** Parte que se suelta (puerta, capo, paragolpes...). */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVDetachablePartConfig
{
	GENERATED_BODY()

	/** Id unico (P03 lo compara con FAVDoorDefinition::DetachablePartId). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FName PartId = NAME_None;

	/** Hueso que se oculta al soltarse (escala 0, hijos incluidos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FName BoneName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	EAVVehicleZone Zone = EAVVehicleZone::Front;

	/** Se suelta cuando la salud normalizada de la zona baja de este valor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DetachBelowZoneHealth = 0.25f;

	/** Malla estatica con colision simple que cae como actor fisico local. Vacia = solo se oculta. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	TSoftObjectPtr<UStaticMesh> PhysicsMesh;

	/** Segundos de vida del actor suelto (<=0 usa UAVVehicleDamageSettings::DefaultPartLifetime). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	float Lifetime = 20.f;

	/** Slot de material del vehiculo que se copia a la parte (pintura). None = materiales propios de la malla. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FName InheritMaterialSlot = NAME_None;

	/** Velocidad (cm/s) que se suma hacia afuera del vehiculo al soltarse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part", meta = (ClampMin = "0.0"))
	float DetachSpeed = 250.f;

	/** Giro aleatorio maximo (grados/s) al soltarse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part", meta = (ClampMin = "0.0"))
	float DetachSpinDeg = 180.f;

	/** Se suelta tambien al explotar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	bool bDetachOnExplosion = true;
};

/** Vidrio rompible. */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVGlassConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	FName GlassId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	EAVVehicleZone Zone = EAVVehicleZone::Front;

	/** Slot de material que se reemplaza por el material roto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	FName MaterialSlotName = NAME_None;

	/** Hueso del vidrio (deteccion de balas por cercania y/o ocultar al romper). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	FName BoneName = NAME_None;

	/** Danio minimo de un impacto en la zona para romperlo (balas usan probabilidad). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass", meta = (ClampMin = "0.0"))
	float BreakDamage = 10.f;

	/** Material roto propio (vacio = UAVVehicleDamageDefinition::BrokenGlassMaterial). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	TSoftObjectPtr<UMaterialInterface> BrokenMaterial;

	/** Oculta el hueso al romperse (vidrio que desaparece). Si no hay material roto se oculta igual. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Glass")
	bool bHideBoneWhenBroken = false;
};

/** Rueda pinchable. */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVWheelDamageConfig
{
	GENERATED_BODY()

	/** Indice de rueda de Chaos (orden de UChaosWheeledVehicleMovementComponent::Wheels). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = "0", ClampMax = "7"))
	int32 WheelIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	FName WheelBone = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PunctureChancePerBullet = 0.5f;
};

/** Salud de una zona (replicada). */
USTRUCT(BlueprintType)
struct AVDAMAGE_API FAVZoneHealthState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Damage")
	EAVVehicleZone Zone = EAVVehicleZone::Front;

	UPROPERTY(BlueprintReadOnly, Category = "Damage")
	float Health = 0.f;
};

/** Estado de danio replicado completo (servidor -> clientes). Barato: cambia solo con eventos de danio. */
USTRUCT()
struct AVDAMAGE_API FAVVehicleDamageNetState
{
	GENERATED_BODY()

	/** Una entrada por zona, en el orden de EAVVehicleZone. */
	UPROPERTY()
	TArray<FAVZoneHealthState> ZoneHealth;

	/** Salud global. */
	UPROPERTY()
	float Health = 0.f;

	UPROPERTY()
	uint8 PuncturedWheelsMask = 0;

	UPROPERTY()
	uint32 DetachedPartsMask = 0;

	UPROPERTY()
	uint32 BrokenGlassMask = 0;

	UPROPERTY()
	bool bDestroyed = false;

	/** EAVVehicleFireState como uint8. */
	UPROPERTY()
	uint8 FireState = 0;

	/** Tiempo de servidor de la explosion (los clientes solo muestran el FX si es reciente). */
	UPROPERTY()
	float DestroyedServerTime = 0.f;

	/** Se incrementa en cada reparacion/reinicio: los clientes restauran visuales. */
	UPROPERTY()
	uint8 RepairCounter = 0;
};
