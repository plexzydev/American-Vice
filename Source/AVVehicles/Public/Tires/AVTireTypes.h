// American Vice - tipos del modelo de neumaticos (P01).
// Curva tipo Pacejka simplificada, grip por superficie y estado por rueda (solo lectura para otros paquetes).

#pragma once

#include "CoreMinimal.h"
#include "AVCoreTypes.h"
#include "AVTireTypes.generated.h"

/**
 * Curva "formula magica" simplificada: D * sin(C * atan(B*x - E*(B*x - atan(B*x)))).
 * Longitudinal: x = slip ratio. Lateral: x = angulo de deriva en radianes.
 * D escala el pico (1 = grip nominal), B la rigidez inicial, C la forma, E la curvatura cerca del pico.
 */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVPacejkaCurve
{
	GENERATED_BODY()

	/** Rigidez (pendiente inicial). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.1", UIMin = "1.0", UIMax = "30.0"))
	float B = 10.f;

	/** Forma: >1.5 cae mas despues del pico (mas "nervioso"), ~1.3 casi plano (mas arcade). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float C = 1.9f;

	/** Pico relativo (1 = grip nominal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float D = 1.f;

	/** Curvatura cerca del pico (<= 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMax = "1.0", UIMin = "-2.0"))
	float E = 0.97f;

	FAVPacejkaCurve() = default;
	FAVPacejkaCurve(float InB, float InC, float InD, float InE) : B(InB), C(InC), D(InD), E(InE) {}

	/** Valor de la curva (simetrica: el signo sigue al slip). */
	float Evaluate(float Slip) const;

	/** Slip absoluto (en [0, MaxSlip]) donde la curva alcanza su maximo. Muestreo, usar solo al inicializar. */
	float FindPeakSlip(float MaxSlip, int32 NumSamples = 256) const;

	/** 1 antes del pico; despues del pico, valor/valor_pico (perdida de grip al deslizar). */
	float EvaluateFalloff(float AbsSlip, float PeakSlip, float PeakValue) const;

	/** Defaults recomendados del juego (pico ~0.13 slip ratio, ~70% bloqueado). */
	static FAVPacejkaCurve MakeDefaultLongitudinal() { return FAVPacejkaCurve(12.f, 1.65f, 1.f, 0.2f); }

	/** Defaults recomendados del juego (pico ~8.7 grados, ~80% de lado). */
	static FAVPacejkaCurve MakeDefaultLateral() { return FAVPacejkaCurve(10.f, 1.5f, 1.f, -0.4f); }
};

/** Grip de una superficie. El mojado se interpola con la humedad global (UAVEnvironmentSubsystem). */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVSurfaceGrip
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float LongitudinalGrip = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.0", UIMax = "2.0"))
	float LateralGrip = 1.f;

	/** Coeficiente de rodadura (desaceleracion = coef * g). Pasto/arena frenan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.0", UIMax = "0.3"))
	float RollingResistance = 0.f;

	/** Multiplicador de grip con humedad 1 (empapado). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tire", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float WetGripMultiplier = 0.75f;

	FAVSurfaceGrip() = default;
	FAVSurfaceGrip(float InLong, float InLat, float InRolling, float InWet)
		: LongitudinalGrip(InLong), LateralGrip(InLat), RollingResistance(InRolling), WetGripMultiplier(InWet) {}
};

/** Estado calculado de una rueda (lo leen asistencias P03, telemetria, efectos de humo/marcas). */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVTireWheelState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	int32 WheelIndex = -1;

	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	bool bInContact = false;

	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	EAVSurfaceType Surface = EAVSurfaceType::Default;

	/** (vel. rueda - vel. suelo) / vel. suelo. >0 patina acelerando, -1 bloqueada. */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float SlipRatio = 0.f;

	/** Angulo de deriva absoluto en grados. */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float SlipAngleDeg = 0.f;

	/** Factor comun de grip aplicado (superficie mojada, carga, eje, pinchazo, perdida progresiva). */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float GripFactor = 1.f;

	/** Fuerza del resorte de suspension (unidades de Chaos). */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float NormalLoad = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	bool bSkidding = false;

	/** Grip longitudinal final (GripFactor * superficie). */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float LongitudinalGrip = 1.f;

	/** Grip lateral final (GripFactor * superficie * freno de mano/derrape). */
	UPROPERTY(BlueprintReadOnly, Category = "Tire")
	float LateralGrip = 1.f;
};

/** Valores por defecto compartidos entre UAVTireDefinition y UAVVehicleWheel (una sola fuente). */
namespace AVTireDefaults
{
	inline constexpr float FrictionForceMultiplier = 3.0f;
	inline constexpr float CorneringStiffness = 1000.0f;
	inline constexpr float SideSlipModifier = 1.0f;   // 1 = sin corte brusco; la perdida la hace el modelo progresivo
	inline constexpr float SlipThreshold = 50.0f;     // cm/s
	inline constexpr float SkidThreshold = 50.0f;     // cm/s
	inline constexpr float LateralSlipGraphMaxAngleDeg = 40.0f;
	inline constexpr int32 LateralSlipGraphNumKeys = 21;
}
