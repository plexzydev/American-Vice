// American Vice - perfil de ragdoll activo (DataAsset). Valores por defecto pensados para SK_Mannequin.
// Crear en /Game/AV/Data/ (ej. DA_AV_RagdollProfile_Default) y asignarlo al componente o en Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "ActiveRagdoll/AVRagdollTypes.h"
#include "AVRagdollProfile.generated.h"

UCLASS(BlueprintType)
class AVRAGDOLL_API UAVRagdollProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	/** El constructor llena perfiles por estado y cadenas para SK_Mannequin (un asset nuevo ya sale usable). */
	UAVRagdollProfile();

	/** Perfil de fuerzas por estado. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "States")
	TMap<EAVRagdollState, FAVRagdollStateProfile> States;

	/** Huesos raiz de cada cadena (se aplica a ese hueso y todos los de abajo). Orden de aplicacion: Torso, Head, Arms, Legs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	TMap<EAVBodyChain, FAVBoneList> ChainRootBones;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName PelvisBone = TEXT("pelvis");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bones")
	FName HeadBone = TEXT("head");

	/** Velocidad lineal de pelvis (cm/s) bajo la cual el ragdoll se considera en reposo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rest", meta = (ClampMin = "0"))
	float RestLinearSpeedThreshold = 20.f;

	// ---- Colision ----

	/** Perfil de colision de la malla durante el ragdoll completo ("Ragdoll" del motor ignora Pawn: no choca con su capsula). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collision")
	FName FullRagdollCollisionProfile = TEXT("Ragdoll");

	// ---- Velocidad heredada ----

	/** Tope de velocidad heredada al empezar el ragdoll completo (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Velocity", meta = (ClampMin = "0"))
	float MaxInheritedSpeed = 3000.f;

	// ---- Auto-proteccion (brazos adelante al caer) ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms")
	FName LeftHandBone = TEXT("hand_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms")
	FName RightHandBone = TEXT("hand_r");

	/** Hueso desde el que se calcula el objetivo de las manos (pecho). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms")
	FName ProtectiveArmsAnchorBone = TEXT("spine_03");

	/** Distancia del objetivo de las manos delante del pecho (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsReach = 55.f;

	/** Separacion lateral de cada mano respecto del eje de caida (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsSideOffset = 22.f;

	/** Cuanto se inclina el objetivo hacia el piso (0 = solo direccion de la velocidad). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsDownBias = 0.6f;

	/** Rigidez del resorte mano->objetivo (1/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsStiffness = 90.f;

	/** Amortiguacion del resorte (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsDamping = 10.f;

	/** Aceleracion maxima aplicada a cada mano (cm/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsMaxAcceleration = 4000.f;

	/** Velocidad minima de pelvis (cm/s) para activar la proteccion (quieto en el piso no protege). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Protective Arms", meta = (ClampMin = "0"))
	float ProtectiveArmsMinSpeed = 120.f;

	// ---- Balance ----

	/** Amortiguacion angular del balance (1/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance", meta = (ClampMin = "0"))
	float BalanceDamping = 6.f;

	/** Aceleracion angular maxima del balance (rad/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Balance", meta = (ClampMin = "0"))
	float BalanceMaxAngularAcceleration = 80.f;

	// ---- Capsula (servidor) ----

	/** Distancia del trace hacia abajo desde la pelvis para apoyar la capsula en el piso (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ClampMin = "0"))
	float CapsuleGroundTraceDistance = 200.f;

	/** Canal del trace de piso. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule")
	TEnumAsByte<ECollisionChannel> CapsuleGroundTraceChannel = ECC_Visibility;

	/** Cada cuantos segundos el servidor mueve la capsula a la pelvis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ClampMin = "0"))
	float CapsuleFollowInterval = 0.05f;

	/** Busca el perfil de un estado; nullptr si no existe. */
	const FAVRagdollStateProfile* FindStateProfile(EAVRagdollState State) const { return States.Find(State); }

	/** Huesos raiz de una cadena; nullptr si no hay. */
	const FAVBoneList* FindChainRoots(EAVBodyChain Chain) const { return ChainRootBones.Find(Chain); }
};
