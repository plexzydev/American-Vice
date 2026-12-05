// American Vice - tipos de asistencias de conduccion (P03).
// Las asistencias filtran la ENTRADA del conductor (lo que Chaos ya replica al servidor), asi que son seguras en red.

#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "AVVehicleAssistTypes.generated.h"

/** Asistencias individuales (no agregar valores en el medio: se usan como bits). */
UENUM(BlueprintType)
enum class EAVVehicleAssist : uint8
{
	ABS,
	TractionControl,
	Stability,
	SteeringAssist,
	AirControl
};

/** Cantidad de asistencias de EAVVehicleAssist (para mascaras de bits). */
constexpr int32 AVNumVehicleAssists = 5;

/** Configuracion de asistencias por vehiculo (vive en UAVVehicleDefinition). */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVVehicleAssistConfig
{
	GENERATED_BODY()

	FAVVehicleAssistConfig();

	// ---- ABS ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ABS")
	bool bABS = true;

	/** Slip longitudinal (abs) a partir del cual el ABS suelta el freno. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ABS", meta = (ClampMin = "0.01", UIMax = "1.0"))
	float ABSSlipThreshold = 0.2f;

	/** Frecuencia del pulso de liberacion (Hz). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ABS", meta = (ClampMin = "1.0", UIMax = "30.0"))
	float ABSPulseHz = 12.f;

	/** Freno que queda durante la fase "suelta" del pulso [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ABS", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ABSReleaseBrakeScale = 0.35f;

	/** Debajo de esta velocidad el ABS no actua (para poder frenar del todo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ABS", meta = (ClampMin = "0.0"))
	float ABSMinSpeedKmh = 8.f;

	// ---- Control de traccion ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl")
	bool bTractionControl = true;

	/** Slip (abs) de ruedas motrices a partir del cual se corta acelerador. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl", meta = (ClampMin = "0.01", UIMax = "2.0"))
	float TCSSlipThreshold = 0.25f;

	/** Fraccion maxima de acelerador que se corta [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TCSThrottleCut = 0.7f;

	/** Velocidad de entrada del corte (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl", meta = (ClampMin = "0.1"))
	float TCSEngageSpeed = 12.f;

	/** Velocidad de recuperacion del acelerador (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl", meta = (ClampMin = "0.1"))
	float TCSRecoverySpeed = 3.f;

	/** Con freno de mano el TCS no actua (permite derrapes/quemar goma). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TractionControl")
	bool bTCSOffWithHandbrake = true;

	// ---- Estabilidad (ESC simplificado por entrada) ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability")
	bool bStability = true;

	/** Ganancia del corte de acelerador ante sobreviraje. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "0.0", UIMax = "4.0"))
	float StabilityYawGain = 1.f;

	/** Angulo de deriva (grados) a partir del cual interviene. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "0.0", UIMax = "45.0"))
	float StabilitySlipAngleDeg = 12.f;

	/** Rango (grados) sobre el umbral en el que la intervencion llega al maximo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "1.0", UIMax = "60.0"))
	float StabilitySlipRangeDeg = 25.f;

	/** Velocidad de guinada (grados/s) considerada excesiva. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "10.0", UIMax = "360.0"))
	float StabilityMaxYawRateDeg = 110.f;

	/** Corte maximo de acelerador por estabilidad [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StabilityMaxThrottleCut = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability", meta = (ClampMin = "0.0"))
	float StabilityMinSpeedKmh = 25.f;

	/** Con freno de mano la estabilidad no actua (derrape intencional). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability")
	bool bStabilityOffWithHandbrake = true;

	// ---- Ayuda de direccion ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering")
	bool bSteeringAssist = true;

	/** Direccion maxima [0..1] segun velocidad (X = km/h). Se suma a la curva de Chaos (SteeringSetup). */
	UPROPERTY(EditAnywhere, Category = "Steering")
	FRuntimeFloatCurve SteeringLimitBySpeedKmh;

	/** Contravolante automatico al derrapar [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CounterSteerAssist = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = "0.0", UIMax = "45.0"))
	float CounterSteerStartAngleDeg = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = "1.0", UIMax = "90.0"))
	float CounterSteerRangeDeg = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = "0.0"))
	float CounterSteerMinSpeedKmh = 20.f;

	/** Velocidad de retorno al centro de la direccion (unidades/s). 0 = instantaneo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = "0.0", UIMax = "20.0"))
	float SteeringReturnSpeed = 4.f;

	// ---- Ayuda en el aire (via TorqueControl de Chaos: se replica como entrada) ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl")
	bool bAirControl = true;

	/** Aceleracion angular maxima de cabeceo (rad/s^2) -> TorqueControl.PitchTorqueScaling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl", meta = (ClampMin = "0.0", UIMax = "20.0"))
	float AirPitchTorque = 3.f;

	/** Aceleracion angular maxima de rolido (rad/s^2) -> TorqueControl.RollTorqueScaling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl", meta = (ClampMin = "0.0", UIMax = "20.0"))
	float AirRollTorque = 3.f;

	/** Ganancia de amortiguacion de guinada en el aire (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl", meta = (ClampMin = "0.0", UIMax = "10.0"))
	float AirYawDamping = 1.5f;

	/** Aceleracion angular maxima de guinada (rad/s^2) -> TorqueControl.YawTorqueScaling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl", meta = (ClampMin = "0.01", UIMax = "20.0"))
	float AirYawMaxAccel = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl")
	bool bInvertAirPitch = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AirControl")
	bool bInvertAirRoll = false;

	// ---- Chaos nativo ----
	/** Ademas del filtrado, activar ABS/TCS por rueda de Chaos (SetABSEnabled/SetTractionControlEnabled). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos")
	bool bUseChaosWheelABSAndTCS = false;
};
