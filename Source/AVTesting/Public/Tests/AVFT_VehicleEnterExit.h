// American Vice - prueba funcional: entrar y salir del auto termina en el estado correcto (P19).
// Spawnea vehiculo y personaje junto a la puerta, pide entrar (UAVVehicleInteractionComponent::RequestEnterVehicle),
// verifica InVehicle (asiento, adjunto, posesion del conductor) y luego salir (conductor: AAVVehicleBase::ServerRequestExit;
// pasajero: RequestExitVehicle) y verifica a pie (asiento libre, desadjunto, colision y movimiento restaurados).

#pragma once

#include "CoreMinimal.h"
#include "Tests/AVFunctionalTestBase.h"
#include "AVCoreTypes.h"
#include "AVFT_VehicleEnterExit.generated.h"

class AAVVehicleBase;
class AAVCharacter;
class AController;

UCLASS(Blueprintable)
class AVTESTING_API AAVFT_VehicleEnterExit : public AAVFunctionalTestBase
{
	GENERATED_BODY()

public:
	AAVFT_VehicleEnterExit(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Tiempo maximo por etapa (entrar o salir) (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle")
	float Timeout = 15.f;

	/** Asiento a usar (INDEX_NONE = el del conductor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle")
	int32 SeatIndex = INDEX_NONE;

	/** Distancia al costado del vehiculo donde aparece el personaje (cm), del lado de la puerta del asiento. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle", meta = (ClampMin = "50.0"))
	float CharacterSpawnDistance = 250.f;

	/** Tiempo dentro del vehiculo antes de salir (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle", meta = (ClampMin = "0.0"))
	float TimeInVehicle = 1.5f;

	/** Conductor: salir via AAVVehicleBase::ServerRequestExit (camino real de la entrada). false = HandleExitRequest directo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle")
	bool bExitThroughVehicleRpc = true;

	/** Usar el pawn del jugador (prueba la posesion con PlayerController). Si no hay, se spawnea uno con IA. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle")
	bool bUsePlayerPawn = true;

	/** Distancia maxima del personaje al vehiculo tras salir (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle", meta = (ClampMin = "100.0"))
	float MaxExitDistance = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests|Vehicle")
	float SpawnHeightOffset = 60.f;

protected:
	//~ AAVFunctionalTestBase
	virtual void OnAVTestStart() override;
	virtual void TickTest(float DeltaSeconds) override;
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) override;
	//~

private:
	enum class EPhase : uint8 { Settling, Entering, InVehicle, Exiting, Verifying, Done };

	bool VerifyInVehicle();
	bool VerifyOnFoot();
	void RequestExit();

	UPROPERTY(Transient)
	TObjectPtr<AAVVehicleBase> Vehicle;

	UPROPERTY(Transient)
	TObjectPtr<AAVCharacter> Character;

	/** Controlador original del personaje (para verificar posesion al entrar/salir). */
	UPROPERTY(Transient)
	TObjectPtr<AController> OriginalController;

	/** Transform original del pawn del jugador (se restaura al terminar). */
	FTransform PlayerPawnOriginalTransform;

	EPhase Phase = EPhase::Settling;
	int32 TargetSeat = INDEX_NONE;
	float PhaseTime = 0.f;
	float EnterSeconds = 0.f;
	float ExitSeconds = 0.f;
	bool bTargetIsDriver = false;
	bool bUsingPlayerPawn = false;
	EAVCharacterVehicleState LastObservedState = EAVCharacterVehicleState::None;
};
