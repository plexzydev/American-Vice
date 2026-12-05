// American Vice - prueba funcional: entrar/salir del vehiculo (P19).

#include "Tests/AVFT_VehicleEnterExit.h"
#include "Tests/AVTestHelpers.h"
#include "Base/AVVehicleBase.h"
#include "Character/AVCharacter.h"
#include "VehicleInteraction/AVVehicleInteractionComponent.h"
#include "Interfaces/AVVehicleOccupantInterface.h"
#include "AVImpactLibrary.h"
#include "AVVehicleTypes.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"

AAVFT_VehicleEnterExit::AAVFT_VehicleEnterExit(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Description = TEXT("Entra al vehiculo (asiento del conductor por defecto), verifica InVehicle (asiento, adjunto, posesion), sale y verifica que queda a pie con asiento libre, colision y movimiento restaurados.");
	TimeLimit = 60.f;
}

void AAVFT_VehicleEnterExit::OnAVTestStart()
{
	Phase = EPhase::Settling;
	PhaseTime = 0.f;
	EnterSeconds = 0.f;
	ExitSeconds = 0.f;
	TargetSeat = INDEX_NONE;
	bTargetIsDriver = false;
	bUsingPlayerPawn = false;
	LastObservedState = EAVCharacterVehicleState::None;
	Character = nullptr;
	OriginalController = nullptr;

	// Sin controlador: el jugador/IA lo posee al entrar como conductor.
	const FTransform VehicleTransform(FRotator(0.f, GetActorRotation().Yaw, 0.f), GetActorLocation() + FVector(0.f, 0.f, SpawnHeightOffset));
	Vehicle = SpawnTestVehicle(VehicleTransform, false);

	FString Reason;
	if (!FAVTestHelpers::HasDrivableVehicleContent(Vehicle, Reason))
	{
		SkipTest(Reason);
		return;
	}
	if (Vehicle->GetNumSeats() <= 0)
	{
		FailTest(TEXT("El vehiculo de prueba no tiene asientos."));
		return;
	}

	TargetSeat = SeatIndex == INDEX_NONE ? Vehicle->GetDriverSeatIndex() : SeatIndex;
	if (TargetSeat < 0 || TargetSeat >= Vehicle->GetNumSeats())
	{
		FailTest(FString::Printf(TEXT("Asiento %d invalido (el vehiculo tiene %d)."), TargetSeat, Vehicle->GetNumSeats()));
		return;
	}
	bTargetIsDriver = TargetSeat == Vehicle->GetDriverSeatIndex();
}

