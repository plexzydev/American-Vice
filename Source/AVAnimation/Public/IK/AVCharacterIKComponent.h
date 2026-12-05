// American Vice - IK del personaje (P11): pies sobre terreno + pelvis, manos (volante, armas, puertas), mirada con limites
// y angulos de apuntado. Todo cosmetico y local (nada replicado): cada maquina calcula el IK de los personajes que ve.
// Se apaga en servidor dedicado, lejos de la camara local o si la malla no se renderiza.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UObject/WeakInterfacePtr.h"
#include "IK/AVIKTypes.h"
#include "AVCharacterIKComponent.generated.h"

class UAVIKConfig;
class ACharacter;
class USkeletalMeshComponent;
class USceneComponent;
class IAVVehicleOccupantInterface;
class IAVRagdollInterface;

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVANIMATION_API UAVCharacterIKComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVCharacterIKComponent(const FObjectInitializer& ObjectInitializer);

	//~ UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	//~

	/** Datos de IK del ultimo tick (game thread). P10 lo copia cada frame en NativeUpdateAnimation. */
	const FAVIKAnimData& GetIKAnimData() const { return IKData; }

	/** Copia para Blueprint. */
	UFUNCTION(BlueprintPure, Category = "AV|IK", meta = (DisplayName = "Get IK Anim Data"))
	FAVIKAnimData GetIKAnimDataCopy() const { return IKData; }

	/** Mirar hacia un punto en mundo (local; para que lo vean todos, llamarlo en cada maquina desde estado replicado). */
	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void SetLookAtTarget(FVector WorldLocation, float Alpha = 1.f);

	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void ClearLookAtTarget();

	/** Objetivo de mano fijo en mundo (armas, manija de puerta - P13). Alpha 0..1. */
	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void SetHandIKTarget(bool bLeftHand, const FTransform& WorldTarget, float Alpha);

	/**
	 * Objetivo de mano que sigue a un componente/socket cada tick (ej. mano izquierda en el guardamanos del arma).
	 * RelativeOffset se aplica en el espacio del socket.
	 */
	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void SetHandIKTargetAttached(bool bLeftHand, USceneComponent* Component, FName SocketName, const FTransform& RelativeOffset, float Alpha);

	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void ClearHandIKTarget(bool bLeftHand);

	UFUNCTION(BlueprintCallable, Category = "AV|IK")
	void SetFootIKEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "AV|IK")
	bool IsFootIKEnabled() const { return bFootIKEnabled; }

	/** true si el componente esta calculando (visible y cerca de la camara local). */
	UFUNCTION(BlueprintPure, Category = "AV|IK")
	bool IsIKRelevant() const { return bIsRelevant; }

	/** Config efectivo (Config o defaults de codigo). Nunca nullptr. */
	const UAVIKConfig* GetEffectiveConfig() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|IK")
	TObjectPtr<UAVIKConfig> Config;

protected:
	/** Estado de un objetivo de mano explicito. */
	struct FHandRequest
	{
		bool bActive = false;
		bool bAttached = false;
		FTransform WorldTarget = FTransform::Identity;
		TWeakObjectPtr<USceneComponent> Component;
		FName SocketName = NAME_None;
		FTransform RelativeOffset = FTransform::Identity;
		float Alpha = 0.f;
	};

	/** Estado interno de un pie (valores suavizados y objetivo del ultimo trace). */
	struct FFootState
	{
		float TargetOffsetZ = 0.f;
		FRotator TargetRotation = FRotator::ZeroRotator;
		bool bHasHit = false;
		float CurrentOffsetZ = 0.f;
		FRotator CurrentRotation = FRotator::ZeroRotator;
		float Alpha = 0.f;
	};

	void CacheOwnerReferences();
	bool ComputeRelevance(const UAVIKConfig& Cfg) const;
	void SetRelevant(bool bNewRelevant, const UAVIKConfig& Cfg);
	void ResetIKState();

	void UpdateAim();
	void UpdateFeet(float DeltaTime, const UAVIKConfig& Cfg, bool bInVehicle, bool bInRagdoll);
	void TraceFoot(const UAVIKConfig& Cfg, FName FootBone, double CapsuleBottomZ, FFootState& Foot) const;
	void UpdateLookAt(float DeltaTime, const UAVIKConfig& Cfg, bool bInRagdoll);
	void UpdateHands(float DeltaTime, const UAVIKConfig& Cfg, bool bInRagdoll);
	void UpdateHand(float DeltaTime, const UAVIKConfig& Cfg, const FHandRequest& Request, bool bHasDriverTarget,
		const FTransform& DriverTarget, bool bInRagdoll, FTransform& InOutTarget, float& InOutAlpha) const;
	float GetFootCurveWeight(FName CurveName) const;

	/** Datos publicados para el AnimBP. */
	FAVIKAnimData IKData;

	FFootState LeftFoot;
	FFootState RightFoot;
	float PelvisOffsetZ = 0.f;
	float TraceTimeAccumulator = 0.f;

	FHandRequest LeftHandRequest;
	FHandRequest RightHandRequest;

	bool bHasLookAtTarget = false;
	FVector LookAtTargetLocation = FVector::ZeroVector;
	float LookAtRequestedAlpha = 0.f;

	bool bFootIKEnabled = true;
	bool bIsRelevant = false;
	bool bHasValidLookAtLocation = false;

	TWeakObjectPtr<ACharacter> CachedCharacter;
	TWeakObjectPtr<USkeletalMeshComponent> CachedMesh;
	TWeakInterfacePtr<IAVVehicleOccupantInterface> CachedOccupant;
	TWeakInterfacePtr<IAVRagdollInterface> CachedRagdoll;

	/** Cache de existencia de huesos (evita consultar sockets inexistentes). */
	bool bHasLeftFootBone = false;
	bool bHasRightFootBone = false;
	bool bHasHeadBone = false;
};
