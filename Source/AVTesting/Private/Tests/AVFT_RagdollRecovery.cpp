// American Vice - prueba funcional: ragdoll + levantarse (P19).

#include "Tests/AVFT_RagdollRecovery.h"
#include "Tests/AVTestHelpers.h"
#include "Character/AVCharacter.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "Recovery/AVRagdollRecoveryComponent.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"

AAVFT_RagdollRecovery::AAVFT_RagdollRecovery(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Description = TEXT("Tira al personaje en ragdoll completo y verifica que se activa, que se levanta dentro de RecoveryTimeout y que termina parado, caminando y sobre el piso.");
	TimeLimit = 30.f;
}

void AAVFT_RagdollRecovery::OnAVTestStart()
{
	Phase = EPhase::Settling;
	PhaseTime = 0.f;
	TimeToActivate = -1.f;
	TimeToRecoveryStart = -1.f;
	VerifyDelay = 0.f;
	bRecoveryFinishedEvent = false;
	bRecoveryStartedSeen = false;
	bForcedRecovery = false;
	bBoundDelegates = false;
	Character = nullptr;

	if (bUsePlayerPawn)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			Character = Cast<AAVCharacter>(PC->GetPawn());
		}
	}
	if (!Character)
	{
		const FTransform SpawnTransform(GetActorRotation(), GetActorLocation() + FVector(0.f, 0.f, 100.f));
		Character = SpawnTestCharacter(SpawnTransform, true);
	}

	FString Reason;
	if (!FAVTestHelpers::HasRagdollContent(Character, Reason))
	{
		SkipTest(Reason);
		return;
	}

	UAVActiveRagdollComponent* Ragdoll = Character->GetRagdollComponent();
	UAVRagdollRecoveryComponent* Recovery = Character->GetRecoveryComponent();
	if (!Ragdoll || !Recovery)
	{
		FailTest(TEXT("AAVCharacter no tiene UAVActiveRagdollComponent o UAVRagdollRecoveryComponent."));
		return;
	}

	Recovery->OnRecoveryFinished.AddDynamic(this, &AAVFT_RagdollRecovery::HandleRecoveryFinished);
	Ragdoll->OnRagdollStateChanged.AddDynamic(this, &AAVFT_RagdollRecovery::HandleRagdollStateChanged);
	bBoundDelegates = true;

	SpawnLocation = Character->GetActorLocation();
}

void AAVFT_RagdollRecovery::HandleRecoveryFinished()
{
	bRecoveryFinishedEvent = true;
}

void AAVFT_RagdollRecovery::HandleRagdollStateChanged(EAVRagdollState OldState, EAVRagdollState NewState)
{
	if (NewState == EAVRagdollState::Recovering && !bRecoveryStartedSeen && Phase == EPhase::WaitingRecovery)
	{
		bRecoveryStartedSeen = true;
		TimeToRecoveryStart = GetElapsedTestTime() - RagdollStartTime;
	}
}

void AAVFT_RagdollRecovery::TickTest(float DeltaSeconds)
{
	if (!IsValid(Character))
	{
		FailTest(TEXT("El personaje de prueba desaparecio durante la prueba."));
		return;
	}

	UAVActiveRagdollComponent* Ragdoll = Character->GetRagdollComponent();
	UAVRagdollRecoveryComponent* Recovery = Character->GetRecoveryComponent();
	if (!Ragdoll || !Recovery)
	{
		FailTest(TEXT("Faltan componentes de ragdoll/recuperacion."));
		return;
	}

	PhaseTime += DeltaSeconds;
	const EAVRagdollState State = Ragdoll->GetRagdollState();

	switch (Phase)
	{
	case EPhase::Settling:
	{
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		const bool bGrounded = Movement && Movement->IsMovingOnGround();
		if ((bGrounded && PhaseTime >= SettleTime) || PhaseTime >= SettleTime + 2.f)
		{
			SpawnLocation = Character->GetActorLocation();
			const FVector Velocity = GetActorTransform().TransformVectorNoScale(InitialVelocity);
			RagdollStartTime = GetElapsedTestTime();
			Ragdoll->StartFullRagdoll(Velocity);
			Phase = EPhase::WaitingActivation;
			PhaseTime = 0.f;
		}
		break;
	}
	case EPhase::WaitingActivation:
	{
		const bool bFullRagdoll = State == EAVRagdollState::Falling || State == EAVRagdollState::Unconscious;
		if (Ragdoll->IsRagdollActive() && bFullRagdoll)
		{
			TimeToActivate = PhaseTime;
			RecordMetric(TEXT("RagdollActivationSeconds"), TimeToActivate);
			AddInfo(FString::Printf(TEXT("Ragdoll activo (%s) en %.3f s."), *UEnum::GetValueAsString(State), TimeToActivate));
			Phase = EPhase::WaitingRecovery;
			PhaseTime = 0.f;
		}
		else if (PhaseTime > ActivationTimeout)
		{
			FailTest(FString::Printf(TEXT("El ragdoll no se activo en %.2f s (estado %s, activo=%d). Presupuesto de ragdolls lleno?"),
				ActivationTimeout, *UEnum::GetValueAsString(State), Ragdoll->IsRagdollActive() ? 1 : 0));
		}
		break;
	}
	case EPhase::WaitingRecovery:
	{
		if (State == EAVRagdollState::Dead)
		{
			FailTest(TEXT("El personaje murio durante la prueba (la caida no debe matar)."));
			return;
		}

		if (!bRecoveryStartedSeen && (Recovery->IsRecovering() || State == EAVRagdollState::Recovering))
		{
			bRecoveryStartedSeen = true;
			TimeToRecoveryStart = GetElapsedTestTime() - RagdollStartTime;
		}

		// Si P07 no se levanta solo (bAutoRecover=false), pedirlo explicitamente.
		if (!bRecoveryStartedSeen && !bForcedRecovery && ForceRecoveryAfter >= 0.f && PhaseTime >= ForceRecoveryAfter)
		{
			bForcedRecovery = true;
			AddInfo(TEXT("No se levanto solo: se llama RequestRecovery()."));
			Ragdoll->RequestRecovery();
		}

		const bool bBackToNormal = State == EAVRagdollState::Normal && !Recovery->IsRecovering() && !Ragdoll->IsRagdollActive();
		if (bRecoveryFinishedEvent || (bRecoveryStartedSeen && bBackToNormal))
		{
			const float TotalSeconds = GetElapsedTestTime() - RagdollStartTime;
			RecordMetric(TEXT("RecoveryTotalSeconds"), TotalSeconds);
			if (TimeToRecoveryStart >= 0.f)
			{
				RecordMetric(TEXT("TimeToRecoveryStartSeconds"), TimeToRecoveryStart);
			}
			RecordMetric(TEXT("ForcedRecovery"), bForcedRecovery ? 1.f : 0.f);
			Phase = EPhase::Verifying;
			PhaseTime = 0.f;
		}
		else if (GetElapsedTestTime() - RagdollStartTime > RecoveryTimeout)
		{
			FailTest(FString::Printf(TEXT("No termino de levantarse en %.1f s (estado %s, recuperando=%d, en reposo=%d)."),
				RecoveryTimeout, *UEnum::GetValueAsString(State), Recovery->IsRecovering() ? 1 : 0, Ragdoll->IsAtRest() ? 1 : 0));
		}
		break;
	}
	case EPhase::Verifying:
	{
		// Un par de frames para que el CMC vuelva a caminar.
		if (PhaseTime >= 0.3f)
		{
			Phase = EPhase::Done;
			VerifyFinalState();
		}
		break;
	}
	default:
		break;
	}
}