void AAVFT_VehicleEnterExit::TickTest(float DeltaSeconds)
{
	if (!IsValid(Vehicle))
	{
		FailTest(TEXT("El vehiculo de prueba desaparecio durante la prueba."));
		return;
	}

	PhaseTime += DeltaSeconds;

	IAVVehicleOccupantInterface* Occupant = IsValid(Character) ? UAVImpactLibrary::FindVehicleOccupant(Character.Get()) : nullptr;
	if (Occupant)
	{
		LastObservedState = Occupant->GetVehicleState();
	}

	switch (Phase)
	{
	case EPhase::Settling:
	{
		// 1) el vehiculo se asienta; 2) aparece/se mueve el personaje junto a la puerta; 3) espera que toque el piso.
		if (!Character && PhaseTime >= 1.f)
		{
			// Lado de la puerta del asiento.
			EAVVehicleSide Side = EAVVehicleSide::Left;
			const TArray<FAVSeatInfo> Seats = Vehicle->GetSeats();
			if (Seats.IsValidIndex(TargetSeat))
			{
				const TArray<FAVDoorInfo> Doors = Vehicle->GetDoors();
				const int32 DoorIndex = Seats[TargetSeat].DoorIndex;
				if (Doors.IsValidIndex(DoorIndex))
				{
					Side = Doors[DoorIndex].Side;
				}
			}
			const float SideSign = Side == EAVVehicleSide::Right ? 1.f : -1.f;
			const FVector CharacterLocation = Vehicle->GetActorLocation() + Vehicle->GetActorRightVector() * (SideSign * CharacterSpawnDistance) + FVector(0.f, 0.f, 100.f);
			const FRotator FacingVehicle(0.f, (Vehicle->GetActorLocation() - CharacterLocation).Rotation().Yaw, 0.f);

			if (bUsePlayerPawn)
			{
				if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
				{
					if (AAVCharacter* PlayerCharacter = Cast<AAVCharacter>(PC->GetPawn()))
					{
						Character = PlayerCharacter;
						bUsingPlayerPawn = true;
						PlayerPawnOriginalTransform = PlayerCharacter->GetActorTransform();
						PlayerCharacter->SetActorLocationAndRotation(CharacterLocation, FacingVehicle, false, nullptr, ETeleportType::TeleportPhysics);
					}
				}
			}
			if (!Character)
			{
				Character = SpawnTestCharacter(FTransform(FacingVehicle, CharacterLocation), true);
			}
			if (!Character)
			{
				FailTest(TEXT("No se pudo obtener/spawnear el personaje de prueba."));
				return;
			}
			if (!Character->GetVehicleInteractionComponent())
			{
				FailTest(TEXT("AAVCharacter no tiene UAVVehicleInteractionComponent."));
				return;
			}
			OriginalController = Character->GetController();
			PhaseTime = 0.f;
		}
		else if (Character && PhaseTime >= 0.75f)
		{
			if (!Vehicle->IsSeatFree(TargetSeat))
			{
				FailTest(FString::Printf(TEXT("El asiento %d no esta libre antes de entrar."), TargetSeat));
				return;
			}
			Character->GetVehicleInteractionComponent()->RequestEnterVehicle(Vehicle.Get(), TargetSeat);
			Phase = EPhase::Entering;
			PhaseTime = 0.f;
		}
		break;
	}
	case EPhase::Entering:
	{
		if (Occupant && Occupant->GetVehicleState() == EAVCharacterVehicleState::InVehicle && Occupant->IsInVehicle())
		{
			EnterSeconds = PhaseTime;
			RecordMetric(TEXT("EnterSeconds"), EnterSeconds);
			if (!VerifyInVehicle())
			{
				return;
			}
			Phase = EPhase::InVehicle;
			PhaseTime = 0.f;
		}
		else if (PhaseTime > Timeout)
		{
			FailTest(FString::Printf(TEXT("No termino de entrar en %.1f s (estado %s)."), Timeout, *UEnum::GetValueAsString(LastObservedState)));
		}
		break;
	}
	case EPhase::InVehicle:
	{
		if (PhaseTime >= TimeInVehicle)
		{
			RequestExit();
			Phase = EPhase::Exiting;
			PhaseTime = 0.f;
		}
		break;
	}
	case EPhase::Exiting:
	{
		if (LastObservedState == EAVCharacterVehicleState::JumpingOut)
		{
			FailTest(TEXT("Salto del vehiculo (JumpingOut) estando detenido: deberia salir normal."));
			return;
		}
		if (Occupant && Occupant->GetVehicleState() == EAVCharacterVehicleState::None && !Occupant->IsInVehicle())
		{
			ExitSeconds = PhaseTime;
			RecordMetric(TEXT("ExitSeconds"), ExitSeconds);
			Phase = EPhase::Verifying;
			PhaseTime = 0.f;
		}
		else if (PhaseTime > Timeout)
		{
			FailTest(FString::Printf(TEXT("No termino de salir en %.1f s (estado %s)."), Timeout, *UEnum::GetValueAsString(LastObservedState)));
		}
		break;
	}
	case EPhase::Verifying:
	{
		// Medio segundo para que aterrice y el CMC vuelva a caminar.
		if (PhaseTime >= 0.5f)
		{
			Phase = EPhase::Done;
			if (VerifyOnFoot())
			{
				PassTest(FString::Printf(TEXT("Entrar/salir OK (asiento %d, %s): entrar %.2f s, salir %.2f s."),
					TargetSeat, bTargetIsDriver ? TEXT("conductor") : TEXT("pasajero"), EnterSeconds, ExitSeconds));
			}
		}
		break;
	}
	default:
		break;
	}
}

bool AAVFT_VehicleEnterExit::VerifyInVehicle()
{
	TArray<FString> Errors;
	IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character.Get());

	if (!Occupant || Occupant->GetCurrentVehicle() != Vehicle.Get())
	{
		Errors.Add(TEXT("GetCurrentVehicle no es el vehiculo de prueba"));
	}
	if (Occupant && Occupant->GetCurrentSeatIndex() != TargetSeat)
	{
		Errors.Add(FString::Printf(TEXT("GetCurrentSeatIndex=%d (esperado %d)"), Occupant->GetCurrentSeatIndex(), TargetSeat));
	}
	if (Vehicle->GetSeatOccupant(TargetSeat) != Character.Get())
	{
		Errors.Add(TEXT("el vehiculo no registra al personaje en el asiento"));
	}
	if (Vehicle->FindSeatIndexForPawn(Character.Get()) != TargetSeat)
	{
		Errors.Add(TEXT("FindSeatIndexForPawn no devuelve el asiento"));
	}
	if (Character->GetAttachParentActor() != Vehicle.Get())
	{
		Errors.Add(TEXT("el personaje no quedo adjunto al vehiculo"));
	}

	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (Movement && Movement->MovementMode != MOVE_None)
	{
		Errors.Add(FString::Printf(TEXT("CMC en %s (esperado None)"), *UEnum::GetValueAsString(Movement->MovementMode.GetValue())));
	}

	if (bTargetIsDriver && OriginalController)
	{
		if (Vehicle->GetController() != OriginalController.Get())
		{
			Errors.Add(TEXT("el controlador del personaje no posee el vehiculo (conductor)"));
		}
	}

	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	if (Capsule && Capsule->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
	{
		AddWarning(TEXT("La capsula del personaje sigue con colision dentro del vehiculo."));
	}

	if (Errors.Num() > 0)
	{
		FailTest(FString::Printf(TEXT("Estado InVehicle incorrecto: %s."), *FString::Join(Errors, TEXT("; "))));
		return false;
	}
	AddInfo(FString::Printf(TEXT("Dentro del vehiculo en %.2f s (asiento %d)."), EnterSeconds, TargetSeat));
	return true;
}

