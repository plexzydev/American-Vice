// American Vice - movimiento del personaje con sprint/apuntado predichos (P10).
// Sprint y apuntado viajan en los flags comprimidos de los saved moves (FLAG_Custom_0/1): el servidor
// simula con la misma velocidad maxima que el cliente y no hay correcciones al cambiar de paso.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AVCharacterMovementComponent.generated.h"

class AAVCharacter;

UCLASS(ClassGroup = (AV))
class AVANIMATION_API UAVCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UAVCharacterMovementComponent(const FObjectInitializer& ObjectInitializer);

	//~ UCharacterMovementComponent
	virtual float GetMaxSpeed() const override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	//~

	/** Intencion de sprint (cliente duenio / servidor para IA). */
	void SetWantsToSprint(bool bWants) { bWantsToSprint = bWants; }

	/** Intencion de apuntar (cliente duenio / servidor para IA). */
	void SetWantsToAim(bool bWants) { bWantsToAim = bWants; }

	bool WantsToSprint() const { return bWantsToSprint; }
	bool WantsToAim() const { return bWantsToAim; }

	/** Apuntado que afecta al movimiento (en proxies simulados usa el estado replicado del personaje). */
	bool IsAimEffective() const;

	/** Sprint que afecta al movimiento (agachado/apuntado lo bloquean). */
	bool IsSprintEffective() const;

	/** Leido/escrito por los saved moves. */
	uint8 bWantsToSprint : 1;
	uint8 bWantsToAim : 1;

private:
	const AAVCharacter* GetAVCharacterOwner() const;
};
