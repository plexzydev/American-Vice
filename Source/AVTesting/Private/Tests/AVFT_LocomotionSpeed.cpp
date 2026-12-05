// American Vice - prueba funcional: locomocion segun velocidad (P19).

#include "Tests/AVFT_LocomotionSpeed.h"
#include "Tests/AVTestHelpers.h"
#include "Character/AVCharacter.h"
#include "Locomotion/AVCharacterAnimInstance.h"
#include "Locomotion/AVLocomotionConfig.h"
#include "Locomotion/AVLocomotionTypes.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace AVLocomotionTestPrivate
{
	static FAVLocomotionTestPhase MakePhase(const TCHAR* Name, float InputScale, bool bSprint, bool bExpectMoving, EAVGait Gait, float Duration)
	{
		FAVLocomotionTestPhase Phase;
		Phase.Name = Name;
		Phase.InputScale = InputScale;
		Phase.bSprint = bSprint;
		Phase.bExpectMoving = bExpectMoving;
		Phase.ExpectedGait = Gait;
		Phase.Duration = Duration;
		return Phase;
	}

	/** Velocidad minima para considerar "en movimiento" (cm/s). */
	static constexpr float MovingSpeedThreshold = 10.f;
}

AAVFT_LocomotionSpeed::AAVFT_LocomotionSpeed(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	using namespace AVLocomotionTestPrivate;

	Description = TEXT("Mueve al personaje quieto/caminar/trotar/correr y verifica que el paso (AAVCharacter::GetGait) y los datos de animacion (Speed2D, Gait, bIsMoving) cambian con la velocidad.");
	TimeLimit = 40.f;

	Phases.Add(MakePhase(TEXT("Idle"), 0.f, false, false, EAVGait::Walk, 1.f));
	Phases.Add(MakePhase(TEXT("Walk"), -1.f, false, true, EAVGait::Walk, 2.f));
	Phases.Add(MakePhase(TEXT("Jog"), 1.f, false, true, EAVGait::Jog, 2.f));
	Phases.Add(MakePhase(TEXT("Sprint"), 1.f, true, true, EAVGait::Sprint, 2.5f));
	Phases.Add(MakePhase(TEXT("Stop"), 0.f, false, false, EAVGait::Walk, 1.5f));
}

void AAVFT_LocomotionSpeed::OnAVTestStart()
{
	PhaseIndex = 0;
	PhaseTime = 0.f;
	LastMovingSpeed = 0.f;
	bSettled = false;
	bWarnedNoAnimInstance = false;
	Character = nullptr;

	if (Phases.Num() == 0)
	{
		FailTest(TEXT("No hay fases configuradas."));
		return;
	}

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
	if (!Character)
	{
		FailTest(TEXT("No se pudo spawnear el personaje de prueba."));
		return;
	}

	MoveDirection = GetActorForwardVector().GetSafeNormal2D();
	if (MoveDirection.IsNearlyZero())
	{
		MoveDirection = FVector::ForwardVector;
	}
	Character->SetSprinting(false);
}

float AAVFT_LocomotionSpeed::ResolveInputScale(const FAVLocomotionTestPhase& PhaseDef) const
{
	if (PhaseDef.InputScale >= 0.f)
	{
		return FMath::Clamp(PhaseDef.InputScale, 0.f, 1.f);
	}

	// Escala analogica para la velocidad de caminar del config (MaxWalkSpeed del CMC = trote).
	const UAVLocomotionConfig* Config = Character->GetLocomotionConfig();
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const float MaxSpeed = Movement ? Movement->GetMaxSpeed() : 0.f;
	if (!Config || MaxSpeed <= KINDA_SMALL_NUMBER)
	{
		return 0.4f;
	}
	return FMath::Clamp(Config->WalkSpeed / MaxSpeed, 0.05f, 1.f);
}

void AAVFT_LocomotionSpeed::TickTest(float DeltaSeconds)
{
	if (!IsValid(Character))
	{
		FailTest(TEXT("El personaje de prueba desaparecio durante la prueba."));
		return;
	}

	// Esperar a que este en el piso antes de la primera fase.
	if (!bSettled)
	{
		PhaseTime += DeltaSeconds;
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if ((Movement && Movement->IsMovingOnGround() && PhaseTime >= SettleTime) || PhaseTime >= SettleTime + 3.f)
		{
			bSettled = true;
			PhaseTime = 0.f;
			Character->SetSprinting(Phases[0].bSprint);
		}
		return;
	}

	if (!Phases.IsValidIndex(PhaseIndex))
	{
		return;
	}

	const FAVLocomotionTestPhase& PhaseDef = Phases[PhaseIndex];
	const float InputScale = ResolveInputScale(PhaseDef);
	if (InputScale > 0.f)
	{
		Character->AddMovementInput(MoveDirection, InputScale);
	}

	PhaseTime += DeltaSeconds;
	if (PhaseTime < PhaseDef.Duration)
	{
		return;
	}

	if (!EvaluatePhase(PhaseDef))
	{
		return;
	}

	++PhaseIndex;
	PhaseTime = 0.f;
	if (Phases.IsValidIndex(PhaseIndex))
	{
		Character->SetSprinting(Phases[PhaseIndex].bSprint);
	}
	else
	{
		Character->SetSprinting(false);
		PassTest(FString::Printf(TEXT("Locomocion OK en %d fases."), Phases.Num()));
	}
}

