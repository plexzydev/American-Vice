// American Vice - componente de traversal (P12): saltar vallas, trepar muros bajos/altos y bajar bordes.
// Flujo de red:
//  - Cliente duenio: TryTraversal detecta, predice (montaje + warp targets local) y llama ServerRequestTraversal.
//  - Servidor: re-detecta/verifica con tolerancia; si acepta ejecuta lo mismo (root motion del montaje sincronizado por
//    el CMC), publica TraversalState (COND_SkipOwner) y confirma al duenio con ClientAckTraversal; si rechaza el duenio cancela.
//  - Proxies simulados: OnRep_TraversalState reproduce el montaje con los mismos warp targets (solo visual).
// Sin tick salvo durante el modo procedural (sin montaje). Los traces solo corren al pedir un traversal.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/StreamableManager.h"
#include "Engine/TimerHandle.h"
#include "Traversal/AVTraversalTypes.h"
#include "AVTraversalComponent.generated.h"

class ACharacter;
class UAnimMontage;
class UAnimInstance;
class UCharacterMovementComponent;
class UMotionWarpingComponent;
class UPrimitiveComponent;
class UAVTraversalDefinition;

/** Contexto local de una deteccion (no viaja por red). */
struct FAVTraversalDetectContext
{
	TWeakObjectPtr<UPrimitiveComponent> HitComponent;
};

/** Un tramo del movimiento procedural (posicion del centro de la capsula). */
struct FAVTraversalFallbackSegment
{
	FVector Target = FVector::ZeroVector;
	float Duration = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAVOnTraversalStarted, EAVTraversalType, Type);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAVOnTraversalFinished, EAVTraversalType, Type, bool, bInterrupted);

UCLASS(ClassGroup = (AV), meta = (BlueprintSpawnableComponent))
class AVANIMATION_API UAVTraversalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAVTraversalComponent();

	//~ UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~

	/** Local (cliente duenio o servidor para IA/host): detecta, predice y pide al servidor. false si no hay accion. */
	UFUNCTION(BlueprintCallable, Category = "AV|Traversal")
	bool TryTraversal();

	/** Solo deteccion (traces), sin efectos. */
	UFUNCTION(BlueprintCallable, Category = "AV|Traversal")
	bool DetectTraversal(FAVTraversalCheckResult& OutResult) const;

	UFUNCTION(BlueprintPure, Category = "AV|Traversal")
	bool IsTraversing() const;

	UFUNCTION(BlueprintPure, Category = "AV|Traversal")
	EAVTraversalType GetCurrentTraversalType() const;

	/** Resultado del traversal en curso (o del ultimo). */
	UFUNCTION(BlueprintPure, Category = "AV|Traversal")
	FAVTraversalCheckResult GetCurrentTraversalResult() const { return CurrentResult; }

	/** true si ahora mismo se podria intentar (no en vehiculo, ragdoll, agachado, cooldown...). */
	UFUNCTION(BlueprintPure, Category = "AV|Traversal")
	bool CanAttemptTraversal() const;

	/** Corta el traversal en curso (local). En el servidor tambien deja de publicarlo. */
	UFUNCTION(BlueprintCallable, Category = "AV|Traversal")
	void CancelTraversal();

	/** Definicion efectiva: Definition o el CDO con defaults. Nunca nulo. */
	const UAVTraversalDefinition* GetEffectiveDefinition() const;

	UPROPERTY(BlueprintAssignable, Category = "AV|Traversal")
	FAVOnTraversalStarted OnTraversalStarted;

	UPROPERTY(BlueprintAssignable, Category = "AV|Traversal")
	FAVOnTraversalFinished OnTraversalFinished;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AV|Traversal")
	TObjectPtr<UAVTraversalDefinition> Definition;

protected:
	/** Pedido del cliente duenio. El servidor valida con tolerancia y responde con ClientAckTraversal. */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerRequestTraversal(const FAVTraversalCheckResult& ClientResult);

	/** Respuesta del servidor a cada pedido (en orden). Rechazado -> el cliente cancela su prediccion. */
	UFUNCTION(Client, Reliable)
	void ClientAckTraversal(bool bAccepted);

	/** Traversal iniciado por el servidor en un pawn controlado por un cliente remoto (cheats, scripts). */
	UFUNCTION(Client, Reliable)
	void ClientForceTraversal(const FAVTraversalCheckResult& ServerResult);

	UFUNCTION()
	void OnRep_TraversalState();

	/** Estado publicado a los proxies simulados (el duenio predice por su cuenta). */
	UPROPERTY(ReplicatedUsing = OnRep_TraversalState)
	FAVTraversalNetState TraversalState;

