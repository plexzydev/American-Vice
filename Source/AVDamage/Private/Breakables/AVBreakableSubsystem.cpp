// American Vice - presupuesto y limpieza de piezas de rompibles (P09).

#include "Breakables/AVBreakableSubsystem.h"
#include "Breakables/AVBreakableActor.h"
#include "Breakables/AVBreakableDefinition.h"
#include "Breakables/AVBreakableSettings.h"
#include "AVLog.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

UAVBreakableSubsystem* UAVBreakableSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UAVBreakableSubsystem>() : nullptr;
}

bool UAVBreakableSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Solo mundos de juego (no editor ni previews).
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UAVBreakableSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Entries.Reset();
	Breakables.Reset();
	ActivePieces = 0;
	ActiveGeometryCollections = 0;
	CleanupAccumulator = 0.f;
}

void UAVBreakableSubsystem::Deinitialize()
{
	Entries.Reset();
	Breakables.Reset();
	ActivePieces = 0;
	ActiveGeometryCollections = 0;
	for (TSharedPtr<FStreamableHandle>& Handle : PreloadHandles)
	{
		if (Handle.IsValid())
		{
			Handle->ReleaseHandle();
		}
	}
	PreloadHandles.Reset();
	RequestedPreloads.Reset();
	Super::Deinitialize();
}

TStatId UAVBreakableSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAVBreakableSubsystem, STATGROUP_Tickables);
}

double UAVBreakableSubsystem::GetNow() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

int32 UAVBreakableSubsystem::GetMaxActivePieces() const
{
	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	return Settings ? FMath::Max(0, Settings->MaxActivePieces) : 150;
}

// ---------------------------------------------------------------------------------------------
// Presupuesto
// ---------------------------------------------------------------------------------------------

bool UAVBreakableSubsystem::TryAcquirePieces(int32 Count)
{
	if (Count <= 0)
	{
		return true;
	}

	const int32 Max = GetMaxActivePieces();
	if (Count > Max)
	{
		return false;
	}

	int32 Free = Max - ActivePieces;
	if (Free < Count)
	{
		const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
		if (!Settings || !Settings->bEvictOldestWhenFull)
		{
			return false;
		}
		EvictOldestPieces(Count - Free);
		Free = Max - ActivePieces;
		if (Free < Count)
		{
			return false;
		}
	}

	ActivePieces += Count;
	return true;
}

int32 UAVBreakableSubsystem::AcquirePiecesUpTo(int32 Desired)
{
	if (Desired <= 0)
	{
		return 0;
	}

	const int32 Max = GetMaxActivePieces();
	const int32 Wanted = FMath::Min(Desired, Max);
	int32 Free = Max - ActivePieces;
	if (Free < Wanted)
	{
		const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
		if (Settings && Settings->bEvictOldestWhenFull)
		{
			EvictOldestPieces(Wanted - Free);
			Free = Max - ActivePieces;
		}
	}

	const int32 Granted = FMath::Clamp(Free, 0, Wanted);
	ActivePieces += Granted;
	return Granted;
}

void UAVBreakableSubsystem::ReleasePieces(int32 Count)
{
	if (Count <= 0)
	{
		return;
	}
	ActivePieces = FMath::Max(0, ActivePieces - Count);
}

void UAVBreakableSubsystem::RegisterDebris(UPrimitiveComponent* Piece, float Lifetime)
{
	if (!Piece)
	{
		// La pieza no existe: devolver el cupo que el llamador reservo.
		ReleasePieces(1);
		return;
	}

	FAVDebrisEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Piece = Piece;
	Entry.Owner = Piece->GetOwner();
	Entry.ExpireTime = GetNow() + FMath::Max(0.1f, Lifetime);
	Entry.PieceCost = 1;
	Entry.bGeometryCollectionSlot = false;
}

bool UAVBreakableSubsystem::AcquireAndRegisterGeometryCollection(UPrimitiveComponent* GeometryCollection, float Lifetime)
{
	if (!GeometryCollection)
	{
		return false;
	}

	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	const int32 Max = Settings ? FMath::Max(0, Settings->MaxActiveGeometryCollections) : 6;
	if (Max <= 0)
	{
		return false;
	}

	if (ActiveGeometryCollections >= Max)
	{
		if (!Settings || !Settings->bEvictOldestWhenFull || !EvictOldestGeometryCollection())
		{
			return false;
		}
	}

	++ActiveGeometryCollections;

	FAVDebrisEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Piece = GeometryCollection;
	Entry.Owner = GeometryCollection->GetOwner();
	Entry.ExpireTime = GetNow() + FMath::Max(0.1f, Lifetime);
	Entry.PieceCost = 0;
	Entry.bGeometryCollectionSlot = true;
	return true;
}

