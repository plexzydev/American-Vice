// American Vice - datos de traversal (P12): acciones (alturas/profundidades/montajes) y parametros de deteccion/validacion.
// Crear en /Game/AV/Data/ (DA_AV_Traversal) y asignarlo en UAVTraversalComponent::Definition.
// Sin asset se usa el CDO con los defaults del constructor (funciona con movimiento procedural, sin montajes).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "Traversal/AVTraversalTypes.h"
#include "AVTraversalDefinition.generated.h"

UCLASS(BlueprintType)
class AVANIMATION_API UAVTraversalDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVTraversalDefinition();

	/** Acciones evaluadas EN ORDEN: gana la primera que cumple (poner Vault antes que MantleLow). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	TArray<FAVTraversalActionConfig> Actions;

	// ---- Deteccion ----

	/** Distancia del barrido frontal desde el eje de la capsula. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "10"))
	float ForwardTraceDistance = 150.f;

	/** Radio del barrido frontal. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "1"))
	float TraceRadius = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	/** |Normal.Z| maxima para considerar una superficie como pared (si no, es rampa). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "0", ClampMax = "1"))
	float MaxWallNormalZ = 0.35f;

	/** Normal.Z minima para que la parte de arriba / el piso sean pisables. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "0", ClampMax = "1"))
	float MinWalkableNormalZ = 0.7f;

	/** Producto escalar minimo entre el frente del personaje y la pared (0.5 = hasta 60 grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "-1", ClampMax = "1"))
	float MinFacingDot = 0.5f;

	/** Cuanto se mete hacia adentro del obstaculo el trace que busca la parte de arriba. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "1"))
	float LedgeInwardOffset = 10.f;

	/** Distancia maxima de sondeo de profundidad (mas profundo = sin borde trasero). cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "10"))
	float MaxDepthProbe = 120.f;

	/** Caida maxima buscada detras de una valla. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "10"))
	float MaxBackFloorDrop = 300.f;

	/** Separacion extra (ademas del radio) entre el borde trasero y el punto de aterrizaje. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "0"))
	float LandForwardOffset = 15.f;

	/** Margen vertical de las pruebas de espacio libre de la capsula. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "0"))
	float ClearanceZ = 3.f;

	/** Cuanto adelante (ademas del radio) se busca el borde para bajar. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "1"))
	float DropDownProbeForward = 40.f;

	/** Caida maxima que se sondea para DropDown. cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Detection", meta = (ClampMin = "10"))
	float DropDownMaxProbe = 500.f;

	// ---- Red ----

	/** Diferencia maxima (cm) entre lo que detecta el cliente y lo que verifica el servidor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Network", meta = (ClampMin = "0"))
	float ServerValidationTolerance = 50.f;

	/** Tiempo minimo entre traversals (anti-spam, tambien lo aplica el servidor). s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Network", meta = (ClampMin = "0"))
	float MinTimeBetweenTraversals = 0.2f;

	// ---- Ejecucion ----

	/** Sin montaje (o sin AnimInstance) mueve la capsula con root motion sources predichos por el CMC. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Execution")
	bool bUseRootMotionFallback = true;

	/** Margen sobre la duracion esperada antes de abortar por seguridad. s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Execution", meta = (ClampMin = "0.1"))
	float SafetyTimeoutMargin = 1.f;

	/** Blend out al cancelar (rechazo del servidor, interrupcion). s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Execution", meta = (ClampMin = "0"))
	float CancelBlendOutTime = 0.2f;

	/** Ignorar el componente del obstaculo en los barridos de la capsula durante el traversal (evita trabarse en el borde). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal|Execution")
	bool bIgnoreObstacleWhileTraversing = true;

	/** Primera accion configurada del tipo dado y que acepta esas medidas (nullptr si ninguna). */
	const FAVTraversalActionConfig* FindMatchingAction(EAVTraversalType Type, float Height, float Depth, bool bHasBackFloor, float Tolerance = 0.f) const;

	/** Rango de alturas de las acciones de pared (Vault/Mantle*). false si no hay ninguna. */
	bool GetWallHeightRange(float& OutMin, float& OutMax) const;

	/** Rango de caidas de las acciones DropDown. false si no hay ninguna. */
	bool GetDropHeightRange(float& OutMin, float& OutMax) const;

	/** Defaults de codigo (los usa el constructor; utiles para tests). */
	static void BuildDefaultActions(TArray<FAVTraversalActionConfig>& OutActions);
};