bool AAVFT_LocomotionSpeed::EvaluatePhase(const FAVLocomotionTestPhase& PhaseDef)
{
	using namespace AVLocomotionTestPrivate;

	const float Speed = Character->GetVelocity().Size2D();
	const EAVGait Gait = Character->GetGait();
	const bool bMoving = Speed > MovingSpeedThreshold;
	TArray<FString> Errors;

	RecordMetric(FString::Printf(TEXT("%s_SpeedCmS"), *PhaseDef.Name), Speed);
	RecordMetric(FString::Printf(TEXT("%s_Gait"), *PhaseDef.Name), static_cast<float>(Gait));

	if (bMoving != PhaseDef.bExpectMoving)
	{
		Errors.Add(FString::Printf(TEXT("velocidad %.0f cm/s (se esperaba %s)"), Speed, PhaseDef.bExpectMoving ? TEXT("movimiento") : TEXT("quieto")));
	}
	if (PhaseDef.bExpectMoving)
	{
		if (Gait != PhaseDef.ExpectedGait)
		{
			Errors.Add(FString::Printf(TEXT("paso %s a %.0f cm/s (esperado %s)"),
				*UEnum::GetValueAsString(Gait), Speed, *UEnum::GetValueAsString(PhaseDef.ExpectedGait)));
		}
		if (bRequireIncreasingSpeed && LastMovingSpeed > 0.f && Speed <= LastMovingSpeed + 1.f)
		{
			Errors.Add(FString::Printf(TEXT("la velocidad no aumento respecto a la fase anterior (%.0f <= %.0f cm/s)"), Speed, LastMovingSpeed));
		}
		LastMovingSpeed = Speed;
	}
	if (PhaseDef.bSprint && !Character->IsSprinting())
	{
		Errors.Add(TEXT("IsSprinting() es false en la fase de sprint"));
	}

	// Datos del AnimInstance (lo que lee el AnimBP / Motion Matching).
	if (const UAVCharacterAnimInstance* Anim = FAVTestHelpers::GetAVAnimInstance(Character))
	{
		const FAVLocomotionAnimData& Data = Anim->GetLocomotionData();
		RecordMetric(FString::Printf(TEXT("%s_AnimSpeed2D"), *PhaseDef.Name), Data.Speed2D);

		if (Data.bIsMoving != PhaseDef.bExpectMoving)
		{
			Errors.Add(FString::Printf(TEXT("AnimInstance bIsMoving=%d (esperado %d)"), Data.bIsMoving ? 1 : 0, PhaseDef.bExpectMoving ? 1 : 0));
		}
		if (FMath::Abs(Data.Speed2D - Speed) > AnimSpeedTolerance)
		{
			Errors.Add(FString::Printf(TEXT("AnimInstance Speed2D %.0f vs personaje %.0f cm/s"), Data.Speed2D, Speed));
		}
		if (PhaseDef.bExpectMoving && Data.Gait != PhaseDef.ExpectedGait)
		{
			Errors.Add(FString::Printf(TEXT("AnimInstance Gait %s (esperado %s)"), *UEnum::GetValueAsString(Data.Gait), *UEnum::GetValueAsString(PhaseDef.ExpectedGait)));
		}
		if (PhaseDef.bSprint && !Data.bIsSprinting)
		{
			Errors.Add(TEXT("AnimInstance bIsSprinting=false en la fase de sprint"));
		}
		AddInfo(FString::Printf(TEXT("Fase %s: %.0f cm/s, paso %s, base MM %s."), *PhaseDef.Name, Speed,
			*UEnum::GetValueAsString(Gait), *UEnum::GetValueAsString(Data.DatabaseKey)));
	}
	else if (bRequireAnimInstanceData)
	{
		Errors.Add(TEXT("la malla no tiene UAVCharacterAnimInstance (falta malla de prueba o AnimBP)"));
	}
	else
	{
		if (!bWarnedNoAnimInstance)
		{
			bWarnedNoAnimInstance = true;
			AddWarning(TEXT("Sin UAVCharacterAnimInstance: solo se verifica el personaje (velocidad/paso)."));
		}
		AddInfo(FString::Printf(TEXT("Fase %s: %.0f cm/s, paso %s."), *PhaseDef.Name, Speed, *UEnum::GetValueAsString(Gait)));
	}

	if (Errors.Num() > 0)
	{
		Character->SetSprinting(false);
		FailTest(FString::Printf(TEXT("Fase '%s': %s."), *PhaseDef.Name, *FString::Join(Errors, TEXT("; "))));
		return false;
	}
	return true;
}

void AAVFT_LocomotionSpeed::OnAVTestFinished(EFunctionalTestResult TestResult)
{
	if (IsValid(Character))
	{
		Character->SetSprinting(false);
	}
	Character = nullptr;
}
