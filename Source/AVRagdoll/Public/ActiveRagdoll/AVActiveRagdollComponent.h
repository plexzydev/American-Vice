// American Vice - controlador de ragdoll activo (P05). Sistema propio estilo "euphoria":
// mezcla animacion y fisica por hueso con UPhysicalAnimationComponent, perfiles por estado y fuerza por cadena.
// Red: el servidor decide los estados persistentes (Falling/Unconscious/Dead/Recovering/Normal) y los replica en NetState;
// cada maquina simula su ragdoll local. HitReaction es local y cosmetico. Budget local por UAVRagdollBudgetSubsystem.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Interfaces/AVRagdollInterface.h"
#include "ActiveRagdoll/AVRagdollTypes.h"
#include "AVActiveRagdollComponent.generated.h"

class USkeletalMeshComponent;
class UPhysicalAnimationComponent;
class UAVRagdollProfile;
struct FAVRagdollStateProfile;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnRagdollStateChanged, EAVRagdollState, OldState, EAVRagdollState, NewState);

/** Modo de simulacion local (interno). */
enum class EAVRagdollSimMode : uint8
{
	None,     // animacion pura
	Partial,  // cadenas simuladas, pelvis animada
	Full      // cuerpo completo
};

/** Impulso recibido antes de que empiece la simulacion (ej. multicast de P06 antes del OnRep). */
struct FAVPendingRagdollImpulse
{
	FName BoneName;
	FVector Impulse = FVector::ZeroVector;
	float TimeLeft = 0.f;
	bool bVelocityChange = false;
};

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVRAGDOLL_API UAVActiveRagdollComponent : public UActorComponent, public IAVRagdollInterface
{
	GENERATED_BODY()

public:
	UAVActiveRagdollComponent();

	/** Engancha la malla y el componente de animacion fisica (P10 lo llama en BeginPlay). */
	UFUNCTION(BlueprintCallable, Category = "AV|Ragdoll")
	void InitializeRagdoll(USkeletalMeshComponent* InMesh, UPhysicalAnimationComponent* InPhysicalAnimation);

	// ---- IAVRagdollInterface ----
	virtual EAVRagdollState GetRagdollState() const override { return CurrentState; }
	virtual bool IsRagdollActive() const override;
	virtual bool RequestRagdollState(EAVRagdollState NewState, float Duration = -1.f) override;
	virtual void ApplyRagdollImpulse(FName BoneName, const FVector& Impulse, bool bVelocityChange = false) override;
	virtual void StartFullRagdoll(const FVector& InheritedVelocity) override;
	virtual void RequestRecovery() override;
	virtual float GetPhysicsBlendWeight() const override { return BlendWeight; }

	// ---- Hit reactions y fuerza (locales, P06) ----

	/** Reaccion fisica parcial local: simula las cadenas del perfil HitReaction y aplica el impulso al hueso. */
	UFUNCTION(BlueprintCallable, Category = "AV|Ragdoll")
	void PlayHitReaction(FName BoneName, const FVector& Impulse, float Duration);

	/** Multiplica la fuerza muscular de una cadena por un tiempo (ej. brazo herido). Duration <= 0 = permanente hasta otro llamado. */
	UFUNCTION(BlueprintCallable, Category = "AV|Ragdoll")
	void SetChainStrengthMultiplier(EAVBodyChain Chain, float Multiplier, float Duration);

	// ---- Consultas (P07, camara, bot) ----

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll")
	FVector GetPelvisLocation() const;

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll")
	FVector GetPelvisVelocity() const;

	/** true si el ragdoll completo esta quieto (o no hay simulacion). */
	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll")
	bool IsAtRest() const;

	// ---- Recuperacion (P07) ----

	/** P07: apaga la simulacion conservando la pose (P07 ya guardo el snapshot). Cada maquina. */
	void StopSimulationForRecovery();

	/** P07: termino de levantarse -> Normal (en servidor replica). Cada maquina. */
	void NotifyRecoveryFinished();

	UAVRagdollProfile* GetProfile() const;
	USkeletalMeshComponent* GetMesh() const { return Mesh; }
	UPhysicalAnimationComponent* GetPhysicalAnimation() const { return PhysicalAnimation; }

	/** Presupuesto: el subsistema le quito el cupo a este componente. */
	void HandleBudgetSlotRevoked();

	/** Prioridad de presupuesto actual (jugador local > otros jugadores > NPC; muertos penalizados). */
	int32 ComputeBudgetPriority() const;

	// ---- Envoltorios Blueprint de la interfaz ----

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll", meta = (DisplayName = "Get Ragdoll State"))
	EAVRagdollState K2_GetRagdollState() const { return CurrentState; }

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll", meta = (DisplayName = "Is Ragdoll Active"))
	bool K2_IsRagdollActive() const { return IsRagdollActive(); }

	UFUNCTION(BlueprintPure, Category = "AV|Ragdoll", meta = (DisplayName = "Get Physics Blend Weight"))
	float K2_GetPhysicsBlendWeight() const { return BlendWeight; }

	UFUNCTION(BlueprintCallable, Category = "AV|Ragdoll", meta = (DisplayName = "Request Ragdoll State"))
	bool K2_RequestRagdollState(EAVRagdollState NewState, float Duration = -1.f) { return RequestRagdollState(NewState, Duration); }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Ragdoll", meta = (DisplayName = "Start Full Ragdoll"))
	void K2_StartFullRagdoll(FVector InheritedVelocity) { StartFullRagdoll(InheritedVelocity); }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Ragdoll", meta = (DisplayName = "Request Recovery"))
	void K2_RequestRecovery() { RequestRecovery(); }

	UPROPERTY(BlueprintAssignable, Category = "AV|Ragdoll")
	FAVOnRagdollStateChanged OnRagdollStateChanged;

	/** Perfil de este personaje. Si es null se usa UAVRagdollSettings::DefaultProfile y si no, defaults de codigo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Ragdoll")
	TObjectPtr<UAVRagdollProfile> Profile;

	// ---- UActorComponent ----
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	/** Estado persistente decidido por el servidor. */
	UPROPERTY(ReplicatedUsing = OnRep_NetState)
	FAVRagdollNetState NetState;

	UFUNCTION()
	void OnRep_NetState();

private:
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient)
	TObjectPtr<UPhysicalAnimationComponent> PhysicalAnimation;

	/** Perfil resuelto (Profile, settings o default de codigo). */
	UPROPERTY(Transient)
	TObjectPtr<UAVRagdollProfile> ResolvedProfile;

	EAVRagdollState CurrentState = EAVRagdollState::Normal;
	/** Estado cuyo perfil de fuerzas esta aplicado a los motores. */
	EAVRagdollState DriveState = EAVRagdollState::Normal;
	EAVRagdollSimMode SimMode = EAVRagdollSimMode::None;

	float BlendWeight = 0.f;
	float BlendTarget = 0.f;
	float BlendInTime = 0.f;
	float BlendOutTime = 0.f;
	float StateElapsed = 0.f;
	float StateDuration = -1.f;
	float AppliedStrengthMultiplier = 1.f;
	float CapsuleFollowTimer = 0.f;
	float RecoveryRetryTimer = 0.f;
	float RecoveringWaitTime = 0.f;
	float RevokedTime = 0.f;

	float ChainMultipliers[(int32)EAVBodyChain::Count];
	float ChainMultiplierTimeLeft[(int32)EAVBodyChain::Count];

	TArray<FAVPendingRagdollImpulse, TInlineAllocator<4>> PendingImpulses;

	// Estado guardado para restaurar al terminar
	FName SavedCollisionProfile = NAME_None;
	TEnumAsByte<ECollisionEnabled::Type> SavedCollisionEnabled = ECollisionEnabled::QueryOnly;
	TEnumAsByte<ECollisionChannel> SavedObjectType = ECC_Pawn;
	FCollisionResponseContainer SavedCollisionResponses;
	uint8 SavedAnimTickOption = 0;

	uint8 LastAppliedCounter = 0;

	uint8 bInitialized : 1;
	uint8 bCollisionOverridden : 1;
	uint8 bAnimTickOverridden : 1;
	uint8 bMovementDisabledByRagdoll : 1;
	uint8 bFrozen : 1;
	uint8 bAnimsPausedByFreeze : 1;
	uint8 bBudgetRevoked : 1;
	uint8 bPendingRecovery : 1;
	uint8 bDrivesDirty : 1;
	uint8 bDrivesApplied : 1;
	uint8 bWarnedMissingProfile : 1;
	uint8 bWarnedNoPhysics : 1;

	// ---- Estados ----
	void SetServerNetState(EAVRagdollState NewState, const FVector& InheritedVelocity);
	bool ApplyLocalState(EAVRagdollState NewState, const FVector& InheritedVelocity, float Duration);
	void ApplyReplicatedState();
	const FAVRagdollStateProfile& GetStateProfile(EAVRagdollState State) const;
	static bool IsFullState(EAVRagdollState State);
	bool HasAuthority() const;
	bool IsDedicatedServer() const;
	bool CanSimulatePhysicsHere();
	void TryStartRecovery();

	// ---- Simulacion ----
	bool EnterFullSimulation(EAVRagdollState NewState, const FVector& InheritedVelocity);
	bool EnterPartialSimulation();
	void StopSimulation();
	void BeginBlendOut();
	void UpdateBlend(float DeltaTime);
	void ApplyBlendWeightToBodies();
	void ApplyDrives();
	void ClearDrives();
	void UpdateStrengthMultiplier();
	void Freeze();
	void Unfreeze();

	// ---- Colision / movimiento / animacion ----
	void OverrideCollision(bool bFull);
	void RestoreCollision();
	void OverrideAnimTick();
	void RestoreAnimTick();
	void DisableCharacterMovement();
	void RestoreCharacterMovement();
	void UpdateServerCapsuleFollow(float DeltaTime, bool bForce);

	// ---- Fuerzas activas ----
	void ApplyProtectiveArms(const FAVRagdollStateProfile& StateProfile, float DeltaTime);
	void ApplyBalance(const FAVRagdollStateProfile& StateProfile);

	// ---- Utilidades ----
	FName FindSimulatedBone(FName BoneName) const;
	bool ApplyImpulseInternal(FName BoneName, const FVector& Impulse, bool bVelocityChange);
	void FlushPendingImpulses();
	void TickPendingImpulses(float DeltaTime);
	void TickChainMultipliers(float DeltaTime);
	bool AnyChainMultiplierTimed() const;
	bool NeedsTick() const;
	void UpdateTickState();
	void ResolveProfile();
	void TryAutoInitialize();
};