void UAVBreakableSubsystem::FinishEntry(const FAVDebrisEntry& Entry, bool bCleanup)
{
	if (Entry.PieceCost > 0)
	{
		ReleasePieces(Entry.PieceCost);
	}
	if (Entry.bGeometryCollectionSlot)
	{
		ActiveGeometryCollections = FMath::Max(0, ActiveGeometryCollections - 1);
	}

	if (!bCleanup)
	{
		return;
	}

	UPrimitiveComponent* Piece = Entry.Piece.Get();
	if (!Piece)
	{
		return;
	}

	if (AAVBreakableActor* Breakable = Cast<AAVBreakableActor>(Piece->GetOwner()))
	{
		Breakable->CleanupDebrisPiece(Piece);
	}
	else
	{
		Piece->DestroyComponent();
	}
}

int32 UAVBreakableSubsystem::EvictOldestPieces(int32 Needed)
{
	int32 Freed = 0;
	// El array esta en orden de llegada: se recorre desde el mas viejo.
	for (int32 Index = 0; Index < Entries.Num() && Freed < Needed; )
	{
		if (Entries[Index].PieceCost > 0)
		{
			const FAVDebrisEntry Entry = Entries[Index];
			Entries.RemoveAt(Index);
			Freed += Entry.PieceCost;
			FinishEntry(Entry, true);
		}
		else
		{
			++Index;
		}
	}
	return Freed;
}

bool UAVBreakableSubsystem::EvictOldestGeometryCollection()
{
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Entries[Index].bGeometryCollectionSlot)
		{
			const FAVDebrisEntry Entry = Entries[Index];
			Entries.RemoveAt(Index);
			FinishEntry(Entry, true);
			return true;
		}
	}
	return false;
}

void UAVBreakableSubsystem::UnregisterDebrisOwnedBy(const AActor* Owner, bool bCleanup)
{
	if (!Owner)
	{
		return;
	}

	// Se juntan primero para que CleanupDebrisPiece no modifique el array mientras se recorre.
	TArray<FAVDebrisEntry, TInlineAllocator<16>> Removed;
	for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
	{
		if (Entries[Index].Owner.Get() == Owner)
		{
			Removed.Add(Entries[Index]);
			Entries.RemoveAt(Index);
		}
	}

	for (const FAVDebrisEntry& Entry : Removed)
	{
		FinishEntry(Entry, bCleanup);
	}
}

// ---------------------------------------------------------------------------------------------
// Limpieza periodica
// ---------------------------------------------------------------------------------------------

void UAVBreakableSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	const float Interval = Settings ? FMath::Max(0.05f, Settings->CleanupInterval) : 0.25f;

	CleanupAccumulator += DeltaTime;
	if (CleanupAccumulator < Interval)
	{
		return;
	}
	CleanupAccumulator = 0.f;

	const double Now = GetNow();

	FVector ViewLocation = FVector::ZeroVector;
	const bool bHasView = GetLocalViewLocation(ViewLocation);
	const float CullDistance = Settings ? Settings->DebrisCullDistance : 8000.f;
	const double CullDistanceSq = bHasView && CullDistance > 0.f ? FMath::Square((double)CullDistance) : -1.0;

	TArray<FAVDebrisEntry, TInlineAllocator<16>> Expired;
	TArray<bool, TInlineAllocator<16>> ExpiredNeedsCleanup;

	for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
	{
		const FAVDebrisEntry& Entry = Entries[Index];
		UPrimitiveComponent* Piece = Entry.Piece.Get();

		bool bRemove = false;
		bool bCleanup = true;
		if (!Piece || !Piece->IsRegistered())
		{
			// Destruida por fuera (actor borrado, streaming): solo devolver presupuesto.
			bRemove = true;
			bCleanup = false;
		}
		else if (Now >= Entry.ExpireTime)
		{
			bRemove = true;
		}
		else if (CullDistanceSq > 0.0 && FVector::DistSquared(Piece->GetComponentLocation(), ViewLocation) > CullDistanceSq)
		{
			bRemove = true;
		}

		if (bRemove)
		{
			Expired.Add(Entry);
			ExpiredNeedsCleanup.Add(bCleanup);
			Entries.RemoveAt(Index);
		}
	}

	for (int32 Index = 0; Index < Expired.Num(); ++Index)
	{
		FinishEntry(Expired[Index], ExpiredNeedsCleanup[Index]);
	}
}