void AAVFT_VehicleEnterExit::RequestExit()
{
	IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character.Get());
	if (bTargetIsDriver)
	{
		// Camino real: la entrada de salir llega al vehiculo poseido (P03) y este se lo pide al ocupante (P13).
		if (bExitThroughVehicleRpc)
		{
			Vehicle->ServerRequestExit();
		}
		else if (Occupant)
		{
			Occupant->HandleExitRequest(Vehicle.Get());
		}
	}
	else if (UAVVehicleInteractionComponent* Interaction = Character->GetVehicleInteractionComponent())
	{
		Interaction->RequestExitVehicle();
	}
}

bool AAVFT_VehicleEnterExit::VerifyOnFoot()
{
	TArray<FString> Errors;
	IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character.Get());

	if (Occupant && (Occupant->IsInVehicle() || Occupant->GetCurrentVehicle() != nullptr))
	{
		Errors.Add(TEXT("el ocupante sigue asociado a un vehiculo"));
	}
	if (Occupant && Occupant->GetVehicleState() != EAVCharacterVehicleState::None)
	{
		Errors.Add(FString::Printf(TEXT("estado %s (esperado None)"), *UEnum::GetValueAsString(Occupant->GetVehicleState())));
	}
	if (!Vehicle->IsSeatFree(TargetSeat))
	{
		Errors.Add(TEXT("el asiento sigue ocupado o reservado"));
	}
	if (Vehicle->FindSeatIndexForPawn(Character.Get()) != INDEX_NONE)
	{
		Errors.Add(TEXT("el vehiculo todavia registra al personaje"));
	}
	if (Character->GetAttachParentActor() != nullptr)
	{
		Errors.Add(TEXT("el personaje sigue adjunto"));
	}

	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	if (!Capsule || !Capsule->IsCollisionEnabled())
	{
		Errors.Add(TEXT("la capsula quedo sin colision"));
	}

	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (!Movement || !(Movement->MovementMode == MOVE_Walking || Movement->MovementMode == MOVE_NavWalking || Movement->MovementMode == MOVE_Falling))
	{
		Errors.Add(FString::Printf(TEXT("CMC en %s (esperado Walking)"),
			Movement ? *UEnum::GetValueAsString(Movement->MovementMode.GetValue()) : TEXT("sin CMC")));
	}

	if (OriginalController && Character->GetController() != OriginalController.Get())
	{
		Errors.Add(TEXT("el controlador original no volvio a poseer al personaje"));
	}

	const float DistanceCm = FVector::Dist(Character->GetActorLocation(), Vehicle->GetActorLocation());
	if (DistanceCm > MaxExitDistance)
	{
		Errors.Add(FString::Printf(TEXT("quedo a %.0f cm del vehiculo (max %.0f)"), DistanceCm, MaxExitDistance));
	}

	const float TiltDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Character->GetActorUpVector(), FVector::UpVector)), -1.f, 1.f)));
	if (TiltDeg > 5.f)
	{
		Errors.Add(FString::Printf(TEXT("capsula inclinada %.1f grados"), TiltDeg));
	}

	RecordMetric(TEXT("ExitDistanceCm"), DistanceCm);

	if (Errors.Num() > 0)
	{
		FailTest(FString::Printf(TEXT("Estado a pie incorrecto tras salir: %s."), *FString::Join(Errors, TEXT("; "))));
		return false;
	}
	return true;
}

void AAVFT_VehicleEnterExit::OnAVTestFinished(EFunctionalTestResult TestResult)
{
	// Dejar al jugador a pie, poseido y donde estaba (el vehiculo se destruye solo).
	if (IsValid(Character))
	{
		if (IAVVehicleOccupantInterface* Occupant = UAVImpactLibrary::FindVehicleOccupant(Character.Get()))
		{
			if (Occupant->GetVehicleState() != EAVCharacterVehicleState::None && HasAuthority())
			{
				Occupant->ForceExitVehicle(false, FVector::ZeroVector);
			}
		}
		if (OriginalController && OriginalController->GetPawn() != Character.Get())
		{
			OriginalController->Possess(Character.Get());
		}
		if (bUsingPlayerPawn)
		{
			Character->SetActorTransform(PlayerPawnOriginalTransform, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	Vehicle = nullptr;
	Character = nullptr;
	OriginalController = nullptr;
}
