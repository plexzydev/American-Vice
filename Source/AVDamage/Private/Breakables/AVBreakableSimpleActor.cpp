// American Vice - rompible liviano sin Chaos Destruction (P09).

#include "Breakables/AVBreakableSimpleActor.h"
#include "Breakables/AVBreakableDefinition.h"
#include "Breakables/AVBreakableSettings.h"
#include "Breakables/AVBreakableSubsystem.h"
#include "AVLog.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

AAVBreakableSimpleActor::AAVBreakableSimpleActor()
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	SetRootComponent(SceneRoot);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(SceneRoot);
	// Movable: puede volverse dinamica entera al romperse.
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Mesh->SetGenerateOverlapEvents(true);
}

UStaticMeshComponent* AAVBreakableSimpleActor::GetMeshComponent() const
{
	return Mesh.Get();
}

UPrimitiveComponent* AAVBreakableSimpleActor::GetIntactCollisionComponent() const
{
	return Mesh.Get();
}

void AAVBreakableSimpleActor::PostInitializeComponents()
{
	if (Mesh)
	{
		MeshInitialRelativeTransform = Mesh->GetRelativeTransform();
	}
	Super::PostInitializeComponents();
}

void AAVBreakableSimpleActor::HideIntactMesh()
{
	if (!Mesh)
	{
		return;
	}
	if (Mesh->IsSimulatingPhysics())
	{
		Mesh->SetSimulatePhysics(false);
	}
	Mesh->SetVisibility(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	bWholeMeshDynamic = false;
}

void AAVBreakableSimpleActor::SimulateBreakLocal(const FAVBreakState& State)
{
	// FX y sonido.
	Super::SimulateBreakLocal(State);

	if (!Mesh)
	{
		return;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();
	UAVBreakableSubsystem* Subsystem = UAVBreakableSubsystem::Get(this);
	const bool bSimulateDebris = Subsystem && ShouldSimulateDebris(State);
	const float Lifetime = Def->GetEffectiveDebrisLifetime();
	FRandomStream Stream(GetDebrisSeed(State));

	// ---- Variante "malla entera dinamica" (postes, senales) ----
	if (Def->bBecomeDynamicWhole)
	{
		if (bSimulateDebris && Mesh->GetStaticMesh() && Subsystem->TryAcquirePieces(1))
		{
			ConfigureDebrisCollision(Mesh.Get());
			Mesh->SetSimulatePhysics(true);
			if (Mesh->IsSimulatingPhysics())
			{
				const FVector Velocity = ComputeDebrisVelocity(State, Mesh->GetMass(), Stream);
				Mesh->AddImpulse(Velocity, NAME_None, true);

				// Vuelco alrededor del eje perpendicular al empuje.
				FVector TipAxis = FVector::CrossProduct(FVector::UpVector, FVector(State.ImpulseDirection));
				if (TipAxis.Normalize())
				{
					Mesh->AddAngularImpulseInRadians(TipAxis * FMath::DegreesToRadians(Def->DebrisAngularSpeedDeg) * 0.5f, NAME_None, true);
				}

				bWholeMeshDynamic = true;
				Subsystem->RegisterDebris(Mesh.Get(), Lifetime);
				return;
			}

			// La malla no tiene colision simple: no puede simular.
			UE_LOG(LogAVBreakables, Warning, TEXT("%s: la malla no puede simular fisica (falta colision simple). Se oculta."), *GetName());
			Subsystem->ReleasePieces(1);
		}

		HideIntactMesh();
		return;
	}

	// ---- Variante piezas ----
	const FBoxSphereBounds IntactBounds = Mesh->Bounds;
	const FTransform IntactTransform = Mesh->GetComponentTransform();
	HideIntactMesh();

	if (!bSimulateDebris)
	{
		return;
	}

	TArray<UStaticMesh*, TInlineAllocator<8>> PieceMeshes;
	for (const TSoftObjectPtr<UStaticMesh>& SoftMesh : Def->SimplePieceMeshes)
	{
		if (SoftMesh.IsNull())
		{
			continue;
		}
		// Precargadas en BeginPlay (RequestPreload); la carga sincronica es solo el caso raro.
		UStaticMesh* PieceMesh = SoftMesh.Get();
		if (!PieceMesh)
		{
			PieceMesh = SoftMesh.LoadSynchronous();
		}
		if (PieceMesh)
		{
			PieceMeshes.Add(PieceMesh);
		}
	}

	bool bUsingFallback = false;
	int32 Desired = 0;
	if (PieceMeshes.Num() > 0)
	{
		Desired = PieceMeshes.Num() * FMath::Max(1, Def->PieceCopies);
	}
	else if (Mesh->GetStaticMesh() && Def->FallbackPieceCount > 0)
	{
		// Sin mallas de piezas: copias reducidas de la malla intacta.
		PieceMeshes.Add(Mesh->GetStaticMesh());
		Desired = Def->FallbackPieceCount;
		bUsingFallback = true;
	}

	const int32 MaxPerBreak = Settings ? FMath::Max(0, Settings->MaxPiecesPerBreak) : 12;
	Desired = FMath::Min(Desired, MaxPerBreak);
	if (Desired <= 0 || PieceMeshes.Num() == 0)
	{
		return;
	}

	const int32 Granted = Subsystem->AcquirePiecesUpTo(Desired);
	const FVector Extent = IntactBounds.BoxExtent;

	for (int32 Index = 0; Index < Granted; ++Index)
	{
		UStaticMesh* PieceMesh = PieceMeshes[Index % PieceMeshes.Num()];

		FTransform PieceTransform = IntactTransform;
		if (bUsingFallback)
		{
			// Repartidas dentro de los bounds, rotacion aleatoria.
			const FVector Offset(
				Stream.FRandRange(-1.0, 1.0) * Extent.X * 0.5,
				Stream.FRandRange(-1.0, 1.0) * Extent.Y * 0.5,
				Stream.FRandRange(-1.0, 1.0) * Extent.Z * 0.5);
			PieceTransform.SetLocation(IntactBounds.Origin + Offset);
			PieceTransform.SetRotation(FRotator(Stream.FRandRange(-180.0, 180.0), Stream.FRandRange(-180.0, 180.0), Stream.FRandRange(-180.0, 180.0)).Quaternion());
			PieceTransform.SetScale3D(IntactTransform.GetScale3D() * Def->FallbackPieceScale);
		}
		else if (Index >= PieceMeshes.Num())
		{
			// Piezas modeladas en su lugar: las copias extra se desplazan un poco para no solaparse.
			PieceTransform.AddToTranslation(Stream.VRand() * Extent.GetMin() * 0.25);
		}

		UStaticMeshComponent* Piece = SpawnPiece(PieceMesh, PieceTransform, State, Stream);
		if (Piece)
		{
			Subsystem->RegisterDebris(Piece, Lifetime);
		}
		else
		{
			Subsystem->ReleasePieces(1);
		}
	}
}

UStaticMeshComponent* AAVBreakableSimpleActor::SpawnPiece(UStaticMesh* PieceMesh, const FTransform& WorldTransform, const FAVBreakState& State, FRandomStream& Stream)
{
	if (!PieceMesh)
	{
		return nullptr;
	}

	const UAVBreakableDefinition* Def = GetEffectiveDefinition();
	const UAVBreakableSettings* Settings = UAVBreakableSettings::Get();

	// Componente local, transitorio y NO replicado.
	UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	if (!Piece)
	{
		return nullptr;
	}

	Piece->SetMobility(EComponentMobility::Movable);
	Piece->SetStaticMesh(PieceMesh);
	Piece->SetCanEverAffectNavigation(false);
	Piece->SetCastShadow(Settings && Settings->bDebrisCastShadows);
	ConfigureDebrisCollision(Piece);
	Piece->SetWorldTransform(WorldTransform);
	Piece->RegisterComponent();
	Piece->SetSimulatePhysics(true);

	if (!Piece->IsSimulatingPhysics())
	{
		// Malla sin colision simple.
		Piece->DestroyComponent();
		return nullptr;
	}

	const FVector Velocity = ComputeDebrisVelocity(State, Piece->GetMass(), Stream);
	Piece->AddImpulse(Velocity, NAME_None, true);
	Piece->AddAngularImpulseInRadians(Stream.VRand() * FMath::DegreesToRadians(Def->DebrisAngularSpeedDeg), NAME_None, true);

	SpawnedPieces.Add(Piece);
	return Piece;
}

void AAVBreakableSimpleActor::CleanupDebrisPiece(UPrimitiveComponent* Piece)
{
	if (!Piece)
	{
		return;
	}

	if (Piece == Mesh.Get())
	{
		// La malla intacta no se destruye: se oculta hasta el reset.
		HideIntactMesh();
		return;
	}

	if (UStaticMeshComponent* StaticPiece = Cast<UStaticMeshComponent>(Piece))
	{
		SpawnedPieces.Remove(StaticPiece);
	}
	Super::CleanupDebrisPiece(Piece);
}

void AAVBreakableSimpleActor::RestoreIntactLocal()
{
	// Borra las piezas registradas (incluida la malla entera si estaba dinamica).
	Super::RestoreIntactLocal();

	for (UStaticMeshComponent* Piece : SpawnedPieces)
	{
		if (Piece)
		{
			Piece->DestroyComponent();
		}
	}
	SpawnedPieces.Reset();

	if (!Mesh)
	{
		return;
	}

	if (Mesh->IsSimulatingPhysics())
	{
		Mesh->SetSimulatePhysics(false);
	}
	if (Mesh->GetAttachParent() != SceneRoot.Get())
	{
		Mesh->AttachToComponent(SceneRoot.Get(), FAttachmentTransformRules::KeepRelativeTransform);
	}
	Mesh->SetRelativeTransform(MeshInitialRelativeTransform, false, nullptr, ETeleportType::ResetPhysics);
	Mesh->SetVisibility(true);
	ApplyIntactCollision(Mesh.Get());
	bWholeMeshDynamic = false;
}