void AAVFT_RagdollRecovery::VerifyFinalState()
{
	TArray<FString> Errors;

	UAVActiveRagdollComponent* Ragdoll = Character->GetRagdollComponent();
	UAVRagdollRecoveryComponent* Recovery = Character->GetRecoveryComponent();

	if (Ragdoll->GetRagdollState() != EAVRagdollState::Normal)
	{
		Errors.Add(FString::Printf(TEXT("estado final %s (esperado Normal)"), *UEnum::GetValueAsString(Ragdoll->GetRagdollState())));
	}
	if (Ragdoll->IsRagdollActive())
	{
		Errors.Add(TEXT("el ragdoll sigue activo"));
	}
	if (Recovery->IsRecovering())
	{
		Errors.Add(TEXT("sigue recuperandose"));
	}

	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (!Movement || !(Movement->MovementMode == MOVE_Walking || Movement->MovementMode == MOVE_NavWalking))
	{
		Errors.Add(FString::Printf(TEXT("modo de movimiento %s (esperado Walking)"),
			Movement ? *UEnum::GetValueAsString(Movement->MovementMode.GetValue()) : TEXT("sin CMC")));
	}

	const float TiltDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Character->GetActorUpVector(), FVector::UpVector)), -1.f, 1.f)));
	if (TiltDeg > MaxFinalTiltDeg)
	{
		Errors.Add(FString::Printf(TEXT("capsula inclinada %.1f grados"), TiltDeg));
	}

	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	if (!Capsule || !Capsule->IsCollisionEnabled())
	{
		Errors.Add(TEXT("la capsula quedo sin colision"));
	}

	const float DropCm = SpawnLocation.Z - Character->GetActorLocation().Z;
	if (DropCm > MaxDropBelowSpawn)
	{
		Errors.Add(FString::Printf(TEXT("termino %.0f cm por debajo del punto de inicio (atraveso el piso?)"), DropCm));
	}

	const float TravelMeters = FVector::Dist2D(Character->GetActorLocation(), SpawnLocation) / 100.f;
	RecordMetric(TEXT("FinalTiltDeg"), TiltDeg);
	RecordMetric(TEXT("TravelMeters"), TravelMeters);

	if (Errors.Num() > 0)
	{
		FailTest(FString::Printf(TEXT("Estado final incorrecto tras levantarse: %s."), *FString::Join(Errors, TEXT("; "))));
	}
	else
	{
		PassTest(FString::Printf(TEXT("Ragdoll + recuperacion OK (desplazamiento %.2f m)."), TravelMeters));
	}
}

void AAVFT_RagdollRecovery::OnAVTestFinished(EFunctionalTestResult TestResult)
{
	if (bBoundDelegates && IsValid(Character))
	{
		if (UAVRagdollRecoveryComponent* Recovery = Character->GetRecoveryComponent())
		{
			Recovery->OnRecoveryFinished.RemoveDynamic(this, &AAVFT_RagdollRecovery::HandleRecoveryFinished);
		}
		if (UAVActiveRagdollComponent* Ragdoll = Character->GetRagdollComponent())
		{
			Ragdoll->OnRagdollStateChanged.RemoveDynamic(this, &AAVFT_RagdollRecovery::HandleRagdollStateChanged);
		}
	}
	bBoundDelegates = false;
	Character = nullptr;
}
