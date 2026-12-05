// American Vice - utilidades compartidas por pruebas (P19).

#include "Tests/AVTestHelpers.h"
#include "Tests/AVTestSettings.h"
#include "DevTools/AVDevToolsSettings.h"
#include "Base/AVVehicleBase.h"
#include "Character/AVCharacter.h"
#include "Locomotion/AVCharacterAnimInstance.h"
#include "AVLog.h"
#include "AVVehicleTypes.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ChaosVehicleMovementComponent.h"
#include "ChaosWheeledVehicleMovementComponent.h"

UClass* FAVTestHelpers::ResolveTestCharacterClass()
{
	const UAVTestSettings* Settings = UAVTestSettings::Get();
	if (Settings && !Settings->TestCharacterClass.IsNull())
	{
		if (UClass* Loaded = Settings->TestCharacterClass.LoadSynchronous())
		{
			return Loaded;
		}
		UE_LOG(LogAVTests, Warning, TEXT("TestCharacterClass '%s' no se pudo cargar; se usa AAVCharacter."), *Settings->TestCharacterClass.ToString());
	}
	return AAVCharacter::StaticClass();
}

UClass* FAVTestHelpers::ResolveTestVehicleClass()
{
	const UAVTestSettings* Settings = UAVTestSettings::Get();
	if (Settings && !Settings->TestVehicleClass.IsNull())
	{
		if (UClass* Loaded = Settings->TestVehicleClass.LoadSynchronous())
		{
			return Loaded;
		}
		UE_LOG(LogAVTests, Warning, TEXT("TestVehicleClass '%s' no se pudo cargar."), *Settings->TestVehicleClass.ToString());
	}

	// Vehiculo registrado por P18 (mismo que usa spawn_vehicle).
	const UAVDevToolsSettings* DevSettings = UAVDevToolsSettings::Get();
	const FName VehicleId = Settings ? Settings->DevToolsVehicleId : FName(TEXT("testcar"));
	if (DevSettings)
	{
		if (const TSoftClassPtr<APawn>* Entry = DevSettings->VehicleClasses.Find(VehicleId))
		{
			if (!Entry->IsNull())
			{
				UClass* Loaded = Entry->LoadSynchronous();
				if (Loaded && Loaded->IsChildOf(AAVVehicleBase::StaticClass()))
				{
					return Loaded;
				}
				UE_LOG(LogAVTests, Verbose, TEXT("VehicleClasses[%s] no carga o no deriva de AAVVehicleBase."), *VehicleId.ToString());
			}
		}
	}

	return AAVVehicleBase::StaticClass();
}

