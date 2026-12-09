// American Vice - Automation Specs con mundo propio (P19): levantan un mundo de juego minimo (piso + GameMode de prueba),
// lo tickean a paso fijo de forma sincronica y verifican locomocion, ragdoll y vehiculo sin depender de mapas.
// Si falta contenido (malla con PhysicsAsset, vehiculo con malla) el caso se omite con aviso.
// "AmericanVice.World.*". Cada caso registra rendimiento (costo de CPU por tick) en Saved/AVTests/Perf.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AutomationCommon.h"
#include "Tests/AVPerfRecorder.h"
#include "Tests/AVTestGameMode.h"
#include "Tests/AVTestHelpers.h"
#include "Tests/AVTestSettings.h"
#include "Character/AVCharacter.h"
#include "Locomotion/AVCharacterAnimInstance.h"
#include "Locomotion/AVLocomotionTypes.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "Recovery/AVRagdollRecoveryComponent.h"
#include "Base/AVVehicleBase.h"
#include "VehicleDamage/AVVehicleDamageComponent.h"
#include "AVVehicleTypes.h"
#include "AVCoreTypes.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformTime.h"
#include "Templates/UniquePtr.h"

BEGIN_DEFINE_SPEC(FAVWorldSpec, "AmericanVice.World", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestWorldWrapper> WorldWrapper;
	FAVPerfRecorder Recorder;
	float TickSeconds = 1.f / 60.f;

	UWorld* GetSpecWorld() const { return WorldWrapper ? WorldWrapper->GetTestWorld() : nullptr; }

	/** Mundo de juego + piso de 200x200 m con la cara superior en Z=0 + GameMode de prueba + BeginPlay. */
	bool CreateWorld()
	{
		const UAVTestSettings* Settings = UAVTestSettings::Get();
		TickSeconds = Settings ? Settings->SpecWorldTickSeconds : 1.f / 60.f;

		WorldWrapper = MakeUnique<FTestWorldWrapper>();
		if (!WorldWrapper->CreateTestWorld(EWorldType::Game))
		{
			WorldWrapper->ForwardErrorMessages(this);
			return false;
		}

		UWorld* World = WorldWrapper->GetTestWorld();
		if (AWorldSettings* WorldSettings = World->GetWorldSettings())
		{
			WorldSettings->DefaultGameMode = AAVTestGameMode::StaticClass();
		}

		// Piso (antes de BeginPlay: SetStaticMesh en un componente estatico solo se permite antes de jugar).
		UStaticMesh* FloorMesh = nullptr;
		if (Settings && Settings->SpecFloorMesh.IsValid())
		{
			FloorMesh = Cast<UStaticMesh>(Settings->SpecFloorMesh.TryLoad());
		}
		if (!FloorMesh)
		{
			AddError(TEXT("No se pudo cargar la malla del piso (UAVTestSettings::SpecFloorMesh)."));
			return false;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FTransform FloorTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(200.0, 200.0, 1.0));
		AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FloorTransform, Params);
		if (!Floor || !Floor->GetStaticMeshComponent())
		{
			AddError(TEXT("No se pudo crear el piso."));
			return false;
		}
		Floor->GetStaticMeshComponent()->SetStaticMesh(FloorMesh);

		if (!WorldWrapper->BeginPlayInTestWorld())
		{
			WorldWrapper->ForwardErrorMessages(this);
			return false;
		}
		return true;
	}

	void DestroyWorld()
	{
		if (WorldWrapper && WorldWrapper->GetTestWorld())
		{
			WorldWrapper->DestroyTestWorld(false);
		}
		WorldWrapper.Reset();
	}

	/** Tickea hasta Seconds o hasta que StopCondition devuelva true. Devuelve true si se cumplio la condicion. */
	bool TickWorld(float Seconds, TFunctionRef<bool()> StopCondition)
	{
		if (!WorldWrapper || !WorldWrapper->GetTestWorld())
		{
			return false;
		}
		const int32 MaxTicks = FMath::Max(1, FMath::CeilToInt(Seconds / TickSeconds));
		for (int32 TickIndex = 0; TickIndex < MaxTicks; ++TickIndex)
		{
			const double Before = FPlatformTime::Seconds();
			WorldWrapper->TickTestWorld(TickSeconds);
			// Costo real del tick (CPU): el mundo no se renderiza.
			Recorder.Tick(static_cast<float>(FPlatformTime::Seconds() - Before));
			if (StopCondition())
			{
				return true;
			}
		}
		return false;
	}

	void TickFor(float Seconds)
	{
		TickWorld(Seconds, []() { return false; });
	}

	void StartPerf(const TCHAR* Name)
	{
		Recorder.Start(GetSpecWorld(), FString::Printf(TEXT("Spec_World_%s"), Name));
	}

	void FinishPerf(bool bSucceeded)
	{
		if (Recorder.IsRecording())
		{
			FAVPerfSample Sample = Recorder.Stop();
			Sample.Result = bSucceeded ? TEXT("Succeeded") : TEXT("Failed");
			FAVPerfRecorder::WriteReport(Sample);
		}
	}

	static float TiltDegrees(const AActor* Actor)
	{
		const float Dot = static_cast<float>(FVector::DotProduct(Actor->GetActorUpVector(), FVector::UpVector));
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.f, 1.f)));
	}

