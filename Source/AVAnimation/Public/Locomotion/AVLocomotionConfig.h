// American Vice - configuracion de locomocion y Motion Matching del personaje (P10). Todo el tuning vive aca.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Locomotion/AVLocomotionTypes.h"
#include "AVLocomotionConfig.generated.h"

class UPoseSearchDatabase;

/**
 * Tuning de locomocion (velocidades del CMC, inclinacion, umbrales de paso) y Motion Matching
 * (bases de datos por estado, parametros de trayectoria). Si el personaje no tiene asset, se usa el CDO
 * de esta clase con los defaults de codigo (Warning una sola vez).
 */
UCLASS(BlueprintType)
class AVANIMATION_API UAVLocomotionConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	UAVLocomotionConfig();

	// ---- Velocidades (cm/s) ----

	/** Referencia para clasificar el paso Walk (anim). Con stick analogico suave el CMC llega a esta velocidad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0"))
	float WalkSpeed = 200.f;

	/** Velocidad base a pie (MaxWalkSpeed del CMC). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0"))
	float JogSpeed = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0"))
	float SprintSpeed = 650.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0"))
	float CrouchSpeed = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0"))
	float AimingSpeed = 250.f;

	/** Multiplicador de velocidad con WoundedAmount = 1 (interpola linealmente desde 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed", meta = (ClampMin = "0", ClampMax = "1"))
	float WoundedSpeedScale = 0.7f;

	/** Si es true, apuntar cancela el sprint. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed")
	bool bAimingBlocksSprint = true;

	/** Sprint por alternancia (true) o mantener (false). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Speed")
	bool bSprintIsToggle = false;

	// ---- Movimiento (se copia al CMC en BeginPlay) ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float MaxAcceleration = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float BrakingDecelerationWalking = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float GroundFriction = 8.f;

	/** Velocidad minima con stick analogico. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float MinAnalogWalkSpeed = 20.f;

	/** Giro hacia el movimiento (grados/s) a pie. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float RotationRateYaw = 540.f;

	/** Giro hacia la camara (grados/s) al apuntar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float AimingRotationRateYaw = 720.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float JumpZVelocity = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0", ClampMax = "1"))
	float AirControl = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float BrakingDecelerationFalling = 1500.f;

	// ---- Variables de animacion ----

	/** Inclinacion maxima al girar (grados). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0"))
	float MaxLeanAngle = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0"))
	float LeanInterpSpeed = 6.f;

	/** Grados de inclinacion por cada grado/s de giro (a JogSpeed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0"))
	float LeanPerYawRate = 0.05f;

	/** Velocidad 2D minima para considerar que se mueve (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0"))
	float MovingSpeedThreshold = 5.f;

	/** WoundedAmount desde el que se usa la base de datos Wounded. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0", ClampMax = "1"))
	float WoundedDatabaseThreshold = 0.5f;

	/** Trace de distancia al piso cuando esta en el aire (solo si la malla se renderizo recientemente o es el jugador local). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim")
	bool bTraceGroundDistanceInAir = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim", meta = (ClampMin = "0"))
	float GroundTraceDistance = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anim")
	TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_Visibility;

	// ---- Motion Matching (Pose Search) ----

	/**
	 * Base de datos por estado. Si falta una clave se usa Standing. Los nombres deben coincidir con la columna
	 * PoseSearchDatabase del catalogo (P15): ej. PSD_Standing, PSD_Crouching, PSD_Sprinting, PSD_Aiming, PSD_Wounded, PSD_InAir.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching")
	TMap<EAVLocomotionDatabaseKey, TObjectPtr<UPoseSearchDatabase>> MotionMatchingDatabases;

	/** Parametros de prediccion de trayectoria (Pose Search). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching")
	FPoseSearchTrajectoryData TrajectoryData;

	/** Segundos entre muestras de historial (<= 0: cada update). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching")
	float HistorySamplingInterval = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching", meta = (ClampMin = "0", ClampMax = "64"))
	int32 HistoryCount = 10;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching", meta = (ClampMin = "0.01"))
	float PredictionSamplingInterval = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching", meta = (ClampMin = "0", ClampMax = "64"))
	int32 PredictionCount = 8;

	/** Generar trayectoria para proxies simulados (otros jugadores). Desactivar para ahorrar CPU en servidores llenos. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching")
	bool bGenerateTrajectoryForSimulatedProxies = true;

	/** Solo generar trayectoria si la malla se renderizo en los ultimos N segundos (0 = siempre). No aplica al jugador local ni al servidor dedicado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching", meta = (ClampMin = "0"))
	float TrajectoryRequiresRenderedWithin = 0.5f;

	/** Generar trayectoria en servidor dedicado (pose del servidor mas fiel para hitboxes). Desactivar para ahorrar CPU. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MotionMatching")
	bool bGenerateTrajectoryOnDedicatedServer = true;

	// ---- API ----

	/** Base de datos para la clave (con fallback a Standing). Seguro en hilo de animacion (solo lectura). */
	UFUNCTION(BlueprintPure, Category = "AV|MotionMatching", meta = (BlueprintThreadSafe))
	UPoseSearchDatabase* FindDatabase(EAVLocomotionDatabaseKey Key, bool bFallbackToStanding = true) const;

	/** Velocidad de referencia de un paso. */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion", meta = (BlueprintThreadSafe))
	float GetGaitSpeed(EAVGait Gait) const;

	/** Paso segun velocidad 2D (puntos medios entre Walk/Jog/Sprint). */
	UFUNCTION(BlueprintPure, Category = "AV|Locomotion", meta = (BlueprintThreadSafe))
	EAVGait ClassifyGait(float Speed2D) const;

	/** Config por defecto (CDO con defaults de codigo). Loguea un Warning la primera vez. Solo game thread. */
	static UAVLocomotionConfig* GetFallbackConfig();
};
