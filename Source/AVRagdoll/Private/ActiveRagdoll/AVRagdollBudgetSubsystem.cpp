// American Vice - presupuesto local de ragdolls.

#include "ActiveRagdoll/AVRagdollBudgetSubsystem.h"
#include "ActiveRagdoll/AVActiveRagdollComponent.h"
#include "ActiveRagdoll/AVRagdollSettings.h"
#include "AVLog.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"

void UAVRagdollBudgetSubsystem::Deinitialize()
{
	FullSlots.Reset();
	PartialSlots.Reset();
	Super::Deinitialize();
}

bool UAVRagdollBudgetSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

UAVRagdollBudgetSubsystem* UAVRagdollBudgetSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine)
	{
		return nullptr;
	}
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UAVRagdollBudgetSubsystem>() : nullptr;
}

int32 UAVRagdollBudgetSubsystem::GetMaxFullRagdolls() const
{
	const UAVRagdollSettings* Settings = UAVRagdollSettings::Get();
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_DedicatedServer)
	{
		return FMath::Max(0, Settings->MaxFullRagdollsDedicatedServer);
	}
	return FMath::Max(0, Settings->MaxFullRagdolls);
}

int32 UAVRagdollBudgetSubsystem::GetMaxPartialRagdolls() const
{
	return FMath::Max(0, UAVRagdollSettings::Get()->MaxPartialRagdolls);
}

void UAVRagdollBudgetSubsystem::CompactSlots()
{
	FullSlots.RemoveAllSwap([](const FAVRagdollBudgetSlot& Slot) { return !Slot.Component.IsValid(); });
	PartialSlots.RemoveAllSwap([](const FAVRagdollBudgetSlot& Slot) { return !Slot.Component.IsValid(); });
}

void UAVRagdollBudgetSubsystem::GatherViewLocations(TArray<FVector, TInlineAllocator<4>>& OutLocations) const
{
	OutLocations.Reset();
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// Solo controladores locales (en dedicado no hay ninguno): pocas entradas, no itera actores.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController())
		{
			FVector ViewLocation;
			FRotator ViewRotation;
			PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
			OutLocations.Add(ViewLocation);
		}
	}
}

float UAVRagdollBudgetSubsystem::ComputeViewDistanceSq(const UAVActiveRagdollComponent* Component, const TArray<FVector, TInlineAllocator<4>>& Views)
{
	if (!Component || Views.Num() == 0)
	{
		return 0.f;
	}
	const FVector Location = Component->GetPelvisLocation();
	float Best = TNumericLimits<float>::Max();
	for (const FVector& View : Views)
	{
		Best = FMath::Min(Best, static_cast<float>(FVector::DistSquared(View, Location)));
	}
	return Best;
}

float UAVRagdollBudgetSubsystem::GetNearestViewDistanceSquared(const FVector& Location) const
{
	TArray<FVector, TInlineAllocator<4>> Views;
	GatherViewLocations(Views);
	if (Views.Num() == 0)
	{
		return -1.f;
	}
	float Best = TNumericLimits<float>::Max();
	for (const FVector& View : Views)
	{
		Best = FMath::Min(Best, static_cast<float>(FVector::DistSquared(View, Location)));
	}
	return Best;
}

bool UAVRagdollBudgetSubsystem::IsWithinSimulationDistance(const FVector& Location) const
{
	const float MaxDistance = UAVRagdollSettings::Get()->MaxSimulationDistance;
	if (MaxDistance <= 0.f)
	{
		return true;
	}
	const float DistSq = GetNearestViewDistanceSquared(Location);
	return DistSq < 0.f || DistSq <= FMath::Square(MaxDistance);
}

int32 UAVRagdollBudgetSubsystem::FindEvictionCandidate(const TArray<FAVRagdollBudgetSlot>& Slots, int32 Priority, float RequesterDistSq,
	const TArray<FVector, TInlineAllocator<4>>& Views, bool bUsePriority)
{
	int32 BestIndex = INDEX_NONE;
	int32 BestPriority = TNumericLimits<int32>::Max();
	float BestDistSq = -1.f;
	double BestStart = TNumericLimits<double>::Max();

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FAVRagdollBudgetSlot& Slot = Slots[Index];
		const UAVActiveRagdollComponent* Comp = Slot.Component.Get();
		if (!Comp)
		{
			continue;
		}
		const int32 SlotPriority = bUsePriority ? Slot.Priority : 0;
		const float SlotDistSq = ComputeViewDistanceSq(Comp, Views);

		// Solo pierde si tiene menos prioridad, o igual prioridad y esta mas lejos que quien pide.
		const bool bLoses = (SlotPriority < Priority) || (SlotPriority == Priority && SlotDistSq > RequesterDistSq);
		if (!bLoses)
		{
			continue;
		}

		// Peor candidato: menor prioridad, luego mas lejos, luego mas viejo.
		const bool bWorse = (SlotPriority < BestPriority)
			|| (SlotPriority == BestPriority && SlotDistSq > BestDistSq)
			|| (SlotPriority == BestPriority && FMath::IsNearlyEqual(SlotDistSq, BestDistSq) && Slot.StartTime < BestStart);
		if (BestIndex == INDEX_NONE || bWorse)
		{
			BestIndex = Index;
			BestPriority = SlotPriority;
			BestDistSq = SlotDistSq;
			BestStart = Slot.StartTime;
		}
	}
	return BestIndex;
}

