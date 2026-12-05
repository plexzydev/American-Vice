// American Vice - definicion de neumatico (P01). DataAsset por vehiculo (y opcional por rueda via UAVVehicleWheel).
// Ubicacion sugerida: /Game/AV/Data/Tires/DA_AV_Tire_<Nombre>.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVCoreTypes.h"
#include "Tires/AVTireTypes.h"
#include "AVTireDefinition.generated.h"

class UChaosVehicleWheel;
struct FRuntimeFloatCurve;

UCLASS(BlueprintType)
class AVVEHICLES_API UAVTireDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVTireDefinition();

	// --- Curvas ---

	/** Grip longitudinal vs slip ratio. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Curves")
	FAVPacejkaCurve Longitudinal;

	/** Grip lateral vs angulo de deriva (radianes). Tambien genera el LateralSlipGraph de la rueda Chaos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Curves")
	FAVPacejkaCurve Lateral;

	// --- Superficies ---

	/** Grip por superficie. Si falta una superficie se usa la entrada Default (o grip 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	TMap<EAVSurfaceType, FAVSurfaceGrip> SurfaceGrip;

	/** Compensa la friccion del UPhysicalMaterial (que Chaos ya multiplica) para que el grip lo defina SurfaceGrip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	bool bNormalizePhysicalMaterialFriction = true;

	/** Friccion de material considerada "neutra" (default de UE = 0.7). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface", meta = (ClampMin = "0.05", EditCondition = "bNormalizePhysicalMaterialFriction"))
	float ReferenceSurfaceFriction = 0.7f;

	// --- Carga y perdida progresiva ---

	/** Cuanto baja el coeficiente de grip en ruedas muy cargadas (0 = nada). Da subviraje/sobreviraje por transferencia de peso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LoadSensitivity = 0.15f;

	/** Velocidad (1/s) a la que se pierde grip mientras la rueda desliza pasado el pico. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.0"))
	float GripLossRate = 1.5f;

	/** Velocidad (1/s) a la que se recupera el grip al volver bajo el pico. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.0"))
	float GripRecoveryRate = 2.5f;

	/** Grip minimo de la perdida progresiva mientras se desliza. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinSlidingGrip = 0.7f;

	/** Deslizamiento combinado normalizado (1 = pico) a partir del cual la rueda "derrapa" (humo/marcas). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.5"))
	float SkidSlipThreshold = 1.15f;

	/** Bajo esta velocidad no se reporta derrape. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.0"))
	float SkidMinSpeedKmh = 5.f;

	/** Velocidad minima de referencia para el slip ratio (evita valores infinitos parado). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grip", meta = (ClampMin = "0.5"))
	float MinSlipReferenceSpeedKmh = 8.f;

	// --- Ejes ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axles", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float FrontGripScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axles", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float RearGripScale = 1.f;

	/** Grip lateral trasero con freno de mano (ruedas afectadas por el freno de mano). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axles", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandbrakeRearLateralScale = 0.55f;

	// --- Derrape ---

	/** Angulo (grados) entre nariz y velocidad para considerar derrape. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "1.0", ClampMax = "80.0"))
	float DriftAngleThresholdDeg = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0"))
	float DriftMinSpeedKmh = 25.f;

	/** Grip lateral trasero mientras se derrapa (<1 sostiene el derrape). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float DriftLateralGripScale = 0.85f;

	/** Ayuda de derrape [0..1]: amortigua el giro que abre el angulo y empuja de vuelta pasado DriftAssistMaxAngleDeg. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DriftAssist = 0.5f;

	/** Angulo a partir del cual la ayuda empuja de vuelta (evita trompos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "5.0", ClampMax = "90.0"))
	float DriftAssistMaxAngleDeg = 45.f;

	/** Aceleracion de guinada por radian de exceso (1/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0"))
	float DriftAssistAngleStiffness = 6.f;

	/** Amortiguacion de la guinada que abre el angulo (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0"))
	float DriftAssistYawDamping = 2.5f;

	/** Limite de la aceleracion angular aplicada por la ayuda (grados/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drift", meta = (ClampMin = "0.0"))
	float DriftAssistMaxYawAccelDeg = 180.f;

	// --- Danio ---

	/** Escala de grip de una rueda pinchada (P03 la pasa a SetWheelGripScale). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PuncturedGripScale = 0.35f;

	// --- Parametros base de Chaos (se copian a UChaosVehicleWheel antes de crear la fisica) ---

	/** Base del multiplicador de friccion de Chaos; el modelo lo escala cada tick. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "0.0"))
	float FrictionForceMultiplier = AVTireDefaults::FrictionForceMultiplier;

	/** Rigidez lateral de Chaos (sin grafo: fuerza = angulo * rigidez). Tambien escala el grafo generado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "1.0"))
	float CorneringStiffness = AVTireDefaults::CorneringStiffness;

	/** Corte de grip de Chaos al saturar el circulo de friccion (1 = sin corte). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SideSlipModifier = AVTireDefaults::SideSlipModifier;

	/** Umbral (cm/s) de Chaos para bIsSlipping. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "0.0"))
	float SlipThreshold = AVTireDefaults::SlipThreshold;

	/** Umbral (cm/s) de Chaos para bIsSkidding. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "0.0"))
	float SkidThreshold = AVTireDefaults::SkidThreshold;

	/** Rango (grados) del LateralSlipGraph generado desde la curva Lateral. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chaos", meta = (ClampMin = "10.0", ClampMax = "90.0"))
	float LateralSlipGraphMaxAngleDeg = AVTireDefaults::LateralSlipGraphMaxAngleDeg;

	/** Grip de la superficie (o Default, o grip 1). */
	const FAVSurfaceGrip& GetSurfaceGrip(EAVSurfaceType Surface) const;

	/**
	 * Copia los parametros base a una rueda Chaos y (opcional) genera su LateralSlipGraph.
	 * Chaos lee estos valores del CDO de la clase de rueda al crear la fisica: usar en editor o antes de crear la fisica.
	 */
	void ApplyToChaosWheel(UChaosVehicleWheel* Wheel, bool bGenerateLateralSlipGraph = true) const;

	/** Genera un LateralSlipGraph de Chaos (grados -> fuerza/10000) cuya pendiente inicial = CorneringStiffness * Curve.D. */
	static void BuildLateralSlipGraph(const FAVPacejkaCurve& Curve, float InCorneringStiffness, float MaxAngleDeg, FRuntimeFloatCurve& OutGraph);

	/** Tabla de superficies por defecto del juego. */
	static TMap<EAVSurfaceType, FAVSurfaceGrip> MakeDefaultSurfaceGrip();
};
