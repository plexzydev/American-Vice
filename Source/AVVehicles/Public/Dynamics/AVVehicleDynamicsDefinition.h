// American Vice - P02: definicion de dinamica de vehiculo (suspension, masa, transferencia de peso, vuelco).
// Un asset por vehiculo (/Game/AV/Vehicles/<Nombre>/ o /Game/AV/Data/). Si falta, se usan los defaults de esta clase.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AVVehicleDynamicsDefinition.generated.h"

/** Suspension de un eje. Mismas unidades que UChaosVehicleWheel (SpringRate/Preload en N/m, recorridos en cm). */
USTRUCT(BlueprintType)
struct AVVEHICLES_API FAVAxleSuspension
{
	GENERATED_BODY()

	/** Rigidez del resorte (N/m, como UChaosVehicleWheel::SpringRate). Solo se empuja a Chaos si bApplySuspensionToChaos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0"))
	float SpringRate = 250.f;

	/** Precarga del resorte (como UChaosVehicleWheel::SpringPreload). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0"))
	float SpringPreload = 50.f;

	/** Amortiguacion normalizada [0..1] (como UChaosVehicleWheel::SuspensionDampingRatio). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DampingRatio = 0.5f;

	/** Recorrido hacia arriba desde reposo (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0"))
	float MaxRaise = 10.f;

	/** Recorrido hacia abajo desde reposo (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0"))
	float MaxDrop = 10.f;

	/**
	 * Barra antivuelco PROPIA (se suma al RollbarScaling de Chaos). Fuerza = AntiRollStiffness * (compresionIzq - compresionDer) * peso del vehiculo.
	 * Adimensional: 0 = sin barra extra, 0.3 = firme, 1 = muy rigida.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float AntiRollStiffness = 0.3f;
};

/**
 * Parametros de dinamica de un vehiculo (P02). Los usa UAVVehicleDynamicsComponent.
 * Convenciones: ejes locales del cuerpo (X adelante, Y derecha, Z arriba), distancias en cm, velocidades en cm/s salvo "Kmh".
 */
UCLASS(BlueprintType)
class AVVEHICLES_API UAVVehicleDynamicsDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	// ---------------- Centro de masa ----------------

