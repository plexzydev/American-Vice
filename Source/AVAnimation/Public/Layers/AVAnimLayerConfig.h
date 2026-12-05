// American Vice - tuning de las capas de animacion (P11): cuerpo superior al apuntar y aditivas
// (respirar, cansancio, herida). Lo lee UAVLayerAnimInstance.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVAnimLayerConfig.generated.h"

class UAnimSequence;

UCLASS(BlueprintType)
class AVANIMATION_API UAVAnimLayerConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Devuelve Override o, si es nulo, el CDO (defaults de codigo). Nunca nullptr. */
	static const UAVAnimLayerConfig* Resolve(const UAVAnimLayerConfig* Override);

	// ---- Cuerpo superior ----

	/** Hueso raiz del cuerpo superior (Layered Blend Per Bone del AnimBP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UpperBody")
	FName UpperBodyRootBone = TEXT("spine_01");

	/** Peso del cuerpo superior separado mientras apunta (apuntar mientras corre). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UpperBody", meta = (ClampMin = "0", ClampMax = "1"))
	float AimUpperBodyWeight = 1.f;

	/** Velocidad de mezcla del peso del cuerpo superior. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UpperBody", meta = (ClampMin = "0"))
	float UpperBodyBlendSpeed = 12.f;

	// ---- Aditivas ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Additives")
	TSoftObjectPtr<UAnimSequence> BreathingAdditive;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Additives")
	TSoftObjectPtr<UAnimSequence> FatigueAdditive;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Additives")
	TSoftObjectPtr<UAnimSequence> WoundedAdditive;

	/** Cansancio ganado por segundo de sprint (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fatigue", meta = (ClampMin = "0"))
	float FatigueBuildUpRate = 0.15f;

	/** Cansancio recuperado por segundo sin sprint (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fatigue", meta = (ClampMin = "0"))
	float FatigueRecoverRate = 0.1f;

	/** Ademas del sprint, el trote suma esta fraccion del ritmo de cansancio (0 = solo sprint). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fatigue", meta = (ClampMin = "0", ClampMax = "1"))
	float JogFatigueScale = 0.f;

	/** Peso de respiracion quieto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breathing", meta = (ClampMin = "0", ClampMax = "1"))
	float IdleBreathingAlpha = 1.f;

	/** Peso de respiracion a velocidad completa (la locomocion ya mueve el torso). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breathing", meta = (ClampMin = "0", ClampMax = "1"))
	float MovingBreathingAlpha = 0.25f;

	/** Velocidad horizontal (cm/s) a la que se usa MovingBreathingAlpha. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breathing", meta = (ClampMin = "1"))
	float BreathingFullSpeed = 450.f;

	/** Cuanto aumenta la respiracion con el cansancio (se suma, se limita a 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breathing", meta = (ClampMin = "0", ClampMax = "1"))
	float FatigueBreathingBoost = 0.5f;

	/** WoundedAmount por debajo de esto no muestra la aditiva de herida. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wounded", meta = (ClampMin = "0", ClampMax = "0.99"))
	float WoundedAlphaThreshold = 0.f;

	/** Velocidad de mezcla de los alpha aditivos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Additives", meta = (ClampMin = "0"))
	float AdditiveAlphaInterpSpeed = 4.f;

	/** Cargar las aditivas en asincrono al inicializar (si no, carga sincronica). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Additives")
	bool bLoadAdditivesAsync = true;
};
