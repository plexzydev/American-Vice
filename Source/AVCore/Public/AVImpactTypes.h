// American Vice - eventos de impacto y resultado de danio. Propiedad: arquitecto.
// Regla de red: el SERVIDOR crea/valida el FAVImpactEvent y lo aplica (UAVImpactLibrary::ApplyImpactToActor).
// Los receptores replican lo que necesiten (estado via propiedades, cosmetico via NetMulticast) y simulan localmente.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AVCoreTypes.h"
#include "AVImpactTypes.generated.h"

class AActor;

/** Descripcion completa de un impacto (bala, golpe, explosion, atropello...). Unidades UE (cm, kg, s). */
USTRUCT(BlueprintType)
struct AVCORE_API FAVImpactEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	EAVImpactType Type = EAVImpactType::None;

	/** Solo para Bullet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	EAVCaliber Caliber = EAVCaliber::None;

	/** Danio base antes de multiplicadores de zona del receptor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	float Damage = 0.f;

	/** Magnitud del impulso fisico (kg*cm/s). Direccion = Direction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	float Impulse = 0.f;

	/** Punto de impacto en mundo (o centro de explosion). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	FVector_NetQuantize Location = FVector_NetQuantize(0.0, 0.0, 0.0);

	/** Direccion normalizada del impulso (desde el atacante hacia el receptor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	FVector_NetQuantizeNormal Direction = FVector_NetQuantizeNormal(1.0, 0.0, 0.0);

	/** Hueso golpeado (NAME_None si no aplica). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	FName HitBone = NAME_None;

	/** Zona del cuerpo. Si es None, el receptor la resuelve desde HitBone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	EAVBodyZone BodyZone = EAVBodyZone::None;

	/** Radio (explosiones). 0 = puntual. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	float Radius = 0.f;

	/** Velocidad relativa en cm/s (atropellos, caidas, choques). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	float RelativeSpeed = 0.f;

	/** Quien causo el impacto (pawn duenio del arma o conductor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	TObjectPtr<AActor> Instigator = nullptr;

	/** Actor fisico que impacto (proyectil, vehiculo, explosivo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	TObjectPtr<AActor> Causer = nullptr;

	/** Tiempo de servidor (AGameStateBase::GetServerWorldTimeSeconds) en que ocurrio. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Impact")
	float ServerTime = 0.f;

	bool IsValid() const { return Type != EAVImpactType::None; }

	/** Vector de impulso (Direction * Impulse). */
	FVector GetImpulseVector() const { return FVector(Direction) * Impulse; }
};

/** Resultado de aplicar un impacto a un IAVDamageable. */
USTRUCT(BlueprintType)
struct AVCORE_API FAVDamageResult
{
	GENERATED_BODY()

	/** true si el receptor proceso el impacto. */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	bool bHandled = false;

	/** Danio efectivamente aplicado (tras multiplicadores). */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	float AppliedDamage = 0.f;

	/** Salud restante normalizada [0..1] del receptor (o de la zona afectada). */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	float RemainingHealthNormalized = 1.f;

	/** El impacto destruyo/mato al receptor. */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	bool bKilledOrDestroyed = false;

	/** Zona resuelta (personajes). */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	EAVBodyZone BodyZone = EAVBodyZone::None;

	/** Combina dos resultados (para actores con varios receptores). */
	void Accumulate(const FAVDamageResult& Other)
	{
		bHandled |= Other.bHandled;
		AppliedDamage += Other.AppliedDamage;
		RemainingHealthNormalized = FMath::Min(RemainingHealthNormalized, Other.RemainingHealthNormalized);
		bKilledOrDestroyed |= Other.bKilledOrDestroyed;
		if (BodyZone == EAVBodyZone::None)
		{
			BodyZone = Other.BodyZone;
		}
	}
};
