// American Vice - base de las Linked Anim Layers (P11): cuerpo superior separado (apuntar mientras corre) y aditivas
// (respirar, cansancio, herida). Copia los datos de locomocion del UAVCharacterAnimInstance principal (P10) y el IK de
// UAVCharacterIKComponent en el game thread; deriva pesos en el hilo de animacion. Todo cosmetico y local.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "IK/AVIKTypes.h"
#include "Locomotion/AVLocomotionTypes.h"
#include "AVLayerAnimInstance.generated.h"

class UAnimSequence;
class UAVAnimLayerConfig;
class UAVCharacterIKComponent;
struct FStreamableHandle;

UCLASS(Transient, Blueprintable)
class AVANIMATION_API UAVLayerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UAVLayerAnimInstance(const FObjectInitializer& ObjectInitializer);

	// ---- Datos para el AnimBP de capas ----

	/** Copia del UAVCharacterAnimInstance principal (o derivado del dueno si no hay principal AV). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	FAVLocomotionAnimData LocomotionData;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	FAVIKAnimData IKData;

	/** Peso del cuerpo superior separado (Layered Blend Per Bone desde UpperBodyRootBone). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	float UpperBodyBlendWeight = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	float BreathingAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	float FatigueAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	float WoundedAlpha = 0.f;

	/** Nivel de cansancio crudo 0..1 (acumulado por sprint). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	float Fatigue = 0.f;

	/** Copia de UAVAnimLayerConfig::UpperBodyRootBone (informativo para el AnimBP). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	FName UpperBodyRootBone = TEXT("spine_01");

	/** Transform de la malla en mundo (copiado en game thread) para convertir objetivos de IK. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers|IK")
	FTransform MeshComponentTransform = FTransform::Identity;

	/** Objetivos de IK ya en espacio de componente (Two Bone IK / Control Rig en component space). */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers|IK")
	FTransform LeftHandTargetCS = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers|IK")
	FTransform RightHandTargetCS = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers|IK")
	FVector LookAtLocationCS = FVector::ZeroVector;

	/** true si los datos de locomocion vienen del UAVCharacterAnimInstance principal. */
	UPROPERTY(BlueprintReadOnly, Category = "AV|Layers")
	bool bHasMainInstanceData = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Layers")
	TObjectPtr<UAVAnimLayerConfig> LayerConfig;

	// ---- Aditivas cargadas (nullptr hasta que termine la carga o si no hay asset) ----

	UFUNCTION(BlueprintPure, Category = "AV|Layers", meta = (BlueprintThreadSafe))
	UAnimSequence* GetBreathingAdditive() const;

	UFUNCTION(BlueprintPure, Category = "AV|Layers", meta = (BlueprintThreadSafe))
	UAnimSequence* GetFatigueAdditive() const;

	UFUNCTION(BlueprintPure, Category = "AV|Layers", meta = (BlueprintThreadSafe))
	UAnimSequence* GetWoundedAdditive() const;

	/** true si el cuerpo superior debe ir separado (peso > 0). */
	UFUNCTION(BlueprintPure, Category = "AV|Layers", meta = (BlueprintThreadSafe))
	bool IsUpperBodyLayerActive() const { return UpperBodyBlendWeight > UE_KINDA_SMALL_NUMBER; }

	/** Fuerza el nivel de cansancio (pruebas / cheats). */
	UFUNCTION(BlueprintCallable, Category = "AV|Layers")
	void SetFatigue(float NewFatigue);

	/** Config efectivo (LayerConfig o defaults de codigo). Nunca nullptr. */
	const UAVAnimLayerConfig* GetEffectiveLayerConfig() const;

protected:
	//~ UAnimInstance
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeUninitializeAnimation() override;
	//~

	void RequestAdditiveLoad();
	void OnAdditivesLoaded();
	void CopyLocomotionFromOwnerFallback();

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedBreathingAdditive;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedFatigueAdditive;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedWoundedAdditive;

	TSharedPtr<FStreamableHandle> AdditivesLoadHandle;

	TWeakObjectPtr<UAVCharacterIKComponent> CachedIKComponent;

	/** Estado del ragdoll copiado en game thread (las capas se apagan en ragdoll). */
	bool bOwnerInRagdoll = false;
	bool bSearchedIKComponent = false;
};
