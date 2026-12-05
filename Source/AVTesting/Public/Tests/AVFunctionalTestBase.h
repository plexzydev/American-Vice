// American Vice - base de functional tests (P19).
// Mide rendimiento entre StartTest y FinishTest (FAVPerfRecorder), ofrece spawn de personaje/vehiculo de prueba,
// "omitir por falta de contenido" (aviso, no fallo) y un tick de prueba simple (TickTest) solo mientras corre.
// Red: las pruebas corren con autoridad (standalone / servidor). En un cliente puro se omiten.

#pragma once

#include "CoreMinimal.h"
#include "FunctionalTest.h"
#include "Tests/AVPerfRecorder.h"
#include "AVFunctionalTestBase.generated.h"

class AAVVehicleBase;
class AAVCharacter;

UCLASS(Abstract, Blueprintable)
class AVTESTING_API AAVFunctionalTestBase : public AFunctionalTest
{
	GENERATED_BODY()

public:
	AAVFunctionalTestBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ AFunctionalTest
	virtual void FinishTest(EFunctionalTestResult TestResult, const FString& Message) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void CleanUp() override;
	//~

	/** Spawnea el vehiculo de prueba (se destruye solo al terminar). bSpawnAIController = poseido por IA. */
	UFUNCTION(BlueprintCallable, Category = "AV|Tests")
	AAVVehicleBase* SpawnTestVehicle(const FTransform& Transform, bool bSpawnAIController = true);

	/** Spawnea el personaje de prueba (se destruye solo al terminar). */
	UFUNCTION(BlueprintCallable, Category = "AV|Tests")
	AAVCharacter* SpawnTestCharacter(const FTransform& Transform, bool bSpawnAIController = true);

	/** Marca la prueba como omitida (falta contenido). Si UAVTestSettings::bSkipWhenContentMissing=false, falla. */
	UFUNCTION(BlueprintCallable, Category = "AV|Tests")
	void SkipTest(const FString& Reason);

	/** Agrega una metrica al reporte de rendimiento de esta prueba. */
	UFUNCTION(BlueprintCallable, Category = "AV|Tests")
	void RecordMetric(const FString& Name, float Value);

	/** Ultimo resumen de rendimiento (valido tras terminar). */
	UFUNCTION(BlueprintPure, Category = "AV|Tests")
	FAVPerfSample GetLastPerfSample() const { return LastPerfSample; }

	/** Registrar rendimiento de esta prueba. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests")
	bool bRecordPerformance = true;

	/** Aviso si el FPS promedio queda debajo (<0 = usar UAVTestSettings::WarnBelowAvgFps; 0 = sin aviso). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AV|Tests")
	float WarnBelowAvgFps = -1.f;

protected:
	//~ AFunctionalTest
	virtual void PrepareTest() override;
	virtual void StartTest() override;
	//~

	/** Setup de la prueba (despues de IsReady). Puede llamar SkipTest/FinishTest. */
	virtual void OnAVTestStart() {}

	/** Tick solo mientras la prueba corre y ya empezo. */
	virtual void TickTest(float DeltaSeconds) {}

	/** Limpieza propia (antes de destruir los actores registrados). */
	virtual void OnAVTestFinished(EFunctionalTestResult TestResult) {}

	/** Segundos desde StartTest (tiempo de mundo). */
	float GetElapsedTestTime() const { return ElapsedTestTime; }

	/** Nombre para reportes: etiqueta del actor o nombre de la clase. */
	FString GetPerfTestName() const;

	/** Finaliza con fallo y mensaje (atajo). */
	void FailTest(const FString& Message) { FinishTest(EFunctionalTestResult::Failed, Message); }

	/** Finaliza con exito y mensaje (atajo). */
	void PassTest(const FString& Message) { FinishTest(EFunctionalTestResult::Succeeded, Message); }

	FAVPerfRecorder PerfRecorder;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "AV|Tests")
	FAVPerfSample LastPerfSample;

private:
	/** Omision pedida antes del primer tick (se aplica en Tick para no reentrar en el manager de pruebas). */
	FString PendingSkipReason;
	float ElapsedTestTime = 0.f;
	bool bAVTestStarted = false;
	bool bSkipped = false;
	bool bFinishing = false;
};