private:
	ACharacter* GetCharacterOwner() const;
	UCharacterMovementComponent* GetCharacterMovement() const;
	UAnimInstance* GetAnimInstance() const;
	UMotionWarpingComponent* GetMotionWarping() const;

	/** Bloqueos de estado comunes (vehiculo, ragdoll, agachado, modo de movimiento). bOutInAir indica si esta cayendo. */
	bool IsStateAllowingTraversal(bool& bOutInAir) const;

	/** En vehiculo (o entrando/saliendo) o en ragdoll que no sea reaccion leve. */
	bool IsBlockedByExternalState() const;

	/** Accion de la definicion que corresponde a un resultado (exacta y, si no, con tolerancia de red). */
	const FAVTraversalActionConfig* FindActionForResult(const FAVTraversalCheckResult& Result) const;

	/** Deteccion completa. bRelaxed (servidor): ignora velocidad y suma tolerancia a la distancia de aproximacion. */
	bool DetectInternal(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed) const;
	bool DetectWall(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed, bool bInAir) const;
	bool DetectDropDown(FAVTraversalCheckResult& OutResult, FAVTraversalDetectContext& OutContext, bool bRelaxed) const;

	/** Elige la primera accion compatible con las medidas y el estado. */
	EAVTraversalType SelectAction(const FAVTraversalCheckResult& Measured, bool bIsWall, bool bVaultRoom, bool bMantleRoom,
		float ApproachDistance, float Speed2D, bool bInAir, bool bRelaxed) const;

	/** Verificacion del servidor de un resultado enviado por el cliente. */
	bool ValidateClientResult(const FAVTraversalCheckResult& ClientResult, FAVTraversalDetectContext& OutContext) const;

	/** Prueba de espacio libre para la capsula del personaje con el centro en CapsuleCenter. */
	bool IsCapsuleSpaceFree(const FVector& CapsuleCenter) const;

	/** Punto (a nivel de pies) donde termina un Mantle sobre el obstaculo. */
	FVector ComputeMantleLandLocation(const FAVTraversalCheckResult& Result) const;

	/** Ejecuta el traversal en esta maquina. bPredicted = cliente duenio adelantandose al servidor. */
	bool StartTraversal(const FAVTraversalCheckResult& Result, UPrimitiveComponent* ObstacleComponent, bool bPredicted);
	void FinishTraversal(bool bInterrupted, bool bStopMontage);

	/** Limpia todo el estado local sin emitir eventos. Devuelve el tipo que estaba en curso. */
	EAVTraversalType CleanupTraversal(bool bStopMontage);

	void ApplyWarpTargets(const FAVTraversalCheckResult& Result) const;
	void ClearWarpTargets() const;
	UAnimMontage* ResolveMontage(const FAVTraversalActionConfig& Action) const;

	void BuildFallbackSegments(const FAVTraversalCheckResult& Result, float TotalDuration);
	bool ApplyNextFallbackSegment();

	void PublishTraversalState(const FAVTraversalCheckResult& Result);
	void PreloadMontages();

	void HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 InstanceId);
	void HandleMontageEnded(UAnimMontage* Montage, bool bInterrupted, uint32 InstanceId);
	void HandleSafetyTimeout();

	bool ShouldMoveCharacterLocally() const;
	void DrawDebugResult(const FAVTraversalCheckResult& Result, bool bSuccess) const;

	// ---- Estado local ----
	FAVTraversalCheckResult CurrentResult;
	EAVTraversalType CurrentType = EAVTraversalType::None;
	bool bIsTraversing = false;
	bool bLocallyPredicted = false;
	bool bChangedMovementMode = false;
	bool bUsingFallback = false;
	uint32 TraversalInstanceId = 0;
	uint8 PendingServerAcks = 0;
	uint8 LastProcessedRepCounter = 0;
	bool bReceivedInitialRep = false;
	double LastTraversalEndTime = -1000.0;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> CurrentMontage;

	TWeakObjectPtr<UPrimitiveComponent> IgnoredObstacle;

	TArray<FAVTraversalFallbackSegment, TInlineAllocator<3>> FallbackSegments;
	int32 FallbackSegmentIndex = INDEX_NONE;
	uint16 FallbackRootMotionId = 0;

	FTimerHandle SafetyTimerHandle;
	TSharedPtr<FStreamableHandle> MontagePreloadHandle;
	bool bWarnedMissingDefinition = false;
};