// ---------------------------------------------------------------------------------------------
// Rompibles
// ---------------------------------------------------------------------------------------------

void UAVBreakableSubsystem::RegisterBreakable(AAVBreakableActor* Breakable)
{
	if (Breakable)
	{
		Breakables.AddUnique(Breakable);
	}
}

void UAVBreakableSubsystem::UnregisterBreakable(AAVBreakableActor* Breakable)
{
	Breakables.RemoveAllSwap([Breakable](const TWeakObjectPtr<AAVBreakableActor>& Item)
	{
		return !Item.IsValid() || Item.Get() == Breakable;
	});
}

void UAVBreakableSubsystem::ResetAllBreakables()
{
	const UWorld* World = GetWorld();
	const bool bIsClient = World && World->GetNetMode() == NM_Client;

	int32 NumReset = 0;
	if (!bIsClient)
	{
		// Copia: ResetBreakable no modifica la lista, pero un BP enganchado al delegado podria.
		const TArray<TWeakObjectPtr<AAVBreakableActor>> Snapshot = Breakables;
		for (const TWeakObjectPtr<AAVBreakableActor>& Weak : Snapshot)
		{
			if (AAVBreakableActor* Breakable = Weak.Get())
			{
				if (Breakable->HasAuthority())
				{
					Breakable->ResetBreakable();
					++NumReset;
				}
			}
		}
	}

	// Cualquier pieza que haya quedado (de actores ya intactos o en clientes) se borra.
	TArray<FAVDebrisEntry> Remaining = MoveTemp(Entries);
	Entries.Reset();
	for (const FAVDebrisEntry& Entry : Remaining)
	{
		FinishEntry(Entry, true);
	}

	UE_LOG(LogAVBreakables, Log, TEXT("ResetAllBreakables: %d rompibles repuestos (cliente=%d)."), NumReset, bIsClient ? 1 : 0);
}

// ---------------------------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------------------------

void UAVBreakableSubsystem::RequestPreload(const UAVBreakableDefinition* Definition)
{
	const UWorld* World = GetWorld();
	if (!Definition || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	TArray<FSoftObjectPath> Paths;
	auto AddPath = [this, &Paths](const FSoftObjectPath& Path)
	{
		if (Path.IsValid() && !RequestedPreloads.Contains(Path))
		{
			RequestedPreloads.Add(Path);
			Paths.Add(Path);
		}
	};

	AddPath(Definition->BreakFX.ToSoftObjectPath());
	AddPath(Definition->BreakSound.ToSoftObjectPath());
	for (const TSoftObjectPtr<UStaticMesh>& PieceMesh : Definition->SimplePieceMeshes)
	{
		AddPath(PieceMesh.ToSoftObjectPath());
	}

	if (Paths.Num() > 0)
	{
		TSharedPtr<FStreamableHandle> Handle = StreamableManager.RequestAsyncLoad(MoveTemp(Paths));
		if (Handle.IsValid())
		{
			PreloadHandles.Add(Handle);
		}
	}
}

bool UAVBreakableSubsystem::GetLocalViewLocation(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController() && PC->PlayerCameraManager)
		{
			OutLocation = PC->PlayerCameraManager->GetCameraLocation();
			return true;
		}
	}
	return false;
}

bool UAVBreakableSubsystem::IsWithinDebrisDistance(const FVector& Location) const
{
	FVector ViewLocation;
	if (!GetLocalViewLocation(ViewLocation))
	{
		return false;
	}
	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	const float CullDistance = Settings ? Settings->DebrisCullDistance : 8000.f;
	if (CullDistance <= 0.f)
	{
		return true;
	}
	return FVector::DistSquared(Location, ViewLocation) <= FMath::Square((double)CullDistance);
}