AAVCharacter* FAVTestHelpers::SpawnTestCharacter(UWorld* World, const FTransform& Transform, bool bSpawnAIController, bool bEnsureAVAnimInstance)
{
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AAVCharacter* Character = World->SpawnActor<AAVCharacter>(ResolveTestCharacterClass(), Transform, Params);
	if (!Character)
	{
		return nullptr;
	}

	if (USkeletalMeshComponent* Mesh = Character->GetMesh())
	{
		// Malla de respaldo si la clase no trae una.
		if (!Mesh->GetSkeletalMeshAsset())
		{
			const UAVTestSettings* Settings = UAVTestSettings::Get();
			if (Settings && !Settings->FallbackCharacterMesh.IsNull())
			{
				if (USkeletalMesh* Fallback = Settings->FallbackCharacterMesh.LoadSynchronous())
				{
					Mesh->SetSkeletalMesh(Fallback);
				}
			}
		}

		// AnimInstance con datos de locomocion (el AnimBP propio, o la clase nativa como respaldo sin grafo).
		if (bEnsureAVAnimInstance && Mesh->GetSkeletalMeshAsset() && !Cast<UAVCharacterAnimInstance>(Mesh->GetAnimInstance()))
		{
			UClass* AnimClass = UAVCharacterAnimInstance::StaticClass();
			const UAVTestSettings* Settings = UAVTestSettings::Get();
			if (Settings && !Settings->FallbackAnimInstanceClass.IsNull())
			{
				UClass* Loaded = Settings->FallbackAnimInstanceClass.LoadSynchronous();
				if (Loaded && Loaded->IsChildOf(UAVCharacterAnimInstance::StaticClass()))
				{
					AnimClass = Loaded;
				}
			}
			Mesh->SetAnimInstanceClass(AnimClass);
		}

		// Sin viewport (specs, servidor) la animacion no se actualizaria: las pruebas leen datos del AnimInstance.
		Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	if (bSpawnAIController)
	{
		Character->SpawnDefaultController();
	}
	return Character;
}

AAVVehicleBase* FAVTestHelpers::SpawnTestVehicle(UWorld* World, const FTransform& Transform, bool bSpawnAIController)
{
	if (!World)
	{
		return nullptr;
	}

	// Sin malla, Chaos dispara un ensure al crear el estado fisico (cuenta como error de prueba): no spawnear.
	// HasDrivableVehicleContent(nullptr) devuelve el motivo y la prueba queda OMITIDA.
	UClass* VehicleClass = ResolveTestVehicleClass();
	const AAVVehicleBase* VehicleCDO = VehicleClass ? Cast<AAVVehicleBase>(VehicleClass->GetDefaultObject()) : nullptr;
	if (!VehicleCDO || !VehicleCDO->GetMesh() || !VehicleCDO->GetMesh()->GetSkeletalMeshAsset())
	{
		UE_LOG(LogAVTests, Warning, TEXT("SpawnTestVehicle: la clase '%s' no tiene malla de vehiculo; no se spawnea."),
			VehicleClass ? *VehicleClass->GetName() : TEXT("None"));
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AAVVehicleBase* Vehicle = World->SpawnActor<AAVVehicleBase>(VehicleClass, Transform, Params);
	if (!Vehicle)
	{
		return nullptr;
	}

	// Las pruebas manejan con SetRawDriverInput aunque no haya controlador.
	if (UChaosVehicleMovementComponent* Movement = Vehicle->GetVehicleMovementComponent())
	{
		Movement->SetRequiresControllerForInputs(false);
		Movement->SetSleeping(false);
	}

	if (bSpawnAIController)
	{
		Vehicle->SpawnDefaultController();
	}
	return Vehicle;
}

bool FAVTestHelpers::HasDrivableVehicleContent(const AAVVehicleBase* Vehicle, FString& OutReason)
{
	if (!Vehicle)
	{
		OutReason = TEXT("no se pudo spawnear el vehiculo de prueba (clase sin malla: configurar UAVTestSettings::TestVehicleClass o UAVDevToolsSettings::VehicleClasses[testcar], ej. BP_AV_TestCar)");
		return false;
	}

	const USkeletalMeshComponent* Mesh = Vehicle->GetMesh();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		OutReason = FString::Printf(TEXT("el vehiculo '%s' no tiene malla (configurar UAVTestSettings::TestVehicleClass o UAVDevToolsSettings::VehicleClasses[testcar], ej. BP_AV_TestCar)"),
			*Vehicle->GetClass()->GetName());
		return false;
	}
	if (!Mesh->GetPhysicsAsset())
	{
		OutReason = FString::Printf(TEXT("la malla del vehiculo '%s' no tiene PhysicsAsset"), *Mesh->GetSkeletalMeshAsset()->GetName());
		return false;
	}

	const UChaosWheeledVehicleMovementComponent* Wheeled = Cast<UChaosWheeledVehicleMovementComponent>(Vehicle->GetVehicleMovementComponent());
	if (!Wheeled || Wheeled->GetNumWheels() <= 0)
	{
		OutReason = TEXT("el vehiculo no tiene ruedas de Chaos creadas (huesos de rueda o definicion incorrectos)");
		return false;
	}
	return true;
}

bool FAVTestHelpers::HasRagdollContent(const AAVCharacter* Character, FString& OutReason)
{
	if (!Character)
	{
		OutReason = TEXT("no se pudo spawnear el personaje de prueba");
		return false;
	}
	const USkeletalMeshComponent* Mesh = Character->GetMesh();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		OutReason = TEXT("el personaje de prueba no tiene malla (UAVTestSettings::TestCharacterClass / FallbackCharacterMesh)");
		return false;
	}
	if (!Mesh->GetPhysicsAsset())
	{
		OutReason = FString::Printf(TEXT("la malla '%s' no tiene PhysicsAsset"), *Mesh->GetSkeletalMeshAsset()->GetName());
		return false;
	}
	return true;
}

UAVCharacterAnimInstance* FAVTestHelpers::GetAVAnimInstance(const AAVCharacter* Character)
{
	if (!Character || !Character->GetMesh())
	{
		return nullptr;
	}
	return Cast<UAVCharacterAnimInstance>(Character->GetMesh()->GetAnimInstance());
}

void FAVTestHelpers::DriveVehicle(AAVVehicleBase* Vehicle, float Throttle, float Brake, float Steering, bool bHandbrake)
{
	if (!Vehicle)
	{
		return;
	}
	FAVVehicleInputState Input;
	Input.Throttle = FMath::Clamp(Throttle, 0.f, 1.f);
	Input.Brake = FMath::Clamp(Brake, 0.f, 1.f);
	Input.Steering = FMath::Clamp(Steering, -1.f, 1.f);
	Input.bHandbrake = bHandbrake;
	Vehicle->SetRawDriverInput(Input);
}

float FAVTestHelpers::ComputeSteeringToward(const AActor* Vehicle, const FVector& TargetLocation, float MaxSteerAngleDeg)
{
	if (!Vehicle || MaxSteerAngleDeg <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	// Y local positivo = derecha = Steering positivo.
	const FVector Local = Vehicle->GetActorTransform().InverseTransformPosition(TargetLocation);
	const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
	return FMath::Clamp(AngleDeg / MaxSteerAngleDeg, -1.f, 1.f);
}

float FAVTestHelpers::ComputeSteeringForHeading(const AActor* Vehicle, float DesiredYawDeg, float Gain)
{
	if (!Vehicle)
	{
		return 0.f;
	}
	const float ErrorDeg = FMath::FindDeltaAngleDegrees(Vehicle->GetActorRotation().Yaw, DesiredYawDeg);
	return FMath::Clamp(ErrorDeg * Gain, -1.f, 1.f);
}

void FAVTestHelpers::ComputeSpeedControl(float CurrentKmh, float TargetKmh, float Gain, float& OutThrottle, float& OutBrake)
{
	const float Error = TargetKmh - CurrentKmh;
	if (Error >= -2.f)
	{
		// Base para sostener la velocidad + proporcional.
		OutThrottle = FMath::Clamp(0.3f + Error * Gain, 0.f, 1.f);
		OutBrake = 0.f;
	}
	else
	{
		OutThrottle = 0.f;
		OutBrake = FMath::Clamp(-Error * Gain * 0.5f, 0.f, 1.f);
	}
}
