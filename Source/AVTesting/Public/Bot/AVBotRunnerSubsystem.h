// American Vice - P17 Jugador bot: ejecuta UAVBotSequence sobre un jugador LOCAL inyectando entradas de Enhanced Input
// (las mismas acciones de UAVInputConfig que usa un jugador real). No llama funciones internas para actuar: el personaje
// (P10) y el vehiculo (P03) reciben la entrada igual que de teclado/gamepad, y la red la replica por el camino normal
// (movimiento del personaje / entrada de Chaos -> servidor con autoridad). Para leer condiciones usa solo interfaces de AVCore.
// Red: corre en la maquina que tiene el PlayerController local (cliente o listen server); en servidor dedicado no hay jugador local.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Bot/AVBotTypes.h"
#include "Input/AVInputConfig.h"
#include "AVBotRunnerSubsystem.generated.h"

class APawn;
class AActor;
class APlayerController;
class UInputAction;
class UAVBotSequence;
class UEnhancedInputLocalPlayerSubsystem;
class IAVVehicleInterface;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnBotSequenceFinished, const FAVBotRunResult&, Result);

UCLASS()
class AVTESTING_API UAVBotRunnerSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Arranca una secuencia. PlayerController nullptr = primer jugador local. Devuelve false si no pudo arrancar (ver GetLastResult). */
	UFUNCTION(BlueprintCallable, Category = "AV|Bot")
	bool StartSequence(UAVBotSequence* Sequence, APlayerController* PlayerController = nullptr);

	/** Corta la secuencia en curso y suelta todas las entradas. bMarkFailed=false la da por exitosa si no fallo antes. */
	UFUNCTION(BlueprintCallable, Category = "AV|Bot")
	void StopSequence(bool bMarkFailed = true);

	UFUNCTION(BlueprintPure, Category = "AV|Bot")
	bool IsRunning() const;

	/** Resultado parcial de la corrida en curso (bFinished=false), o el ultimo si no hay corrida. */
	UFUNCTION(BlueprintPure, Category = "AV|Bot")
	FAVBotRunResult GetCurrentResult() const;

	/** Resultado de la ultima corrida terminada. */
	UFUNCTION(BlueprintPure, Category = "AV|Bot")
	FAVBotRunResult GetLastResult() const;

	UPROPERTY(BlueprintAssignable, Category = "AV|Bot")
	FAVOnBotSequenceFinished OnSequenceFinished;

	/** Indice del paso en curso (INDEX_NONE si no corre). */
	UFUNCTION(BlueprintPure, Category = "AV|Bot")
	int32 GetCurrentStepIndex() const { return bRunning ? CurrentStepIndex : INDEX_NONE; }

	/** Atajo: subsistema del mundo del objeto dado. */
	static UAVBotRunnerSubsystem* Get(const UObject* WorldContextObject);

	// USubsystem / FTickableGameObject
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	// ---- Ciclo de pasos ----
	void BeginStep(int32 StepIndex);
	void TickStep(float DeltaTime);
	void EndStep(bool bSuccess, const FString& Message);
	void FinishRun(bool bSuccess, const FString& FailureReason);
	void WriteResultFile(const FAVBotRunResult& Result) const;

	/** Actualiza la entrada de la accion del paso. Devuelve false (y OutError) si la accion no puede ejecutarse. */
	bool UpdateAction(const FAVBotStep& Step, float DeltaTime, FString& OutError);

	// ---- Controladores ----
	void UpdateMoveToLocation(const FAVBotStep& Step, float DeltaTime);
	/** Devuelve true cuando la camara mira a la rotacion deseada dentro de ToleranceDeg. */
	bool UpdateLookTowards(const FRotator& DesiredRotation, float ToleranceDeg, float DeltaTime, bool bControlPitch);
	/** Maneja hacia Target a TargetSpeedKmh. Devuelve la distancia 2D restante (cm), o -1 si no es conductor. */
	float UpdateDriveTowards(const FVector& Target, float TargetSpeedKmh, bool bIsFinalPoint, float DeltaTime, FVector* OutLocalTarget = nullptr);
	void UpdateLookCalibration();

	// ---- Entrada (Enhanced Input) ----
	UEnhancedInputLocalPlayerSubsystem* GetInputSubsystem() const;
	/** Config de entrada del pawn controlado (la misma que bindea el pawn). */
	const UAVInputConfig* ResolveInputConfig();
	UInputAction* ResolveAction(EAVInputAction Id);
	/** Inyecta (continuo) Value en la accion. Devuelve false si la accion no esta configurada. */
	bool SetInput(EAVInputAction Id, const FVector& Value);
	void ReleaseInput(EAVInputAction Id);
	void ReleaseStepInputs(bool bKeepHeld);
	void ReleaseHeldInputs();
	void ReleaseAllInputs();
	/** Pulsacion de una accion Bool. Devuelve true cuando la pulsacion termino (ya se solto). */
	bool UpdatePulse(EAVInputAction Id, float HoldSeconds, float DeltaTime);

	// ---- Lectura de estado ----
	void RefreshTrackedActors();
	APawn* GetControlledPawn() const;
	AActor* GetCurrentVehicleActor() const;
	IAVVehicleInterface* GetCurrentVehicle() const;
	bool IsInVehicle() const;
	bool IsDriver() const;
	bool IsOnFoot() const;
	float GetCurrentSpeedKmh() const;
	float GetVehicleForwardSpeedKmh() const;
	FVector GetBodyLocation() const;
	bool EvaluateCondition(const FAVBotConditionSpec& Spec) const;
	bool EvaluateConditionRaw(const FAVBotConditionSpec& Spec) const;

	const FAVBotStep* GetCurrentStep() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UAVBotSequence> ActiveSequence;

	/** Configs de entrada usadas en la corrida (referencia fuerte para que el GC no las recolecte si vinieron de un asset). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAVInputConfig>> PinnedInputConfigs;

	/** UInputAction realmente inyectada por cada accion logica (para soltar la misma aunque cambie el pawn). */
	TMap<EAVInputAction, TWeakObjectPtr<const UInputAction>> InjectedActions;

	TWeakObjectPtr<APlayerController> PlayerControllerWeak;
	TWeakObjectPtr<APawn> TrackedCharacter;

	FAVBotTuning Tuning;
	FAVBotRunResult CurrentResult;
	FAVBotRunResult LastResult;

	bool bRunning = false;
	bool bAnyStepFailed = false;
	FString FirstFailureMessage;
	bool bPendingStepStart = false;
	int32 CurrentStepIndex = INDEX_NONE;
	float RunElapsed = 0.f;
	float StepElapsed = 0.f;

	// Estado de la accion del paso
	bool bActionComplete = false;
	bool bPulseActive = false;
	bool bPulseDone = false;
	float PulseElapsed = 0.f;
	int32 PulseFrames = 0;
	int32 RouteIndex = 0;
	float SmoothedSteer = 0.f;
	float StuckTimer = 0.f;
	FString StepNote;

	/** Acciones inyectadas por el paso actual (se sueltan al terminar el paso). */
	TSet<EAVInputAction> StepInputs;
	/** Acciones mantenidas entre pasos (bHoldAfterStep). */
	TSet<EAVInputAction> HeldInputs;
	/** Acciones que ya avisaron que no estan configuradas (un aviso por corrida). */
	TSet<EAVInputAction> WarnedMissingActions;

	// Autocalibracion de Look (grados de rotacion de control por unidad inyectada)
	FVector2D LookDegPerUnit = FVector2D(1.f, 1.f);
	FVector2D LastInjectedLook = FVector2D::ZeroVector;
	FVector2D PrevInjectedLook = FVector2D::ZeroVector;
	FRotator LastControlRotation = FRotator::ZeroRotator;
	bool bHasLookSample = false;
};