END_DEFINE_SPEC(FAVWorldSpec)

void FAVWorldSpec::Define()
{
	BeforeEach([this]()
	{
		CreateWorld();
	});

	AfterEach([this]()
	{
		FinishPerf(!HasAnyErrors());
		DestroyWorld();
	});

	// -----------------------------------------------------------------------------------------
	Describe(TEXT("Character"), [this]()
	{
		It(TEXT("la locomocion cambia con la velocidad (caminar/trotar/correr)"), [this]()
		{
			UWorld* World = GetSpecWorld();
			if (!TestNotNull(TEXT("Mundo de prueba"), World))
			{
				return;
			}
			StartPerf(TEXT("Locomotion"));

			AAVCharacter* Character = FAVTestHelpers::SpawnTestCharacter(World, FTransform(FVector(0.0, 0.0, 120.0)), true);
			if (!TestNotNull(TEXT("Personaje de prueba"), Character))
			{
				return;
			}
			UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
			if (!TestNotNull(TEXT("CMC"), Movement))
			{
				return;
			}

			TestTrue(TEXT("Toca el piso"), TickWorld(3.f, [Movement]() { return Movement->IsMovingOnGround(); }));

			const FVector Forward = FVector::ForwardVector;
			auto MoveFor = [this, Character, Forward](float Seconds, float Scale)
			{
				TickWorld(Seconds, [Character, Forward, Scale]()
				{
					// La entrada se consume en cada tick del CMC: se agrega antes del siguiente tick.
					Character->AddMovementInput(Forward, Scale);
					return false;
				});
			};

			// Trote (entrada completa, MaxWalkSpeed = JogSpeed).
			Character->AddMovementInput(Forward, 1.f);
			MoveFor(2.f, 1.f);
			const float JogSpeed = Character->GetVelocity().Size2D();
			TestEqual(TEXT("Paso al trotar"), UEnum::GetValueAsString(Character->GetGait()), UEnum::GetValueAsString(EAVGait::Jog));

			// Sprint.
			Character->SetSprinting(true);
			MoveFor(2.f, 1.f);
			const float SprintSpeed = Character->GetVelocity().Size2D();
			TestTrue(TEXT("IsSprinting"), Character->IsSprinting());
			TestEqual(TEXT("Paso al correr"), UEnum::GetValueAsString(Character->GetGait()), UEnum::GetValueAsString(EAVGait::Sprint));
			TestTrue(FString::Printf(TEXT("Sprint (%.0f) mas rapido que trote (%.0f)"), SprintSpeed, JogSpeed), SprintSpeed > JogSpeed + 1.f);

			// Datos del AnimInstance (si hay malla).
			if (const UAVCharacterAnimInstance* Anim = FAVTestHelpers::GetAVAnimInstance(Character))
			{
				const FAVLocomotionAnimData& Data = Anim->GetLocomotionData();
				TestTrue(TEXT("AnimInstance bIsMoving al correr"), Data.bIsMoving);
				TestTrue(TEXT("AnimInstance bIsSprinting"), Data.bIsSprinting);
				TestEqual(TEXT("AnimInstance Gait al correr"), UEnum::GetValueAsString(Data.Gait), UEnum::GetValueAsString(EAVGait::Sprint));
				TestTrue(FString::Printf(TEXT("AnimInstance Speed2D %.0f ~ %.0f"), Data.Speed2D, SprintSpeed), FMath::Abs(Data.Speed2D - SprintSpeed) < 60.f);
			}
			else
			{
				AddWarning(TEXT("Sin UAVCharacterAnimInstance (sin malla de prueba): solo se verifica el personaje."));
			}

			// Frenar.
			Character->SetSprinting(false);
			TickFor(1.5f);
			TestTrue(FString::Printf(TEXT("Se detiene (%.1f cm/s)"), Character->GetVelocity().Size2D()), Character->GetVelocity().Size2D() < 10.f);
			if (const UAVCharacterAnimInstance* Anim = FAVTestHelpers::GetAVAnimInstance(Character))
			{
				TestFalse(TEXT("AnimInstance bIsMoving detenido"), Anim->GetLocomotionData().bIsMoving);
			}
		});
	});

	// -----------------------------------------------------------------------------------------
	Describe(TEXT("Ragdoll"), [this]()
	{
		It(TEXT("se activa y el personaje se levanta"), [this]()
		{
			UWorld* World = GetSpecWorld();
			if (!TestNotNull(TEXT("Mundo de prueba"), World))
			{
				return;
			}
			StartPerf(TEXT("Ragdoll"));

			AAVCharacter* Character = FAVTestHelpers::SpawnTestCharacter(World, FTransform(FVector(0.0, 0.0, 120.0)), true);
			FString Reason;
			if (!FAVTestHelpers::HasRagdollContent(Character, Reason))
			{
				AddWarning(FString::Printf(TEXT("OMITIDA: %s"), *Reason));
				return;
			}
			UAVActiveRagdollComponent* Ragdoll = Character->GetRagdollComponent();
			UAVRagdollRecoveryComponent* Recovery = Character->GetRecoveryComponent();
			if (!TestNotNull(TEXT("UAVActiveRagdollComponent"), Ragdoll) || !TestNotNull(TEXT("UAVRagdollRecoveryComponent"), Recovery))
			{
				return;
			}

			TickWorld(3.f, [Character]() { return Character->GetCharacterMovement() && Character->GetCharacterMovement()->IsMovingOnGround(); });
			const FVector StartLocation = Character->GetActorLocation();

			Ragdoll->StartFullRagdoll(FVector(300.0, 0.0, 150.0));
			const bool bActivated = TickWorld(0.5f, [Ragdoll]()
			{
				const EAVRagdollState State = Ragdoll->GetRagdollState();
				return Ragdoll->IsRagdollActive() && (State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious);
			});
			if (!TestTrue(TEXT("El ragdoll se activa"), bActivated))
			{
				return;
			}

			// Esperar a que P07 lo levante solo; si no, pedirlo.
			bool bRecoveryStarted = TickWorld(6.f, [Recovery, Ragdoll]()
			{
				return Recovery->IsRecovering() || Ragdoll->GetRagdollState() == EAVRagdollState::Recovering;
			});
			if (!bRecoveryStarted)
			{
				AddInfo(TEXT("No se levanto solo: RequestRecovery()."));
				Ragdoll->RequestRecovery();
			}

			const bool bRecovered = TickWorld(10.f, [Recovery, Ragdoll]()
			{
				return Ragdoll->GetRagdollState() == EAVRagdollState::Normal && !Recovery->IsRecovering() && !Ragdoll->IsRagdollActive();
			});
			if (!TestTrue(TEXT("Termina de levantarse"), bRecovered))
			{
				AddError(FString::Printf(TEXT("Estado final %s, recuperando=%d"), *UEnum::GetValueAsString(Ragdoll->GetRagdollState()), Recovery->IsRecovering() ? 1 : 0));
				return;
			}

			TickFor(0.3f);
			const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
			TestTrue(TEXT("CMC caminando"), Movement && Movement->MovementMode == MOVE_Walking);
			TestTrue(FString::Printf(TEXT("Capsula derecha (%.1f grados)"), TiltDegrees(Character)), TiltDegrees(Character) <= 5.f);
			TestTrue(TEXT("No atraveso el piso"), Character->GetActorLocation().Z > StartLocation.Z - 150.0);
		});
	});

	// -----------------------------------------------------------------------------------------
	Describe(TEXT("Vehicle"), [this]()
	{
		It(TEXT("se asienta, acelera y frena en el piso"), [this]()
		{
			UWorld* World = GetSpecWorld();
			if (!TestNotNull(TEXT("Mundo de prueba"), World))
			{
				return;
			}
			StartPerf(TEXT("Vehicle"));

			AAVVehicleBase* Vehicle = FAVTestHelpers::SpawnTestVehicle(World, FTransform(FVector(0.0, 0.0, 80.0)), true);
			FString Reason;
			if (!FAVTestHelpers::HasDrivableVehicleContent(Vehicle, Reason))
			{
				AddWarning(FString::Printf(TEXT("OMITIDA: %s"), *Reason));
				return;
			}

			// Asentarse.
			FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f);
			TickFor(2.f);
			FAVVehicleTelemetry Telemetry = Vehicle->GetTelemetry();
			AddInfo(FString::Printf(TEXT("Asentado en %s rot %s, %d/%d ruedas en el piso."), *Vehicle->GetActorLocation().ToCompactString(),
				*Vehicle->GetActorRotation().ToCompactString(), Telemetry.NumWheelsOnGround, Telemetry.NumWheels));
			TestFalse(TEXT("No volcado al asentarse"), Telemetry.bIsUpsideDown);
			TestEqual(TEXT("Todas las ruedas en el piso"), Telemetry.NumWheelsOnGround, Telemetry.NumWheels);
			TestTrue(FString::Printf(TEXT("Quieto (%.2f km/h)"), Telemetry.SpeedKmh), Telemetry.SpeedKmh < 1.f);

			// Acelerar en recta.
			const float StartYaw = Vehicle->GetActorRotation().Yaw;
			const bool bReached = TickWorld(8.f, [Vehicle, StartYaw]()
			{
				FAVTestHelpers::DriveVehicle(Vehicle, 1.f, 0.f, FAVTestHelpers::ComputeSteeringForHeading(Vehicle, StartYaw, 0.04f));
				return Vehicle->GetTelemetry().SpeedKmh >= 40.f;
			});
			Telemetry = Vehicle->GetTelemetry();
			AddInfo(FString::Printf(TEXT("Rumbo inicial %.1f, final %.1f, posicion %s."), StartYaw, Vehicle->GetActorRotation().Yaw,
				*Vehicle->GetActorLocation().ToCompactString()));
			AddInfo(FString::Printf(TEXT("Tras acelerar: %.1f km/h, %.0f rpm, marcha %d, acelerador aplicado %.2f (freno %.2f), %d/%d ruedas, patina=%d, vida %.2f, potencia x%.2f."),
				Telemetry.SpeedKmh, Telemetry.EngineRPM, Telemetry.Gear, Telemetry.AppliedInput.Throttle, Telemetry.AppliedInput.Brake,
				Telemetry.NumWheelsOnGround, Telemetry.NumWheels, Telemetry.bAnyWheelSkidding ? 1 : 0, Telemetry.HealthNormalized,
				Vehicle->GetDamageComponent() ? Vehicle->GetDamageComponent()->GetEnginePowerMultiplier() : -1.f));
			TestTrue(FString::Printf(TEXT("Acelera a 40 km/h (llego a %.1f)"), Telemetry.SpeedKmh), bReached);

			// Frenar a fondo.
			const FVector BrakeStart = Vehicle->GetActorLocation();
			const bool bStopped = TickWorld(8.f, [Vehicle]()
			{
				FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 1.f, 0.f);
				const FAVVehicleTelemetry Current = Vehicle->GetTelemetry();
				return Current.SpeedKmh < 1.f || Current.ForwardSpeedKmh < 0.f;
			});
			FAVTestHelpers::DriveVehicle(Vehicle, 0.f, 0.f, 0.f, true);
			TestTrue(TEXT("Se detiene al frenar"), bStopped);
			TestFalse(TEXT("No volco"), Vehicle->GetTelemetry().bIsUpsideDown);
			AddInfo(FString::Printf(TEXT("Frenado desde %.1f km/h: %.2f m."), Telemetry.SpeedKmh, FVector::Dist2D(Vehicle->GetActorLocation(), BrakeStart) / 100.0));
			Recorder.AddMetric(TEXT("BrakingDistanceFrom40Meters"), static_cast<float>(FVector::Dist2D(Vehicle->GetActorLocation(), BrakeStart) / 100.0));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