	/** Offset base del centro de masa (local, cm). Se suma al COMNudge original del cuerpo. Negativo en Z = mas estable. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass")
	FVector BaseCenterOfMassOffset = FVector(0.f, 0.f, -15.f);

	/** Desplazamiento maximo del CoM en X (cm) con transferencia longitudinal plena (frenar -> adelante). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass")
	float LongitudinalCoMShift = 12.f;

	/** Desplazamiento maximo del CoM en Y (cm) hacia el lado cargado en curva. Negativo = hacia el interior (mas estable). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass")
	float LateralCoMShift = 4.f;

	/** Velocidad de interpolacion del CoM dinamico (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass", meta = (ClampMin = "0.1"))
	float CoMShiftInterpSpeed = 4.f;

	/** Cambio minimo (cm) para volver a aplicar el CoM (recalcular masa cuesta: se evita por tick). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass", AdvancedDisplay, meta = (ClampMin = "0.1"))
	float CoMApplyThreshold = 1.5f;

	/** Intervalo minimo (s) entre aplicaciones del CoM dinamico. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CenterOfMass", AdvancedDisplay, meta = (ClampMin = "0.02"))
	float CoMUpdateInterval = 0.1f;

	// ---------------- Transferencia de peso ----------------

	/** Escala del cabeceo extra al frenar/acelerar (0 = solo la fisica de Chaos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WeightTransfer", meta = (ClampMin = "0.0"))
	float LongitudinalWeightTransferScale = 0.5f;

	/** Escala del balanceo extra en curva (0 = solo la fisica de Chaos). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WeightTransfer", meta = (ClampMin = "0.0"))
	float LateralWeightTransferScale = 0.5f;

	/** Brazo de palanca virtual (cm) usado para el torque extra de cabeceo/balanceo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WeightTransfer", meta = (ClampMin = "0.0"))
	float WeightTransferLeverArm = 25.f;

	/** Aceleracion (en g) que corresponde a transferencia plena (+-1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WeightTransfer", meta = (ClampMin = "0.1"))
	float WeightTransferFullScaleG = 1.f;

	/** Filtro de la aceleracion medida (1/s). Mas alto = responde mas rapido pero con mas ruido. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WeightTransfer", AdvancedDisplay, meta = (ClampMin = "0.5"))
	float AccelerationFilterSpeed = 8.f;

	// ---------------- Suspension ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension")
	FAVAxleSuspension FrontSuspension;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension")
	FAVAxleSuspension RearSuspension;

	/**
	 * Si es true, InitializeDynamics empuja SpringRate/Damping/Preload/MaxRaise/MaxDrop a Chaos (SetSuspensionParams) UNA vez.
	 * OJO (Chaos 5.8): SetSuspensionParams escribe en la config compartida de la CLASE de rueda (afecta a todos los vehiculos que
	 * usan esa clase) y no recalcula la amortiguacion interna. Recomendado: false y ajustar la suspension en las clases de rueda;
	 * activarlo solo si el vehiculo tiene clases de rueda propias. AntiRollStiffness se usa siempre (fuerza propia).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension")
	bool bApplySuspensionToChaos = false;

	// ---------------- Baches ----------------

	/** Escala del impulso de rebote al comprimirse rapido una rueda (0 = sin rebote extra). Impulso = Escala * masa por rueda * velocidad de compresion extra (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bumps", meta = (ClampMin = "0.0"))
	float BumpImpulseScale = 0.25f;

	/** Impulso maximo de rebote por rueda (kg*cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bumps", meta = (ClampMin = "0.0"))
	float MaxBumpImpulse = 40000.f;

	/** Velocidad de compresion normalizada (recorridos/s) a partir de la cual se considera bache. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bumps", AdvancedDisplay, meta = (ClampMin = "0.1"))
	float BumpCompressionRateThreshold = 3.f;

	/** Tiempo minimo (s) entre rebotes de la misma rueda. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bumps", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float BumpCooldown = 0.15f;

	// ---------------- Vuelco ----------------

	/** Resistencia al vuelco [0..1+] mientras hay ruedas en el piso y el rolido es menor a RolloverAngleDeg. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", meta = (ClampMin = "0.0"))
	float RolloverResistance = 0.5f;

	/** Angulo de rolido (grados) a partir del cual se deja de resistir y el auto vuelca de forma natural. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", meta = (ClampMin = "5.0", ClampMax = "89.0"))
	float RolloverAngleDeg = 50.f;

	/** Grados por encima de RolloverAngleDeg en los que la resistencia se desvanece (evita un corte brusco). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", AdvancedDisplay, meta = (ClampMin = "1.0"))
	float RolloverFadeDeg = 10.f;

	/** Amortiguacion de la velocidad de rolido (1/s) mientras resiste el vuelco. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float RolloverDamping = 1.f;

	/** Up.Z por debajo de este valor = boca abajo (-0.2 ~ 100 grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", AdvancedDisplay, meta = (ClampMin = "-1.0", ClampMax = "0.5"))
	float UpsideDownDotThreshold = -0.2f;

	/** Up.Z por debajo de este valor (y no boca abajo) = de costado (0.45 ~ 63 grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", AdvancedDisplay, meta = (ClampMin = "0.0", ClampMax = "0.95"))
	float OnSideDotThreshold = 0.45f;

	/** Tiempo (s) volcado antes de disparar OnVehicleFlipped. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rollover", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float FlipConfirmTime = 0.5f;

	// ---------------- Auto-enderezado ----------------

	/** Auto-enderezado tras quedar volcado AutoRightDelay segundos (casi quieto). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight")
	bool bAutoRightEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", meta = (ClampMin = "0.0"))
	float AutoRightDelay = 3.f;

	/** Aceleracion angular maxima del enderezado (rad/s^2, independiente de la masa). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", meta = (ClampMin = "0.0"))
	float AutoRightTorque = 12.f;

	/** Solo se endereza por debajo de esta velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", meta = (ClampMin = "0.0"))
	float AutoRightMaxSpeedKmh = 8.f;

	/** Cambio de velocidad vertical (cm/s) al empezar a enderezar, para despegar el techo del piso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float AutoRightLiftSpeed = 220.f;

	/** Amortiguacion angular (1/s) durante el enderezado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float AutoRightDamping = 3.f;

	/** Up.Z a partir del cual se considera enderezado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", AdvancedDisplay, meta = (ClampMin = "0.5", ClampMax = "1.0"))
	float AutoRightUprightDot = 0.9f;

	/** Duracion maxima (s) de un intento de enderezado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", AdvancedDisplay, meta = (ClampMin = "0.1"))
	float AutoRightMaxDuration = 3.f;

	/** Espera (s) entre intentos de enderezado (tambien limita RequestAutoRight). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AutoRight", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float AutoRightCooldown = 2.f;

	// ---------------- Aire ----------------

	/** Amortiguacion de la velocidad angular en el aire (1/s). No reemplaza el control aereo de P03. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air", meta = (ClampMin = "0.0"))
	float AirborneAngularDamping = 0.3f;

	/** Tiempo (s) sin ruedas en contacto para considerarse en el aire. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float AirborneMinTime = 0.15f;

	/** Volcado sin ruedas y con |Vz| menor a esto (cm/s) = apoyado (no "en el aire"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air", AdvancedDisplay, meta = (ClampMin = "0.0"))
	float AirborneRestingVerticalSpeed = 60.f;

	/** Suspension del eje pedido. */
	const FAVAxleSuspension& GetAxleSuspension(bool bFront) const { return bFront ? FrontSuspension : RearSuspension; }
};
