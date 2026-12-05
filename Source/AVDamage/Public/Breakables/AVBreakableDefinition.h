// American Vice - definicion por tipo de objeto rompible (P09). Un DataAsset por tipo: poste, caja, hidrante, vidriera...

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVCoreTypes.h"
#include "Breakables/AVBreakableTypes.h"
#include "AVBreakableDefinition.generated.h"

class UStaticMesh;
class UNiagaraSystem;
class USoundBase;

UCLASS(BlueprintType)
class AVDAMAGE_API UAVBreakableDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVBreakableDefinition();

	/** Modo esperado (informativo/validacion: la clase de actor decide la implementacion). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable")
	EAVBreakableMode Mode = EAVBreakableMode::Simple;

	/** Salud antes de romperse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable", meta = (ClampMin = "0.0"))
	float MaxHealth = 50.f;

	/** Si el impulso de un impacto (kg*cm/s, ya multiplicado) supera este valor, rompe al instante. <= 0 desactiva. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable", meta = (ClampMin = "0.0"))
	float BreakImpulseThreshold = 0.f;

	/** Velocidad minima de un vehiculo (km/h) para romper el objeto al atravesarlo o chocarlo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Vehicles", meta = (ClampMin = "0.0"))
	float VehicleBreakSpeedKmh = 15.f;

	/** Multiplicador de danio/impulso por tipo de impacto. 0 = inmune a ese tipo. Sin entrada = 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable")
	TMap<EAVImpactType, float> DamageMultipliers;

	/** true: bloquea vehiculos (muros); la ruptura llega por ApplyImpact (VehicleHit de P08). false: los vehiculos lo atraviesan y lo rompen por overlap. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Vehicles")
	bool bBlockVehiclesUntilBroken = false;

	/** Solo Simple: en vez de piezas, la malla entera pasa a ser fisica (postes, senales). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Simple")
	bool bBecomeDynamicWhole = false;

	/** Solo Simple: mallas de piezas a soltar (necesitan colision simple). Vacio = copias reducidas de la malla intacta. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Simple")
	TArray<TSoftObjectPtr<UStaticMesh>> SimplePieceMeshes;

	/** Solo Simple: cuantas veces se repite la lista de piezas (respetando el limite global). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Simple", meta = (ClampMin = "1", ClampMax = "8"))
	int32 PieceCopies = 1;

	/** Solo Simple sin mallas de piezas: cantidad de copias reducidas de la malla intacta. 0 = solo ocultar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Simple", meta = (ClampMin = "0", ClampMax = "16"))
	int32 FallbackPieceCount = 4;

	/** Escala de las copias de fallback respecto de la malla intacta. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Simple", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float FallbackPieceScale = 0.35f;

	/** Escala del impulso de la causa que se transmite a las piezas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0"))
	float PieceImpulseScale = 1.f;

	/** Velocidad minima/maxima (cm/s) de las piezas al romperse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0"))
	float MinDebrisSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0"))
	float MaxDebrisSpeed = 1500.f;

	/** Masa de referencia (kg) para convertir impulso en velocidad cuando no se conoce la masa real (Geometry Collection). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.1"))
	float DebrisReferenceMassKg = 25.f;

	/** Dispersion aleatoria de la direccion (0 = todas iguales). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DebrisRandomSpread = 0.35f;

	/** Sesgo hacia arriba de la direccion de las piezas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DebrisUpwardBias = 0.25f;

	/** Giro aleatorio maximo de las piezas (grados/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris", meta = (ClampMin = "0.0"))
	float DebrisAngularSpeedDeg = 360.f;

	/** Segundos de vida de las piezas. <= 0 usa UAVBreakableSettings::DefaultDebrisLifetime. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Debris")
	float DebrisLifetime = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|FX")
	TSoftObjectPtr<UNiagaraSystem> BreakFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|FX")
	TSoftObjectPtr<USoundBase> BreakSound;

	/** Segundos hasta reponerse solo (servidor). < 0 = no se repone (solo ResetBreakable / reinicio de temporada). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable")
	float RespawnTime = -1.f;

	/** Fraccion de la velocidad que pierde un vehiculo al atravesar el objeto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breakable|Vehicles", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float VehicleSpeedLossFraction = 0.1f;

	/** Multiplicador para un tipo de impacto (1 si no esta configurado). */
	float GetDamageMultiplier(EAVImpactType Type) const;

	/** Vida efectiva de las piezas (aplica el default global si hace falta). */
	float GetEffectiveDebrisLifetime() const;
};
