// American Vice - rompible con Chaos Destruction (P09).

#include "Breakables/AVBreakableGeometryCollectionActor.h"
#include "Breakables/AVBreakableDefinition.h"
#include "Breakables/AVBreakableSubsystem.h"
#include "AVLog.h"
#include "Chaos/ChaosEngineInterface.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollectionSimulationTypes.h"

AAVBreakableGeometryCollectionActor::AAVBreakableGeometryCollectionActor()
{
	GeometryCollection = CreateDefaultSubobject<UGeometryCollectionComponent>(TEXT("GeometryCollection"));
	SetRootComponent(GeometryCollection);
	GeometryCollection->SetMobility(EComponentMobility::Movable);

	// Quieta (cinematica) y sin fracturas locales por choque: solo el servidor decide cuando se rompe.
	GeometryCollection->ObjectType = EObjectStateTypeEnum::Chaos_Object_Kinematic;
	GeometryCollection->bEnableDamageFromCollision = false;
}

UGeometryCollectionComponent* AAVBreakableGeometryCollectionActor::GetGeometryCollectionComponent() const
{
	return GeometryCollection.Get();
}

UPrimitiveComponent* AAVBreakableGeometryCollectionActor::GetIntactCollisionComponent() const
{
	return GeometryCollection.Get();
}

void AAVBreakableGeometryCollectionActor::HideGeometryCollection()
{
	if (!GeometryCollection)
	{
		return;
	}
	GeometryCollection->SetVisibility(false);
	GeometryCollection->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	bFractureActive = false;
}

void AAVBreakableGeometryCollectionActor::SimulateBreakLocal(const FAVBreakState& State)
{
	// FX y sonido.
	Super::SimulateBreakLocal(State);

	if (!GeometryCollection)
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this);

	const bool bCanSimulate = Subsystem
		&& GeometryCollection->GetRestCollection() != nullptr
		&& ShouldSimulateDebris(State);

	// Servidor dedicado, lejos, ruptura vieja o sin cupo: solo desaparece (sin costo de simulacion).
	if (!bCanSimulate || !Subsystem->AcquireAndRegisterGeometryCollection(GeometryCollection.Get(), Def->GetEffectiveDebrisLifetime()))
	{
		HideGeometryCollection();
		return;
	}

	bFractureActive = true;

	// Fragmentos cosmeticos: no empujan pawns ni vehiculos (no hay desincronizacion de gameplay).
	ConfigureDebrisCollision(GeometryCollection.Get());

	// Liberar anclajes cinematicos y partir los clusters.
	GeometryCollection->RemoveAllAnchors();
	GeometryCollection->CrumbleActiveClusters();

	FRandomStream Stream(GetDebrisSeed(State));
	const FVector Velocity = ComputeDebrisVelocity(State, Def->DebrisReferenceMassKg, Stream);
	const float Speed = static_cast<float>(Velocity.Size());
	const float RadialFraction = FMath::Clamp(RadialImpulseFraction, 0.f, 1.f);
	const float Radius = FMath::Max(50.f, static_cast<float>(GeometryCollection->Bounds.SphereRadius) * RadialImpulseRadiusScale);

	// Empuje direccional uniforme + radial desde el punto de impacto (cambios de velocidad).
	if (RadialFraction < 1.f)
	{
		GeometryCollection->AddImpulse(Velocity * (1.f - RadialFraction), NAME_None, true);
	}
	if (RadialFraction > 0.f)
	{
		GeometryCollection->AddRadialImpulse(FVector(State.ImpactLocation), Radius, Speed * RadialFraction, ERadialImpulseFalloff::RIF_Linear, true);
	}
}

void AAVBreakableGeometryCollectionActor::CleanupDebrisPiece(UPrimitiveComponent* Piece)
{
	if (Piece && Piece == GeometryCollection.Get())
	{
		// La coleccion no se destruye: se oculta hasta el reset.
		HideGeometryCollection();
		return;
	}
	Super::CleanupDebrisPiece(Piece);
}

void AAVBreakableGeometryCollectionActor::RestoreIntactLocal()
{
	// Libera el cupo de simulacion (y oculta).
	Super::RestoreIntactLocal();

	if (!GeometryCollection)
	{
		return;
	}

	if (GeometryCollection->GetRestCollection())
	{
		// Vuelve a intacta: reinicia la coleccion dinamica y recrea el estado fisico (cinematico).
		GeometryCollection->ResetState();
	}

	GeometryCollection->SetVisibility(true);
	ApplyIntactCollision(GeometryCollection.Get());
	bFractureActive = false;
}
