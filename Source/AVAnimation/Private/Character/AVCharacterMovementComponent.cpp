// American Vice - movimiento del personaje con sprint/apuntado predichos (P10).

#include "Character/AVCharacterMovementComponent.h"
#include "Character/AVCharacter.h"
#include "Locomotion/AVLocomotionConfig.h"
#include "GameFramework/Character.h"

namespace AVCharacterMovement
{
	/** Saved move con los flags de sprint/apuntado. */
	class FAVSavedMove_Character : public FSavedMove_Character
	{
	public:
		using Super = FSavedMove_Character;

		uint8 bSavedWantsToSprint : 1;
		uint8 bSavedWantsToAim : 1;

		FAVSavedMove_Character()
			: bSavedWantsToSprint(0)
			, bSavedWantsToAim(0)
		{
		}

		virtual void Clear() override
		{
			Super::Clear();
			bSavedWantsToSprint = 0;
			bSavedWantsToAim = 0;
		}

		virtual uint8 GetCompressedFlags() const override
		{
			uint8 Result = Super::GetCompressedFlags();
			if (bSavedWantsToSprint)
			{
				Result |= FLAG_Custom_0;
			}
			if (bSavedWantsToAim)
			{
				Result |= FLAG_Custom_1;
			}
			return Result;
		}

		virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override
		{
			const FAVSavedMove_Character* Other = static_cast<const FAVSavedMove_Character*>(NewMove.Get());
			if (Other && (bSavedWantsToSprint != Other->bSavedWantsToSprint || bSavedWantsToAim != Other->bSavedWantsToAim))
			{
				return false;
			}
			return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
		}

		virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
		{
			Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
			if (const UAVCharacterMovementComponent* Movement = C ? Cast<UAVCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
			{
				bSavedWantsToSprint = Movement->bWantsToSprint;
				bSavedWantsToAim = Movement->bWantsToAim;
			}
		}

		virtual void PrepMoveFor(ACharacter* C) override
		{
			Super::PrepMoveFor(C);
			if (UAVCharacterMovementComponent* Movement = C ? Cast<UAVCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
			{
				Movement->bWantsToSprint = bSavedWantsToSprint;
				Movement->bWantsToAim = bSavedWantsToAim;
			}
		}
	};

	/** Datos de prediccion del cliente que reservan nuestros saved moves. */
	class FAVNetworkPredictionData_Client_Character : public FNetworkPredictionData_Client_Character
	{
	public:
		using Super = FNetworkPredictionData_Client_Character;

		explicit FAVNetworkPredictionData_Client_Character(const UCharacterMovementComponent& ClientMovement)
			: Super(ClientMovement)
		{
		}

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return FSavedMovePtr(new FAVSavedMove_Character());
		}
	};
}

UAVCharacterMovementComponent::UAVCharacterMovementComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bWantsToSprint = 0;
	bWantsToAim = 0;
}

const AAVCharacter* UAVCharacterMovementComponent::GetAVCharacterOwner() const
{
	return Cast<AAVCharacter>(GetCharacterOwner());
}

bool UAVCharacterMovementComponent::IsAimEffective() const
{
	const AAVCharacter* AVCharacter = GetAVCharacterOwner();
	if (!AVCharacter)
	{
		return bWantsToAim;
	}

	// Proxies simulados: no tienen saved moves, se usa el estado replicado.
	if (AVCharacter->GetLocalRole() == ROLE_SimulatedProxy)
	{
		return AVCharacter->IsAiming();
	}

	return bWantsToAim && AVCharacter->CanAimNow();
}

bool UAVCharacterMovementComponent::IsSprintEffective() const
{
	const AAVCharacter* AVCharacter = GetAVCharacterOwner();
	if (!AVCharacter)
	{
		return bWantsToSprint && !IsCrouching();
	}

	if (AVCharacter->GetLocalRole() == ROLE_SimulatedProxy)
	{
		return AVCharacter->IsSprinting();
	}

	if (!bWantsToSprint || IsCrouching() || !AVCharacter->CanSprintNow())
	{
		return false;
	}

	const UAVLocomotionConfig* Config = AVCharacter->GetLocomotionConfig();
	if (Config && Config->bAimingBlocksSprint && IsAimEffective())
	{
		return false;
	}
	return true;
}

float UAVCharacterMovementComponent::GetMaxSpeed() const
{
	// Solo se modifica la locomocion en suelo; nadar/volar/caer usan los valores del CMC.
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking)
	{
		return Super::GetMaxSpeed();
	}

	const AAVCharacter* AVCharacter = GetAVCharacterOwner();
	const UAVLocomotionConfig* Config = AVCharacter ? AVCharacter->GetLocomotionConfig() : nullptr;
	if (!Config)
	{
		return Super::GetMaxSpeed();
	}

	float Speed = Config->JogSpeed;
	if (IsCrouching())
	{
		Speed = Config->CrouchSpeed;
	}
	else if (IsAimEffective())
	{
		Speed = Config->AimingSpeed;
	}
	else if (IsSprintEffective())
	{
		Speed = Config->SprintSpeed;
	}

	const float Wounded = FMath::Clamp(AVCharacter->GetWoundedAmount(), 0.f, 1.f);
	Speed *= FMath::Lerp(1.f, Config->WoundedSpeedScale, Wounded);

	return FMath::Max(Speed, 0.f);
}

void UAVCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);

	bWantsToSprint = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsToAim = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
}

FNetworkPredictionData_Client* UAVCharacterMovementComponent::GetPredictionData_Client() const
{
	if (ClientPredictionData == nullptr)
	{
		UAVCharacterMovementComponent* MutableThis = const_cast<UAVCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new AVCharacterMovement::FAVNetworkPredictionData_Client_Character(*this);
	}
	return ClientPredictionData;
}
