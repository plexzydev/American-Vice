// American Vice - camara en tercera persona por encima del hombro (P11).
// Calcula la vista en GetCameraView (sin spring arm): contexto (override > ragdoll > vehiculo > apuntando > interior > calle),
// perfil mezclado, pivote con lag, hombro, auto-alineado en vehiculo y colision por sphere sweep propia.
// Cosmetico y local: NADA replicado. Solo calcula cuando es la vista activa (camera manager local, o el CalcCamera del
// vehiculo de P03 cuando el personaje conduce; lo busca por el tag FAVAnimNames::CameraComponentTag). Sin tick.

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "Camera/AVCameraTypes.h"
#include "AVCameraComponent.generated.h"

class UAVCameraConfig;
class AController;
class APawn;
class UPrimitiveComponent;

UCLASS(Blueprintable, ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVANIMATION_API UAVCameraComponent : public UCameraComponent
{
	GENERATED_BODY()

public:
	/** Agrega el tag FAVAnimNames::CameraComponentTag; bUsePawnControlRotation = false. */
	UAVCameraComponent(const FObjectInitializer& ObjectInitializer);

	//~ UActorComponent / UCameraComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** Calcula pivote + perfil mezclado + colision. Seguro de llamar mas de una vez por frame (la segunda no avanza estado). */
	virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;
	//~

	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	void ToggleShoulder();

	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	void SetShoulder(EAVCameraShoulder NewShoulder);

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	EAVCameraShoulder GetShoulder() const { return Shoulder; }

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	EAVCameraContext GetCurrentContext() const { return CurrentContext; }

	/** Fuerza un contexto (cinematicas / pruebas / P18). */
	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	void SetContextOverride(EAVCameraContext Context);

	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	void ClearContextOverride();

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	bool HasContextOverride() const { return bHasContextOverride; }

	/**
	 * Origen para traces de apuntado (armas futuras): punto del hombro (pivote + offset de hombro, sin brazo)
	 * del ultimo calculo. Si la camara nunca calculo, la ubicacion de vista del dueno.
	 */
	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	FVector GetAimPivotLocation() const;

	/** Ultima vista calculada (mundo). */
	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	FVector GetLastViewLocation() const { return LastViewLocation; }

	UFUNCTION(BlueprintPure, Category = "AV|Camera")
	FRotator GetLastViewRotation() const { return LastViewRotation; }

	/** Corta mezclas y lag en el proximo calculo (respawn, teletransporte). */
	UFUNCTION(BlueprintCallable, Category = "AV|Camera")
	void ResetCameraState();

	/** Config efectivo (Config o CDO con defaults). Nunca nullptr. */
	const UAVCameraConfig* GetEffectiveConfig() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Camera")
	TObjectPtr<UAVCameraConfig> Config;

protected:
	/** Contexto segun el estado del dueno (sin override). */
	EAVCameraContext EvaluateContext(const UAVCameraConfig& Cfg, double TimeSeconds, bool bAdvanceState);

	/** Contexto base calle/interior (volumen o trace al techo), evaluado cada InteriorCheckInterval. */
	void UpdateEnvironmentContext(const UAVCameraConfig& Cfg, double TimeSeconds);

	/** Perfil del contexto con overrides por vehiculo aplicados. */
	FAVCameraProfile BuildTargetProfile(const UAVCameraConfig& Cfg, EAVCameraContext Context) const;

	/** Origen del pivote (sin PivotOffset) para un contexto. */
	FVector ComputePivotOrigin(const UAVCameraConfig& Cfg, EAVCameraContext Context) const;

	/** Controlador cuya rotacion usa la vista (personaje o, si conduce, el del vehiculo). */
	AController* ResolveViewController() const;

	AActor* GetCurrentVehicleActor() const;
	float GetCurrentVehicleSpeedKmh(FVector* OutVelocity) const;

	void UpdateOwnerVisibility(bool bHide);

	// ---- Estado (todo local, nada replicado) ----

	EAVCameraContext CurrentContext = EAVCameraContext::Street;
	EAVCameraContext PreviousContext = EAVCameraContext::Street;
	EAVCameraContext OverrideContext = EAVCameraContext::Street;
	bool bHasContextOverride = false;

	/** Perfil mezclado actual y punto de partida de la mezcla. */
	FAVCameraProfile BlendedProfile;
	FAVCameraProfile BlendFromProfile;
	float BlendElapsed = 0.f;
	float BlendDuration = 0.f;

	/** Hombro: valor lineal -1 (izq) .. 1 (der) que se mueve hacia el objetivo. */
	EAVCameraShoulder Shoulder = EAVCameraShoulder::Right;
	float ShoulderSideLinear = 1.f;

	/** Pivote con lag. */
	FVector LaggedPivot = FVector::ZeroVector;

	/** Fraccion del brazo libre de colision (1 = sin colision). */
	float CollisionFraction = 1.f;

	/** Agachado suavizado 0..1. */
	float CrouchAlpha = 0.f;

	/** Bonus por velocidad suavizado 0..1. */
	float SpeedBonusAlpha = 0.f;

	/** Auto-alineado: tiempo sin input de mirar. */
	float LookIdleTime = 0.f;
	FRotator LastObservedControlRotation = FRotator::ZeroRotator;
	bool bHasObservedControlRotation = false;

	/** Contexto de entorno (calle/interior) cacheado entre chequeos. */
	EAVCameraContext EnvironmentContext = EAVCameraContext::Street;
	EAVCameraContext PendingEnvironmentContext = EAVCameraContext::Street;
	int32 PendingEnvironmentCount = 0;
	double LastEnvironmentCheckTime = -1000.0;

	/** Ultimos valores calculados. */
	FVector LastViewLocation = FVector::ZeroVector;
	FRotator LastViewRotation = FRotator::ZeroRotator;
	FVector LastAimPivot = FVector::ZeroVector;
	bool bHasComputedView = false;
	uint64 LastUpdateFrame = 0;

	/** Malla del dueno oculta para el jugador local (camara muy cerca). */
	TWeakObjectPtr<UPrimitiveComponent> HiddenOwnerMesh;
	bool bOwnerHidden = false;

	bool bWarnedMissingConfig = false;
};