bool UAVRagdollBudgetSubsystem::RequestFullRagdollSlot(UAVActiveRagdollComponent* Requester, int32 Priority)
{
	if (!Requester)
	{
		return false;
	}
	CompactSlots();

	for (FAVRagdollBudgetSlot& Slot : FullSlots)
	{
		if (Slot.Component.Get() == Requester)
		{
			Slot.Priority = Priority;
			return true;
		}
	}

	const int32 MaxFull = GetMaxFullRagdolls();
	if (MaxFull <= 0)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	if (FullSlots.Num() >= MaxFull)
	{
		TArray<FVector, TInlineAllocator<4>> Views;
		GatherViewLocations(Views);
		const float RequesterDistSq = ComputeViewDistanceSq(Requester, Views);
		const int32 VictimIndex = FindEvictionCandidate(FullSlots, Priority, RequesterDistSq, Views, /*bUsePriority=*/true);
		if (VictimIndex == INDEX_NONE)
		{
			UE_LOG(LogAVRagdoll, Verbose, TEXT("Budget: sin cupo completo para %s (prioridad %d)."), *GetNameSafe(Requester->GetOwner()), Priority);
			return false;
		}

		UAVActiveRagdollComponent* Victim = FullSlots[VictimIndex].Component.Get();
		FullSlots.RemoveAtSwap(VictimIndex);
		UE_LOG(LogAVRagdoll, Verbose, TEXT("Budget: %s expulsa a %s."), *GetNameSafe(Requester->GetOwner()), Victim ? *GetNameSafe(Victim->GetOwner()) : TEXT("None"));
		if (Victim)
		{
			Victim->HandleBudgetSlotRevoked();
		}
	}

	// Si tenia cupo parcial, se convierte en completo.
	PartialSlots.RemoveAllSwap([Requester](const FAVRagdollBudgetSlot& Slot) { return Slot.Component.Get() == Requester; });

	FAVRagdollBudgetSlot& NewSlot = FullSlots.AddDefaulted_GetRef();
	NewSlot.Component = Requester;
	NewSlot.Priority = Priority;
	NewSlot.StartTime = Now;
	return true;
}

bool UAVRagdollBudgetSubsystem::RequestPartialSlot(UAVActiveRagdollComponent* Requester)
{
	if (!Requester)
	{
		return false;
	}
	CompactSlots();

	if (HasFullSlot(Requester) || HasPartialSlot(Requester))
	{
		return true;
	}

	const int32 MaxPartial = GetMaxPartialRagdolls();
	if (MaxPartial <= 0)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	if (PartialSlots.Num() >= MaxPartial)
	{
		// Parciales: solo cuenta la distancia (lo cercano a la camara se ve mas).
		TArray<FVector, TInlineAllocator<4>> Views;
		GatherViewLocations(Views);
		const float RequesterDistSq = ComputeViewDistanceSq(Requester, Views);
		const int32 VictimIndex = FindEvictionCandidate(PartialSlots, 0, RequesterDistSq, Views, /*bUsePriority=*/false);
		if (VictimIndex == INDEX_NONE)
		{
			return false;
		}
		UAVActiveRagdollComponent* Victim = PartialSlots[VictimIndex].Component.Get();
		PartialSlots.RemoveAtSwap(VictimIndex);
		if (Victim)
		{
			Victim->HandleBudgetSlotRevoked();
		}
	}

	FAVRagdollBudgetSlot& NewSlot = PartialSlots.AddDefaulted_GetRef();
	NewSlot.Component = Requester;
	NewSlot.Priority = 0;
	NewSlot.StartTime = Now;
	return true;
}

void UAVRagdollBudgetSubsystem::ReleaseSlot(UAVActiveRagdollComponent* Requester)
{
	if (!Requester)
	{
		return;
	}
	FullSlots.RemoveAllSwap([Requester](const FAVRagdollBudgetSlot& Slot) { return !Slot.Component.IsValid() || Slot.Component.Get() == Requester; });
	PartialSlots.RemoveAllSwap([Requester](const FAVRagdollBudgetSlot& Slot) { return !Slot.Component.IsValid() || Slot.Component.Get() == Requester; });
}

int32 UAVRagdollBudgetSubsystem::GetActiveFullRagdolls() const
{
	int32 Count = 0;
	for (const FAVRagdollBudgetSlot& Slot : FullSlots)
	{
		Count += Slot.Component.IsValid() ? 1 : 0;
	}
	return Count;
}

int32 UAVRagdollBudgetSubsystem::GetActivePartialRagdolls() const
{
	int32 Count = 0;
	for (const FAVRagdollBudgetSlot& Slot : PartialSlots)
	{
		Count += Slot.Component.IsValid() ? 1 : 0;
	}
	return Count;
}

bool UAVRagdollBudgetSubsystem::HasFullSlot(const UAVActiveRagdollComponent* Component) const
{
	return Component && FullSlots.ContainsByPredicate([Component](const FAVRagdollBudgetSlot& Slot) { return Slot.Component.Get() == Component; });
}

bool UAVRagdollBudgetSubsystem::HasPartialSlot(const UAVActiveRagdollComponent* Component) const
{
	return Component && PartialSlots.ContainsByPredicate([Component](const FAVRagdollBudgetSlot& Slot) { return Slot.Component.Get() == Component; });
}
