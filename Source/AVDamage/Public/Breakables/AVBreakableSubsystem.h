// American Vice - presupuesto y limpieza de piezas de rompibles (P09). Uno por mundo, en cada maquina.
// Las piezas son LOCALES (no replicadas): este subsistema limita cuantas hay, las borra por vida/distancia
// y lleva la lista de rompibles para ResetAllBreakables (sin iterar actores del mundo).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/StreamableManager.h"
#include "AVBreakableSubsystem.generated.h"

class AActor;
class AAVBreakableActor;
class UAVBreakableDefinition;
class UPrimitiveComponent;

UCLASS()
class AVDAMAGE_API UAVBreakableSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UAVBreakableSubsystem* Get(const UObject* WorldContext);

	// ---- Presupuesto de piezas ----

	/** Reserva Count piezas (todo o nada). Si esta lleno y bEvictOldestWhenFull, borra las mas viejas. */
	bool TryAcquirePieces(int32 Count);

	/** Reserva hasta Desired piezas; devuelve cuantas se otorgaron (puede ser 0). */
	int32 AcquirePiecesUpTo(int32 Desired);

	/** Devuelve piezas reservadas que no se llegaron a registrar. */
	void ReleasePieces(int32 Count);

	/** Registra una pieza ya reservada (1 pieza) para limpieza automatica por vida y distancia. */
	void RegisterDebris(UPrimitiveComponent* Piece, float Lifetime);

	/** Reserva un cupo de Geometry Collection activa y la registra para limpieza. false = sin cupo (no simular). */
	bool AcquireAndRegisterGeometryCollection(UPrimitiveComponent* GeometryCollection, float Lifetime);

	/** Quita del registro (y libera el presupuesto de) todas las piezas de Owner. bCleanup: ademas las limpia (CleanupDebrisPiece). */
	void UnregisterDebrisOwnedBy(const AActor* Owner, bool bCleanup);

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	int32 GetActivePieceCount() const { return ActivePieces; }

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	int32 GetMaxActivePieces() const;

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	int32 GetActiveGeometryCollectionCount() const { return ActiveGeometryCollections; }

	UFUNCTION(BlueprintPure, Category = "AV|Breakable")
	int32 GetNumRegisteredBreakables() const { return Breakables.Num(); }

	// ---- Rompibles ----

	/** [Autoridad] Repone todos los rompibles del mundo (P18 / reinicio de temporada). En clientes solo borra piezas locales. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AV|Breakable")
	void ResetAllBreakables();

	void RegisterBreakable(AAVBreakableActor* Breakable);
	void UnregisterBreakable(AAVBreakableActor* Breakable);

	// ---- Utilidades para los rompibles ----

	/** Precarga asincronica de FX/sonido/mallas de una definicion (solo maquinas con render). */
	void RequestPreload(const UAVBreakableDefinition* Definition);

	/** Ubicacion de la camara del primer jugador local. false en servidor dedicado. */
	bool GetLocalViewLocation(FVector& OutLocation) const;

	/** true si hay jugador local y Location esta dentro de DebrisCullDistance. */
	bool IsWithinDebrisDistance(const FVector& Location) const;

	// ---- UTickableWorldSubsystem ----
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return Entries.Num() > 0; }   // sin piezas no hay tick
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FAVDebrisEntry
	{
		TWeakObjectPtr<UPrimitiveComponent> Piece;
		TWeakObjectPtr<AActor> Owner;
		double ExpireTime = 0.0;
		int32 PieceCost = 0;
		bool bGeometryCollectionSlot = false;
	};

	/** Libera presupuesto de la entrada y (si bCleanup) limpia la pieza. La entrada ya debe estar fuera del array. */
	void FinishEntry(const FAVDebrisEntry& Entry, bool bCleanup);

	/** Borra las piezas mas viejas hasta liberar Needed cupos. Devuelve cuantos libero. */
	int32 EvictOldestPieces(int32 Needed);

	/** Borra la Geometry Collection activa mas vieja. */
	bool EvictOldestGeometryCollection();

	double GetNow() const;

	/** Registro en orden de llegada (indice 0 = mas viejo). */
	TArray<FAVDebrisEntry> Entries;

	TArray<TWeakObjectPtr<AAVBreakableActor>> Breakables;

	int32 ActivePieces = 0;
	int32 ActiveGeometryCollections = 0;
	float CleanupAccumulator = 0.f;

	FStreamableManager StreamableManager;
	TArray<TSharedPtr<FStreamableHandle>> PreloadHandles;
	TSet<FSoftObjectPath> RequestedPreloads;
};
