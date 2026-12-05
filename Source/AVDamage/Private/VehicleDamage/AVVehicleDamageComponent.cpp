// American Vice - danio de vehiculos por zonas (P08).

#include "VehicleDamage/AVVehicleDamageComponent.h"
#include "VehicleDamage/AVVehicleDamageDefinition.h"
#include "VehicleDamage/AVVehicleDamageSettings.h"
#include "VehicleDamage/AVVehicleDamageSubsystem.h"
#include "VehicleDamage/AVDetachedPartActor.h"
#include "AVImpactLibrary.h"
#include "AVLog.h"
#include "Interfaces/AVImpactReceiver.h"
#include "Interfaces/AVVehicleInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "Chaos/ChaosEngineInterface.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

namespace AVVehicleDamagePrivate
{
	static constexpr float CmPerSecToKmh = 0.036f;

	static float EvalCurveOr(const FRuntimeFloatCurve& Curve, float X, float Fallback)
	{
		const FRichCurve* Rich = Curve.GetRichCurveConst();
		if (Rich && Rich->GetNumKeys() > 0)
		{
			return Rich->Eval(X, Fallback);
		}
		return Fallback;
	}

	template <typename T>
	static T* LoadSoft(const TSoftObjectPtr<T>& Soft)
	{
		if (Soft.IsNull())
		{
			return nullptr;
		}
		T* Loaded = Soft.Get();
		return Loaded ? Loaded : Soft.LoadSynchronous();
	}

	static bool HasBit(uint32 Mask, int32 Index)
	{
		return Index >= 0 && Index < 32 && (Mask & (1u << Index)) != 0;
	}

	static void SetBit(uint32& Mask, int32 Index)
	{
		if (Index >= 0 && Index < 32)
		{
			Mask |= (1u << Index);
		}
	}

	/** El actor (o algun componente) recibe impactos AV: vale la pena llamar ApplyImpactToActor. */
	static bool ReceivesAVImpacts(const AActor* Actor)
	{
		if (!Actor)
		{
			return false;
		}
		const UClass* ActorClass = Actor->GetClass();
		if (ActorClass->ImplementsInterface(UAVDamageable::StaticClass()) || ActorClass->ImplementsInterface(UAVImpactReceiver::StaticClass()))
		{
			return true;
		}
		return Actor->FindComponentByInterface(UAVDamageable::StaticClass()) != nullptr
			|| Actor->FindComponentByInterface(UAVImpactReceiver::StaticClass()) != nullptr;
	}
}

using namespace AVVehicleDamagePrivate;

UAVVehicleDamageComponent::UAVVehicleDamageComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

void UAVVehicleDamageComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UAVVehicleDamageComponent, DamageState);
}

const UAVVehicleDamageDefinition* UAVVehicleDamageComponent::GetDamageDefinition() const
{
	return Definition;
}

// ---------------------------------------------------------------------------------------------------------------
// Inicializacion
// ---------------------------------------------------------------------------------------------------------------

void UAVVehicleDamageComponent::InitializeDamage(const UAVVehicleDamageDefinition* InDefinition, USkeletalMeshComponent* InMesh, int32 InNumWheels)
{
	// Resolver definicion: parametro -> settings -> default de codigo.
	const UAVVehicleDamageDefinition* Resolved = InDefinition;
	if (!Resolved)
	{
		if (const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get())
		{
			Resolved = LoadSoft(Settings->DefaultDamageDefinition);
		}
	}
	if (!Resolved)
	{
		static bool bWarnedMissingDefinition = false;
		if (!bWarnedMissingDefinition)
		{
			bWarnedMissingDefinition = true;
			UE_LOG(LogAVDamage, Warning, TEXT("UAVVehicleDamageComponent: sin UAVVehicleDamageDefinition (ni en settings); se usan defaults de codigo (%s)."),
				*GetNameSafe(GetOwner()));
		}
		if (!RuntimeDefaultDefinition)
		{
			RuntimeDefaultDefinition = NewObject<UAVVehicleDamageDefinition>(this, NAME_None, RF_Transient);
		}
		Resolved = RuntimeDefaultDefinition;
	}

	const bool bDefinitionChanged = (Definition.Get() != Resolved);

	// Si ya habia visuales aplicados, volver a cero antes de reconfigurar.
	if (bInitialized && ShouldRunVisuals())
	{
		RestoreAllVisuals();
	}

	UnbindMeshEvents();
	Definition = const_cast<UAVVehicleDamageDefinition*>(Resolved);
	OwnerMesh = InMesh;

	if (Definition->Parts.Num() > AVVehicleDamage::MaxParts || Definition->Glass.Num() > AVVehicleDamage::MaxGlass)
	{
		UE_LOG(LogAVDamage, Warning, TEXT("%s: mas de %d partes/vidrios; se ignoran los sobrantes."), *GetNameSafe(Definition.Get()), AVVehicleDamage::MaxParts);
	}

	// Ruedas: de la definicion o defaults de P03.
	NumWheels = FMath::Clamp(InNumWheels, 0, AVVehicleDamage::MaxWheels);
	ResolvedWheels.Reset();
	if (Definition->Wheels.Num() > 0)
	{
		for (const FAVWheelDamageConfig& Wheel : Definition->Wheels)
		{
			if (Wheel.WheelIndex >= 0 && Wheel.WheelIndex < AVVehicleDamage::MaxWheels)
			{
				ResolvedWheels.Add(Wheel);
				NumWheels = FMath::Max(NumWheels, Wheel.WheelIndex + 1);
			}
		}
	}
	else
	{
		static const FName DefaultWheelBones[] = { TEXT("wheel_fl"), TEXT("wheel_fr"), TEXT("wheel_rl"), TEXT("wheel_rr") };
		for (int32 Index = 0; Index < NumWheels; ++Index)
		{
			FAVWheelDamageConfig Wheel;
			Wheel.WheelIndex = Index;
			Wheel.WheelBone = Index < static_cast<int32>(UE_ARRAY_COUNT(DefaultWheelBones)) ? DefaultWheelBones[Index] : NAME_None;
			ResolvedWheels.Add(Wheel);
		}
	}
	NumWheels = FMath::Min(NumWheels, AVVehicleDamage::MaxWheels);

	// Caja local y masa (para zona de impacto y velocidad de cierre).
	LocalBoundsCenter = FVector::ZeroVector;
	LocalBoundsExtent = FVector(230.f, 95.f, 75.f);
	if (OwnerMesh)
	{
		if (const USkeletalMesh* MeshAsset = OwnerMesh->GetSkeletalMeshAsset())
		{
			const FBoxSphereBounds Bounds = MeshAsset->GetImportedBounds();
			if (Bounds.BoxExtent.GetMin() > 1.f)
			{
				LocalBoundsCenter = Bounds.Origin;
				LocalBoundsExtent = Bounds.BoxExtent;
			}
		}
		const float Mass = OwnerMesh->IsSimulatingPhysics() ? OwnerMesh->GetMass() : 0.f;
		CachedMass = Mass > 1.f ? Mass : 1500.f;
	}

	// Servidor: estado nuevo si es la primera vez o cambio la definicion.
	bool bStateReset = false;
	if (HasAuthorityOwner() && (!bInitialized || bDefinitionChanged || DamageState.ZoneHealth.Num() != AVVehicleDamage::NumZones))
	{
		const uint8 PrevCounter = DamageState.RepairCounter;
		DamageState = MakePristineState();
		DamageState.RepairCounter = bInitialized ? static_cast<uint8>(PrevCounter + 1) : PrevCounter;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(FireTimerHandle);
		}
		ForwardCooldowns.Reset();
		bStateReset = true;
	}

	// Base de comparacion local: vehiculo intacto.
	LastAppliedState = MakePristineState();
	LastAppliedState.RepairCounter = DamageState.RepairCounter;
	for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
	{
		CurrentDeform[Zone] = 0.f;
		TargetDeform[Zone] = 0.f;
	}
	BoneDisplacements.Reset();
	bDestroyedMaterialApplied = false;

	bInitialized = true;

	if (HasAuthorityOwner())
	{
		BindMeshEvents();
		LastSampledVelocity = GetCurrentVelocity();
	}

	if (ShouldRunVisuals())
	{
		PreloadCosmeticAssets();
	}

	HandleStateChanged(/*bInitial*/ true);

	if (bStateReset)
	{
		if (AActor* Owner = GetOwner())
		{
			Owner->FlushNetDormancy();
		}
	}

	UE_LOG(LogAVDamage, Verbose, TEXT("InitializeDamage %s def=%s wheels=%d"), *GetNameSafe(GetOwner()), *GetNameSafe(Definition.Get()), NumWheels);
}

FAVVehicleDamageNetState UAVVehicleDamageComponent::MakePristineState() const
{
	FAVVehicleDamageNetState State;
	State.ZoneHealth.SetNum(AVVehicleDamage::NumZones);
	for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
	{
		const EAVVehicleZone ZoneEnum = static_cast<EAVVehicleZone>(Zone);
		State.ZoneHealth[Zone].Zone = ZoneEnum;
		State.ZoneHealth[Zone].Health = GetZoneMaxHealth(ZoneEnum);
	}
	State.Health = Definition ? Definition->MaxHealth : 1000.f;
	return State;
}

void UAVVehicleDamageComponent::BindMeshEvents()
{
	if (!OwnerMesh || bMeshEventsBound)
	{
		return;
	}
	OwnerMesh->SetNotifyRigidBodyCollision(true);
	OwnerMesh->OnComponentHit.AddDynamic(this, &UAVVehicleDamageComponent::OnMeshHit);

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	if (Settings && Settings->bDetectPedestrianOverlaps)
	{
		OwnerMesh->SetGenerateOverlapEvents(true);
		OwnerMesh->OnComponentBeginOverlap.AddDynamic(this, &UAVVehicleDamageComponent::OnMeshBeginOverlap);
	}
	bMeshEventsBound = true;
}

void UAVVehicleDamageComponent::UnbindMeshEvents()
{
	if (OwnerMesh && bMeshEventsBound)
	{
		OwnerMesh->OnComponentHit.RemoveDynamic(this, &UAVVehicleDamageComponent::OnMeshHit);
		OwnerMesh->OnComponentBeginOverlap.RemoveDynamic(this, &UAVVehicleDamageComponent::OnMeshBeginOverlap);
	}
	bMeshEventsBound = false;
}

void UAVVehicleDamageComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindMeshEvents();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FireTimerHandle);
	}
	if (SmokeComponent)
	{
		SmokeComponent->DestroyComponent();
		SmokeComponent = nullptr;
	}
	if (FireComponent)
	{
		FireComponent->DestroyComponent();
		FireComponent = nullptr;
	}
	if (bHasFXSlot)
	{
		if (UAVVehicleDamageSubsystem* Subsystem = UAVVehicleDamageSubsystem::Get(this))
		{
			Subsystem->ReleaseFXSlot();
		}
		bHasFXSlot = false;
	}
	CosmeticPreloadHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------------------------
// Consultas
// ---------------------------------------------------------------------------------------------------------------

bool UAVVehicleDamageComponent::HasAuthorityOwner() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

float UAVVehicleDamageComponent::GetHealth() const
{
	if (DamageState.ZoneHealth.Num() == 0)
	{
		return GetMaxHealth();   // cliente antes de la primera replicacion
	}
	return DamageState.Health;
}

float UAVVehicleDamageComponent::GetMaxHealth() const
{
	return Definition ? FMath::Max(1.f, Definition->MaxHealth) : 1000.f;
}

bool UAVVehicleDamageComponent::IsDestroyedOrDead() const
{
	return DamageState.bDestroyed;
}

bool UAVVehicleDamageComponent::CanReceiveDamage() const
{
	return bInitialized && !bInvulnerable && !DamageState.bDestroyed;
}

float UAVVehicleDamageComponent::GetHealthNormalized() const
{
	return FMath::Clamp(GetHealth() / GetMaxHealth(), 0.f, 1.f);
}

float UAVVehicleDamageComponent::GetZoneMaxHealth(EAVVehicleZone Zone) const
{
	return Definition ? FMath::Max(1.f, Definition->GetZoneConfig(Zone).MaxHealth) : 100.f;
}

float UAVVehicleDamageComponent::GetZoneHealthRaw(EAVVehicleZone Zone) const
{
	const int32 Index = static_cast<int32>(Zone);
	if (DamageState.ZoneHealth.IsValidIndex(Index) && DamageState.ZoneHealth[Index].Zone == Zone)
	{
		return DamageState.ZoneHealth[Index].Health;
	}
	for (const FAVZoneHealthState& Entry : DamageState.ZoneHealth)
	{
		if (Entry.Zone == Zone)
		{
			return Entry.Health;
		}
	}
	return GetZoneMaxHealth(Zone);
}

float UAVVehicleDamageComponent::GetZoneHealthNormalized(EAVVehicleZone Zone) const
{
	if (Zone == EAVVehicleZone::Count)
	{
		return 1.f;
	}
	return FMath::Clamp(GetZoneHealthRaw(Zone) / GetZoneMaxHealth(Zone), 0.f, 1.f);
}

float UAVVehicleDamageComponent::GetEngineHealthNormalized() const
{
	return GetZoneHealthNormalized(Definition ? Definition->EngineZone : EAVVehicleZone::Front);
}

float UAVVehicleDamageComponent::ComputeEnginePower() const
{
	if (DamageState.bDestroyed)
	{
		return 0.f;
	}
	const float EngineHealth = GetEngineHealthNormalized();
	if (!Definition)
	{
		return 1.f;
	}
	const float Fallback = FMath::Lerp(Definition->MinEnginePowerFallback, 1.f, FMath::Clamp(EngineHealth * 2.f, 0.f, 1.f));
	return FMath::Clamp(EvalCurveOr(Definition->EnginePowerByHealth, EngineHealth, Fallback), 0.f, 1.f);
}

float UAVVehicleDamageComponent::GetEnginePowerMultiplier() const
{
	return CachedEnginePower;
}

bool UAVVehicleDamageComponent::IsWheelPunctured(int32 WheelIndex) const
{
	if (WheelIndex < 0 || WheelIndex >= AVVehicleDamage::MaxWheels)
	{
		return false;
	}
	return (DamageState.PuncturedWheelsMask & static_cast<uint8>(1u << WheelIndex)) != 0;
}

int32 UAVVehicleDamageComponent::FindPartIndex(FName PartId) const
{
	if (!Definition || PartId.IsNone())
	{
		return INDEX_NONE;
	}
	const int32 Count = FMath::Min(Definition->Parts.Num(), AVVehicleDamage::MaxParts);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Definition->Parts[Index].PartId == PartId)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 UAVVehicleDamageComponent::FindGlassIndex(FName GlassId) const
{
	if (!Definition || GlassId.IsNone())
	{
		return INDEX_NONE;
	}
	const int32 Count = FMath::Min(Definition->Glass.Num(), AVVehicleDamage::MaxGlass);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Definition->Glass[Index].GlassId == GlassId)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool UAVVehicleDamageComponent::IsPartDetached(FName PartId) const
{
	return HasBit(DamageState.DetachedPartsMask, FindPartIndex(PartId));
}

bool UAVVehicleDamageComponent::IsGlassBroken(FName GlassId) const
{
	return HasBit(DamageState.BrokenGlassMask, FindGlassIndex(GlassId));
}

bool UAVVehicleDamageComponent::IsVehicleDestroyed() const
{
	return DamageState.bDestroyed;
}

EAVVehicleFireState UAVVehicleDamageComponent::GetFireState() const
{
	return static_cast<EAVVehicleFireState>(FMath::Min<uint8>(DamageState.FireState, static_cast<uint8>(EAVVehicleFireState::Destroyed)));
}

bool UAVVehicleDamageComponent::IsBurning() const
{
	return GetFireState() == EAVVehicleFireState::Burning;
}

FVector UAVVehicleDamageComponent::GetWorldCenter() const
{
	if (OwnerMesh)
	{
		return OwnerMesh->GetComponentTransform().TransformPosition(LocalBoundsCenter);
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

bool UAVVehicleDamageComponent::HasBone(FName BoneName) const
{
	return OwnerMesh && !BoneName.IsNone() && OwnerMesh->GetBoneIndex(BoneName) != INDEX_NONE;
}

FVector UAVVehicleDamageComponent::GetBoneOrCenterLocation(FName BoneName) const
{
	return HasBone(BoneName) ? OwnerMesh->GetBoneLocation(BoneName, EBoneSpaces::WorldSpace) : GetWorldCenter();
}

EAVVehicleZone UAVVehicleDamageComponent::GetZoneForWorldLocation(const FVector& WorldLocation) const
{
	if (!OwnerMesh)
	{
		return EAVVehicleZone::Front;
	}
	// Direccion local normalizada por la caja: un auto largo no queda sesgado a frente/atras.
	const FVector Local = OwnerMesh->GetComponentTransform().InverseTransformPosition(WorldLocation) - LocalBoundsCenter;
	const FVector Extent = LocalBoundsExtent.ComponentMax(FVector(1.f));
	const FVector Normalized(Local.X / Extent.X, Local.Y / Extent.Y, Local.Z / Extent.Z);
	const float RoofThreshold = Definition ? Definition->RoofDotThreshold : 0.7f;
	return UAVImpactLibrary::GetVehicleZoneFromLocalDirection(Normalized, RoofThreshold);
}

FVector UAVVehicleDamageComponent::GetBoneDisplacement(FName BoneName) const
{
	const FVector* Found = BoneDisplacements.Find(BoneName);
	return Found ? *Found : FVector::ZeroVector;
}

void UAVVehicleDamageComponent::GetBoneDisplacements(TArray<FName>& OutBones, TArray<FVector>& OutOffsets) const
{
	OutBones.Reset(BoneDisplacements.Num());
	OutOffsets.Reset(BoneDisplacements.Num());
	for (const TPair<FName, FVector>& Pair : BoneDisplacements)
	{
		OutBones.Add(Pair.Key);
		OutOffsets.Add(Pair.Value);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Servidor: impactos
// ---------------------------------------------------------------------------------------------------------------

FAVDamageResult UAVVehicleDamageComponent::ApplyImpact(const FAVImpactEvent& Event)
{
	FAVDamageResult Result;
	if (!HasAuthorityOwner() || !bInitialized || !CanReceiveDamage() || !Event.IsValid() || !Definition)
	{
		return Result;
	}

	const bool bWasBurning = DamageState.FireState >= static_cast<uint8>(EAVVehicleFireState::Burning);
	AActor* InstigatorActor = Event.Instigator.Get();
	const float TypeScale = Definition->GetImpactTypeScale(Event.Type);
	float BaseDamage = FMath::Max(0.f, Event.Damage) * TypeScale;
	const EAVVehicleZone PrimaryZone = GetZoneForWorldLocation(FVector(Event.Location));
	float GlobalApplied = 0.f;

	switch (Event.Type)
	{
	case EAVImpactType::Explosion:
	{
		for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
		{
			const EAVVehicleZone ZoneEnum = static_cast<EAVVehicleZone>(Zone);
			const float Fraction = (ZoneEnum == PrimaryZone) ? 1.f : Definition->ExplosionSecondaryZoneFraction;
			const float ZoneDamage = BaseDamage * Fraction;
			// Solo la zona principal suma a la salud global (evita multiplicar el danio por 5).
			const float Applied = DamageZoneInternal(ZoneEnum, ZoneDamage, InstigatorActor);
			GlobalApplied += (ZoneEnum == PrimaryZone) ? Applied : 0.f;
			BreakGlassInZone(ZoneEnum, ZoneDamage);
		}
		TryPunctureFromExplosion(Event);
		break;
	}
	case EAVImpactType::Bullet:
	{
		const float ZoneDamage = BaseDamage * Definition->GetZoneConfig(PrimaryZone).BulletDamageScale;
		GlobalApplied = DamageZoneInternal(PrimaryZone, ZoneDamage, InstigatorActor);
		TryBreakGlassFromBullet(PrimaryZone, Event);
		TryPunctureFromBullet(Event);
		break;
	}
	case EAVImpactType::Collision:
	case EAVImpactType::VehicleHit:
	case EAVImpactType::Fall:
	{
		if (BaseDamage <= 0.f && Event.RelativeSpeed > 0.f)
		{
			BaseDamage = ComputeCollisionDamage(Event.RelativeSpeed) * TypeScale;
		}
		const float ZoneDamage = BaseDamage * Definition->GetZoneConfig(PrimaryZone).CollisionDamageScale;
		GlobalApplied = DamageZoneInternal(PrimaryZone, ZoneDamage, InstigatorActor);
		BreakGlassInZone(PrimaryZone, ZoneDamage);
		break;
	}
	case EAVImpactType::Fire:
	{
		const EAVVehicleZone EngineZone = Definition->EngineZone;
		GlobalApplied = DamageZoneInternal(EngineZone, BaseDamage, InstigatorActor);
		break;
	}
	default:   // Melee y otros
	{
		GlobalApplied = DamageZoneInternal(PrimaryZone, BaseDamage, InstigatorActor);
		BreakGlassInZone(PrimaryZone, BaseDamage);
		break;
	}
	}

	const bool bExplodeNow = EvaluateThresholds();
	CommitState(bExplodeNow);

	Result.bHandled = true;
	Result.AppliedDamage = GlobalApplied;
	Result.RemainingHealthNormalized = GetHealthNormalized();
	const bool bIsBurningOrDestroyed = DamageState.FireState >= static_cast<uint8>(EAVVehicleFireState::Burning);
	Result.bKilledOrDestroyed = !bWasBurning && bIsBurningOrDestroyed;

	UE_LOG(LogAVDamage, Verbose, TEXT("%s ApplyImpact type=%d zone=%d dmg=%.1f health=%.2f"), *GetNameSafe(GetOwner()),
		static_cast<int32>(Event.Type), static_cast<int32>(PrimaryZone), GlobalApplied, Result.RemainingHealthNormalized);
	return Result;
}

float UAVVehicleDamageComponent::DamageZoneInternal(EAVVehicleZone Zone, float ZoneDamage, AActor* InstigatorActor)
{
	if (ZoneDamage <= 0.f || !Definition || Zone == EAVVehicleZone::Count)
	{
		return 0.f;
	}
	if (DamageState.ZoneHealth.Num() != AVVehicleDamage::NumZones)
	{
		const uint8 Counter = DamageState.RepairCounter;
		DamageState = MakePristineState();
		DamageState.RepairCounter = Counter;
	}

	FAVZoneHealthState& Entry = DamageState.ZoneHealth[static_cast<int32>(Zone)];
	Entry.Health = FMath::Max(0.f, Entry.Health - ZoneDamage);

	const float GlobalDamage = ZoneDamage * Definition->GlobalDamageScale;
	const float Before = DamageState.Health;
	DamageState.Health = FMath::Max(0.f, DamageState.Health - GlobalDamage);

	if (InstigatorActor)
	{
		LastDamageInstigator = InstigatorActor;
	}
	return Before - DamageState.Health;
}

void UAVVehicleDamageComponent::BreakGlassInZone(EAVVehicleZone Zone, float ZoneDamage)
{
	if (!Definition || ZoneDamage <= 0.f)
	{
		return;
	}
	const int32 Count = FMath::Min(Definition->Glass.Num(), AVVehicleDamage::MaxGlass);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FAVGlassConfig& Glass = Definition->Glass[Index];
		if (Glass.Zone == Zone && ZoneDamage >= Glass.BreakDamage)
		{
			SetBit(DamageState.BrokenGlassMask, Index);
		}
	}
}

bool UAVVehicleDamageComponent::TryBreakGlassFromBullet(EAVVehicleZone Zone, const FAVImpactEvent& Event)
{
	if (!Definition)
	{
		return false;
	}
	const int32 Count = FMath::Min(Definition->Glass.Num(), AVVehicleDamage::MaxGlass);
	const FVector HitLocation(Event.Location);
	int32 BestIndex = INDEX_NONE;
	float BestDistSq = FMath::Square(Definition->GlassHitRadius);
	int32 FirstBonelessInZone = INDEX_NONE;

	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (HasBit(DamageState.BrokenGlassMask, Index))
		{
			continue;
		}
		const FAVGlassConfig& Glass = Definition->Glass[Index];
		if (!Event.HitBone.IsNone() && Glass.BoneName == Event.HitBone)
		{
			BestIndex = Index;
			break;
		}
		if (HasBone(Glass.BoneName))
		{
			const float DistSq = FVector::DistSquared(HitLocation, OwnerMesh->GetBoneLocation(Glass.BoneName, EBoneSpaces::WorldSpace));
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				BestIndex = Index;
			}
		}
		else if (Glass.Zone == Zone && FirstBonelessInZone == INDEX_NONE)
		{
			FirstBonelessInZone = Index;
		}
	}

	if (BestIndex == INDEX_NONE && FirstBonelessInZone != INDEX_NONE && FMath::FRand() < Definition->BulletGlassBreakChance)
	{
		BestIndex = FirstBonelessInZone;
	}
	if (BestIndex != INDEX_NONE)
	{
		SetBit(DamageState.BrokenGlassMask, BestIndex);
		return true;
	}
	return false;
}

void UAVVehicleDamageComponent::TryPunctureFromBullet(const FAVImpactEvent& Event)
{
	if (!Definition)
	{
		return;
	}
	const FVector HitLocation(Event.Location);
	const float RadiusSq = FMath::Square(Definition->WheelHitRadius);
	for (const FAVWheelDamageConfig& Wheel : ResolvedWheels)
	{
		if (IsWheelPunctured(Wheel.WheelIndex))
		{
			continue;
		}
		bool bHit = !Event.HitBone.IsNone() && Event.HitBone == Wheel.WheelBone;
		if (!bHit && HasBone(Wheel.WheelBone))
		{
			bHit = FVector::DistSquared(HitLocation, OwnerMesh->GetBoneLocation(Wheel.WheelBone, EBoneSpaces::WorldSpace)) <= RadiusSq;
		}
		if (bHit)
		{
			if (FMath::FRand() < Wheel.PunctureChancePerBullet)
			{
				DamageState.PuncturedWheelsMask |= static_cast<uint8>(1u << Wheel.WheelIndex);
			}
			return;   // una bala, una rueda
		}
	}
}

void UAVVehicleDamageComponent::TryPunctureFromExplosion(const FAVImpactEvent& Event)
{
	if (!Definition || Definition->ExplosionPunctureChance <= 0.f)
	{
		return;
	}
	const FVector Origin(Event.Location);
	const float Radius = Event.Radius > 0.f ? Event.Radius : Definition->ExplosionRadius;
	const float RadiusSq = FMath::Square(Radius);
	for (const FAVWheelDamageConfig& Wheel : ResolvedWheels)
	{
		if (IsWheelPunctured(Wheel.WheelIndex))
		{
			continue;
		}
		const FVector WheelLocation = GetBoneOrCenterLocation(Wheel.WheelBone);
		if (FVector::DistSquared(Origin, WheelLocation) <= RadiusSq && FMath::FRand() < Definition->ExplosionPunctureChance)
		{
			DamageState.PuncturedWheelsMask |= static_cast<uint8>(1u << Wheel.WheelIndex);
		}
	}
}

bool UAVVehicleDamageComponent::EvaluateThresholds()
{
	if (!Definition || DamageState.bDestroyed)
	{
		return false;
	}

	// Partes que se sueltan por salud de zona.
	const int32 NumParts = FMath::Min(Definition->Parts.Num(), AVVehicleDamage::MaxParts);
	for (int32 Index = 0; Index < NumParts; ++Index)
	{
		const FAVDetachablePartConfig& Part = Definition->Parts[Index];
		if (!HasBit(DamageState.DetachedPartsMask, Index) && GetZoneHealthNormalized(Part.Zone) < Part.DetachBelowZoneHealth)
		{
			SetBit(DamageState.DetachedPartsMask, Index);
		}
	}

	// Fuego.
	const float EngineHealth = GetEngineHealthNormalized();
	const bool bHealthDepleted = DamageState.Health <= 0.f;
	if (bHealthDepleted && !Definition->bBurnWhenHealthDepleted)
	{
		return true;
	}

	EAVVehicleFireState NewFire = EAVVehicleFireState::None;
	if (EngineHealth <= Definition->FireBelowEngineHealth || bHealthDepleted)
	{
		NewFire = EAVVehicleFireState::Burning;
	}
	else if (EngineHealth <= Definition->SmokeBelowEngineHealth)
	{
		NewFire = EAVVehicleFireState::Smoking;
	}

	// El fuego no se apaga solo (solo RepairAll lo apaga).
	const uint8 NewFireByte = FMath::Max(DamageState.FireState, static_cast<uint8>(NewFire));
	DamageState.FireState = NewFireByte;

	if (NewFireByte == static_cast<uint8>(EAVVehicleFireState::Burning))
	{
		if (Definition->FireTimeToExplode <= 0.f)
		{
			return true;
		}
		if (UWorld* World = GetWorld())
		{
			FTimerManager& TimerManager = World->GetTimerManager();
			if (!TimerManager.IsTimerActive(FireTimerHandle))
			{
				TimerManager.SetTimer(FireTimerHandle, this, &UAVVehicleDamageComponent::OnFireTimerExpired, Definition->FireTimeToExplode, false);
			}
		}
	}
	return false;
}

void UAVVehicleDamageComponent::CommitState(bool bExplodeNow)
{
	if (AActor* Owner = GetOwner())
	{
		Owner->FlushNetDormancy();
		Owner->ForceNetUpdate();
	}
	HandleStateChanged(/*bInitial*/ false);

	if (bExplodeNow && !DamageState.bDestroyed)
	{
		Explode(LastDamageInstigator.Get());
	}
}

void UAVVehicleDamageComponent::OnFireTimerExpired()
{
	if (HasAuthorityOwner() && !DamageState.bDestroyed && DamageState.FireState == static_cast<uint8>(EAVVehicleFireState::Burning))
	{
		Explode(LastDamageInstigator.Get());
	}
}

void UAVVehicleDamageComponent::ApplyZoneDamage(EAVVehicleZone Zone, float Damage, AActor* InstigatorActor)
{
	if (!HasAuthorityOwner() || !bInitialized || !CanReceiveDamage() || Zone == EAVVehicleZone::Count)
	{
		return;
	}
	DamageZoneInternal(Zone, Damage, InstigatorActor);
	BreakGlassInZone(Zone, Damage);
	const bool bExplodeNow = EvaluateThresholds();
	CommitState(bExplodeNow);
}

void UAVVehicleDamageComponent::PunctureWheel(int32 WheelIndex)
{
	if (!HasAuthorityOwner() || !bInitialized || WheelIndex < 0 || WheelIndex >= AVVehicleDamage::MaxWheels || IsWheelPunctured(WheelIndex))
	{
		return;
	}
	DamageState.PuncturedWheelsMask |= static_cast<uint8>(1u << WheelIndex);
	CommitState(false);
}

void UAVVehicleDamageComponent::DetachPart(FName PartId)
{
	const int32 Index = FindPartIndex(PartId);
	if (!HasAuthorityOwner() || !bInitialized || Index == INDEX_NONE || HasBit(DamageState.DetachedPartsMask, Index))
	{
		return;
	}
	SetBit(DamageState.DetachedPartsMask, Index);
	CommitState(false);
}

void UAVVehicleDamageComponent::BreakGlass(FName GlassId)
{
	const int32 Index = FindGlassIndex(GlassId);
	if (!HasAuthorityOwner() || !bInitialized || Index == INDEX_NONE || HasBit(DamageState.BrokenGlassMask, Index))
	{
		return;
	}
	SetBit(DamageState.BrokenGlassMask, Index);
	CommitState(false);
}

void UAVVehicleDamageComponent::RepairAll()
{
	if (!HasAuthorityOwner() || !bInitialized)
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FireTimerHandle);
	}
	const uint8 Counter = DamageState.RepairCounter;
	DamageState = MakePristineState();
	DamageState.RepairCounter = static_cast<uint8>(Counter + 1);
	LastDamageInstigator.Reset();
	CommitState(false);
	UE_LOG(LogAVDamage, Log, TEXT("%s reparado."), *GetNameSafe(GetOwner()));
}

void UAVVehicleDamageComponent::Explode(AActor* InstigatorActor)
{
	if (!HasAuthorityOwner() || !bInitialized || DamageState.bDestroyed || !Definition)
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FireTimerHandle);
	}

	AActor* FinalInstigator = InstigatorActor ? InstigatorActor : LastDamageInstigator.Get();

	if (DamageState.ZoneHealth.Num() != AVVehicleDamage::NumZones)
	{
		const uint8 Counter = DamageState.RepairCounter;
		DamageState = MakePristineState();
		DamageState.RepairCounter = Counter;
	}
	DamageState.bDestroyed = true;
	DamageState.Health = 0.f;
	DamageState.FireState = static_cast<uint8>(EAVVehicleFireState::Destroyed);
	DamageState.DestroyedServerTime = static_cast<float>(GetServerTimeSeconds());
	if (DamageState.ZoneHealth.IsValidIndex(static_cast<int32>(Definition->EngineZone)))
	{
		DamageState.ZoneHealth[static_cast<int32>(Definition->EngineZone)].Health = 0.f;
	}

	const int32 NumGlass = FMath::Min(Definition->Glass.Num(), AVVehicleDamage::MaxGlass);
	for (int32 Index = 0; Index < NumGlass; ++Index)
	{
		SetBit(DamageState.BrokenGlassMask, Index);
	}
	const int32 NumParts = FMath::Min(Definition->Parts.Num(), AVVehicleDamage::MaxParts);
	for (int32 Index = 0; Index < NumParts; ++Index)
	{
		if (Definition->Parts[Index].bDetachOnExplosion)
		{
			SetBit(DamageState.DetachedPartsMask, Index);
		}
	}

	UE_LOG(LogAVDamage, Log, TEXT("%s explota (instigador %s)."), *GetNameSafe(GetOwner()), *GetNameSafe(FinalInstigator));

	// Primero replicar/avisar (P03 saca a los ocupantes en OnVehicleDestroyed), despues danar alrededores.
	CommitState(false);

	// Salto del propio vehiculo.
	if (OwnerMesh && OwnerMesh->IsSimulatingPhysics())
	{
		OwnerMesh->AddImpulse(FVector::UpVector * Definition->ExplosionSelfLaunchSpeed, NAME_None, /*bVelChange*/ true);
		const FVector Spin(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.3f, 0.3f));
		OwnerMesh->AddAngularImpulseInDegrees(Spin * Definition->ExplosionSelfSpinDeg, NAME_None, /*bVelChange*/ true);
	}

	ApplyExplosionToSurroundings(FinalInstigator);
}

void UAVVehicleDamageComponent::ApplyExplosionToSurroundings(AActor* InstigatorActor)
{
	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();
	if (!World || !Owner || !Definition || Definition->ExplosionRadius <= 0.f)
	{
		return;
	}

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const int32 MaxTargets = Settings ? FMath::Max(1, Settings->MaxExplosionTargets) : 32;
	const float Radius = Definition->ExplosionRadius;
	const FVector Origin = GetWorldCenter();

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_Vehicle);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_Destructible);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(AVVehicleExplosion), false, Owner);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Origin, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(Radius), QueryParams);

	TArray<AActor*, TInlineAllocator<32>> ProcessedActors;
	TArray<UPrimitiveComponent*, TInlineAllocator<32>> PushedComponents;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Target = Overlap.GetActor();
		UPrimitiveComponent* TargetComp = Overlap.GetComponent();

		// Empuje fisico a objetos simulados que no son personajes con ragdoll AV (esos reaccionan via P06).
		if (TargetComp && TargetComp->IsSimulatingPhysics() && !PushedComponents.Contains(TargetComp) && PushedComponents.Num() < MaxTargets
			&& (!Target || UAVImpactLibrary::FindRagdoll(Target) == nullptr))
		{
			PushedComponents.Add(TargetComp);
			TargetComp->AddRadialImpulse(Origin, Radius, Definition->ExplosionImpulse, RIF_Linear, false);
		}

		if (!Target || Target == Owner || ProcessedActors.Contains(Target))
		{
			continue;
		}
		if (ProcessedActors.Num() >= MaxTargets)
		{
			break;
		}
		ProcessedActors.Add(Target);

		if (!ReceivesAVImpacts(Target))
		{
			continue;
		}

		const FVector TargetLocation = Target->GetActorLocation();
		const float Distance = FVector::Dist(Origin, TargetLocation);
		float Falloff = FMath::Clamp(1.f - Distance / Radius, Definition->ExplosionMinFalloff, 1.f);

		if (Definition->bExplosionChecksLineOfSight)
		{
			FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(AVVehicleExplosionLOS), false, Owner);
			TraceParams.AddIgnoredActor(Target);
			if (World->LineTraceTestByChannel(Origin, TargetLocation, ECC_Visibility, TraceParams))
			{
				Falloff *= Definition->ExplosionOccludedScale;
			}
		}

		FAVImpactEvent Event;
		Event.Type = EAVImpactType::Explosion;
		Event.Damage = Definition->ExplosionDamage * Falloff;
		Event.Impulse = Definition->ExplosionImpulse * Falloff;
		Event.Location = Origin;
		Event.Direction = (TargetLocation - Origin).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		Event.Radius = Radius;
		Event.Instigator = InstigatorActor;
		Event.Causer = Owner;
		UAVImpactLibrary::ApplyImpactToActor(Target, Event);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Servidor: choques y atropellos (unico generador de VehicleHit)
// ---------------------------------------------------------------------------------------------------------------

FVector UAVVehicleDamageComponent::GetCurrentVelocity() const
{
	if (OwnerMesh && OwnerMesh->IsSimulatingPhysics())
	{
		return OwnerMesh->GetPhysicsLinearVelocity();
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetVelocity() : FVector::ZeroVector;
}

float UAVVehicleDamageComponent::ComputeCollisionDamage(float ClosingSpeedCmS) const
{
	if (!Definition)
	{
		return 0.f;
	}
	const float SpeedKmh = ClosingSpeedCmS * CmPerSecToKmh;
	const float MinKmh = Definition->MinImpactSpeedForDamage * CmPerSecToKmh;
	const float Fallback = FMath::Max(0.f, SpeedKmh - MinKmh) * Definition->CollisionDamagePerKmhFallback;
	return FMath::Max(0.f, EvalCurveOr(Definition->CollisionDamageBySpeed, SpeedKmh, Fallback));
}

double UAVVehicleDamageComponent::GetServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

AActor* UAVVehicleDamageComponent::GetDriverInstigator() const
{
	AActor* Owner = GetOwner();
	if (IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(Owner))
	{
		const int32 DriverSeat = Vehicle->GetDriverSeatIndex();
		if (DriverSeat != INDEX_NONE)
		{
			if (APawn* Driver = Vehicle->GetSeatOccupant(DriverSeat))
			{
				return Driver;
			}
		}
	}
	return Owner ? Owner->GetInstigator() : nullptr;
}

void UAVVehicleDamageComponent::OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	AActor* Owner = GetOwner();
	if (!bInitialized || !Definition || !Owner || !Owner->HasAuthority() || OtherActor == Owner)
	{
		return;
	}

	// Velocidad previa al choque (muestreada en PrePhysics) vs actual: la mayor.
	const FVector CurrentVelocity = GetCurrentVelocity();
	const FVector MyVelocity = (LastSampledVelocity.SizeSquared() > CurrentVelocity.SizeSquared()) ? LastSampledVelocity : CurrentVelocity;
	FVector OtherVelocity = FVector::ZeroVector;
	if (OtherComp)
	{
		OtherVelocity = OtherComp->GetComponentVelocity();
	}
	else if (OtherActor)
	{
		OtherVelocity = OtherActor->GetVelocity();
	}
	const FVector RelativeVelocity = MyVelocity - OtherVelocity;

	const bool bOtherIsVehicle = OtherActor && Cast<IAVVehicleInterface>(OtherActor) != nullptr;
	const bool bOtherIsPawn = OtherActor && OtherActor->IsA<APawn>() && !bOtherIsVehicle;

	// Atropellos / golpes a cosas que no son vehiculos (vehiculo contra vehiculo: cada uno procesa su propio hit).
	if (OtherActor && !bOtherIsVehicle)
	{
		ForwardVehicleHit(OtherActor, RelativeVelocity, FVector(Hit.ImpactPoint), Hit.BoneName);
	}

	// Danio propio.
	const float ImpulseDeltaV = NormalImpulse.Size() / FMath::Max(CachedMass, 1.f);
	const FVector Normal(Hit.ImpactNormal);
	const float ClosingSpeed = FMath::Max(FMath::Abs(FVector::DotProduct(RelativeVelocity, Normal)), ImpulseDeltaV);
	if (ClosingSpeed < Definition->MinImpactSpeedForDamage || !CanReceiveDamage())
	{
		return;
	}

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float Cooldown = Settings ? Settings->CollisionDamageCooldown : 0.2f;
	if (Now - LastCollisionDamageTime < Cooldown)
	{
		return;
	}
	LastCollisionDamageTime = Now;

	float Damage = ComputeCollisionDamage(ClosingSpeed) * Definition->GetImpactTypeScale(EAVImpactType::Collision);
	if (bOtherIsPawn)
	{
		Damage *= Definition->PedestrianSelfDamageScale;
	}
	if (Damage <= 0.f)
	{
		return;
	}

	const EAVVehicleZone Zone = GetZoneForWorldLocation(FVector(Hit.ImpactPoint));
	const float ZoneDamage = Damage * Definition->GetZoneConfig(Zone).CollisionDamageScale;
	AActor* Instigator = bOtherIsVehicle ? OtherActor : nullptr;   // en choque entre autos, el otro es el "culpable" a efectos de registro
	if (bOtherIsVehicle)
	{
		if (IAVVehicleInterface* OtherVehicle = Cast<IAVVehicleInterface>(OtherActor))
		{
			const int32 DriverSeat = OtherVehicle->GetDriverSeatIndex();
			if (DriverSeat != INDEX_NONE && OtherVehicle->GetSeatOccupant(DriverSeat))
			{
				Instigator = OtherVehicle->GetSeatOccupant(DriverSeat);
			}
		}
	}
	DamageZoneInternal(Zone, ZoneDamage, Instigator);
	BreakGlassInZone(Zone, ZoneDamage);
	const bool bExplodeNow = EvaluateThresholds();
	CommitState(bExplodeNow);

	UE_LOG(LogAVDamage, Verbose, TEXT("%s choque zona=%d cierre=%.0f km/h danio=%.1f"), *GetNameSafe(Owner), static_cast<int32>(Zone),
		ClosingSpeed * CmPerSecToKmh, ZoneDamage);
}

void UAVVehicleDamageComponent::OnMeshBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	AActor* Owner = GetOwner();
	if (!bInitialized || !Owner || !Owner->HasAuthority() || !OtherActor || OtherActor == Owner || Cast<IAVVehicleInterface>(OtherActor))
	{
		return;
	}
	const FVector MyVelocity = (LastSampledVelocity.SizeSquared() > GetCurrentVelocity().SizeSquared()) ? LastSampledVelocity : GetCurrentVelocity();
	const FVector RelativeVelocity = MyVelocity - OtherActor->GetVelocity();
	const FVector Location = bFromSweep ? FVector(SweepResult.ImpactPoint) : OtherActor->GetActorLocation();
	ForwardVehicleHit(OtherActor, RelativeVelocity, Location, bFromSweep ? SweepResult.BoneName : NAME_None);
}

void UAVVehicleDamageComponent::ForwardVehicleHit(AActor* OtherActor, const FVector& RelativeVelocity, const FVector& Location, FName HitBone)
{
	AActor* Owner = GetOwner();
	if (!Definition || !Owner || !OtherActor)
	{
		return;
	}

	const float RelativeSpeed = RelativeVelocity.Size();
	if (RelativeSpeed < Definition->PedestrianHitMinSpeed)
	{
		return;
	}

	// Ocupantes propios (adjuntos al vehiculo) no se atropellan.
	if (OtherActor->GetAttachParentActor() == Owner)
	{
		return;
	}
	if (IAVVehicleInterface* Vehicle = Cast<IAVVehicleInterface>(Owner))
	{
		if (const APawn* OtherPawn = Cast<APawn>(OtherActor))
		{
			if (Vehicle->FindSeatIndexForPawn(OtherPawn) != INDEX_NONE)
			{
				return;
			}
		}
	}

	// Cooldown por actor (limpieza acotada del mapa).
	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const float Cooldown = Settings ? Settings->ImpactForwardCooldownPerActor : 0.5f;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (const double* LastTime = ForwardCooldowns.Find(OtherActor))
	{
		if (Now - *LastTime < Cooldown)
		{
			return;
		}
	}
	if (ForwardCooldowns.Num() > 32)
	{
		for (auto It = ForwardCooldowns.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid() || Now - It->Value >= Cooldown)
			{
				It.RemoveCurrent();
			}
		}
	}

	if (!ReceivesAVImpacts(OtherActor))
	{
		return;
	}
	ForwardCooldowns.Add(OtherActor, Now);

	const float SpeedKmh = RelativeSpeed * CmPerSecToKmh;
	FAVImpactEvent Event;
	Event.Type = EAVImpactType::VehicleHit;
	Event.Damage = FMath::Max(0.f, EvalCurveOr(Definition->PedestrianDamageBySpeed, SpeedKmh, SpeedKmh * Definition->PedestrianDamagePerKmhFallback));
	Event.Impulse = RelativeSpeed * Definition->PedestrianImpulseMassKg;
	Event.RelativeSpeed = RelativeSpeed;
	Event.Location = Location;
	Event.Direction = RelativeVelocity.GetSafeNormal(UE_SMALL_NUMBER, Owner->GetActorForwardVector());
	Event.HitBone = HitBone;
	Event.Instigator = GetDriverInstigator();
	Event.Causer = Owner;

	UE_LOG(LogAVDamage, Verbose, TEXT("%s VehicleHit -> %s a %.0f km/h"), *GetNameSafe(Owner), *GetNameSafe(OtherActor), SpeedKmh);
	UAVImpactLibrary::ApplyImpactToActor(OtherActor, Event);
}

// ---------------------------------------------------------------------------------------------------------------
// Replicacion y visuales locales
// ---------------------------------------------------------------------------------------------------------------

void UAVVehicleDamageComponent::OnRep_DamageState()
{
	const bool bInitialRep = !bReceivedRepState;
	bReceivedRepState = true;
	if (!bInitialized)
	{
		return;   // InitializeDamage aplicara el estado como inicial
	}
	HandleStateChanged(bInitialRep);
}

bool UAVVehicleDamageComponent::ShouldRunVisuals() const
{
	return OwnerMesh != nullptr && GetNetMode() != NM_DedicatedServer;
}

void UAVVehicleDamageComponent::HandleStateChanged(bool bInitial)
{
	if (!bInitialized || !Definition)
	{
		return;
	}

	const bool bVisuals = ShouldRunVisuals();
	const FAVVehicleDamageNetState& Cur = DamageState;
	AActor* Owner = GetOwner();

	// Reparacion: restaurar todo y comparar contra un vehiculo intacto.
	if (Cur.RepairCounter != LastAppliedState.RepairCounter)
	{
		if (bVisuals)
		{
			RestoreAllVisuals();
		}
		LastAppliedState = MakePristineState();
		LastAppliedState.RepairCounter = Cur.RepairCounter;
		if (!bInitial)
		{
			OnVehicleRepaired.Broadcast(Owner);
		}
	}
	const FAVVehicleDamageNetState Prev = LastAppliedState;
	const bool bHasZoneState = Cur.ZoneHealth.Num() == AVVehicleDamage::NumZones;

	// Zonas.
	if (bHasZoneState)
	{
		for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
		{
			const EAVVehicleZone ZoneEnum = static_cast<EAVVehicleZone>(Zone);
			const float PrevHealth = Prev.ZoneHealth.IsValidIndex(Zone) ? Prev.ZoneHealth[Zone].Health : GetZoneMaxHealth(ZoneEnum);
			if (!FMath::IsNearlyEqual(PrevHealth, Cur.ZoneHealth[Zone].Health))
			{
				OnZoneDamaged.Broadcast(ZoneEnum, GetZoneHealthNormalized(ZoneEnum));
			}
		}
	}
	if (bVisuals)
	{
		UpdateDeformationTargets(bInitial);
	}

	// Ruedas.
	const uint8 NewWheels = static_cast<uint8>(Cur.PuncturedWheelsMask & ~Prev.PuncturedWheelsMask);
	for (int32 Index = 0; Index < AVVehicleDamage::MaxWheels; ++Index)
	{
		if (NewWheels & static_cast<uint8>(1u << Index))
		{
			OnWheelPunctured.Broadcast(Index);
		}
	}

	// Vidrios.
	const uint32 NewGlass = Cur.BrokenGlassMask & ~Prev.BrokenGlassMask;
	if (bVisuals && NewGlass != 0)
	{
		const int32 NumGlass = FMath::Min(Definition->Glass.Num(), AVVehicleDamage::MaxGlass);
		for (int32 Index = 0; Index < NumGlass; ++Index)
		{
			if (HasBit(NewGlass, Index))
			{
				ApplyGlassBroken(Index, !bInitial);
			}
		}
	}

	// Partes.
	const uint32 NewParts = Cur.DetachedPartsMask & ~Prev.DetachedPartsMask;
	if (NewParts != 0)
	{
		const int32 NumParts = FMath::Min(Definition->Parts.Num(), AVVehicleDamage::MaxParts);
		for (int32 Index = 0; Index < NumParts; ++Index)
		{
			if (HasBit(NewParts, Index))
			{
				if (bVisuals)
				{
					ApplyPartDetached(Index, !bInitial);
				}
				OnPartDetached.Broadcast(Definition->Parts[Index].PartId);
			}
		}
	}

	CachedEnginePower = ComputeEnginePower();

	// Destruccion.
	if (Cur.bDestroyed && !Prev.bDestroyed)
	{
		if (bVisuals)
		{
			const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
			const float MaxAge = Settings ? Settings->ExplosionFXMaxAge : 2.f;
			const bool bFresh = !bInitial && (GetServerTimeSeconds() - Cur.DestroyedServerTime) <= MaxAge;
			ApplyDestroyedVisuals(bFresh);
		}
		OnVehicleDestroyed.Broadcast(Owner);
	}

	LastAppliedState = Cur;

	if (bVisuals)
	{
		UpdateEffects();
	}
	UpdateTickState();
}

void UAVVehicleDamageComponent::RestoreAllVisuals()
{
	if (!OwnerMesh)
	{
		return;
	}

	// Huesos ocultos (partes y vidrios).
	if (Definition)
	{
		for (const FAVDetachablePartConfig& Part : Definition->Parts)
		{
			if (HasBone(Part.BoneName) && OwnerMesh->IsBoneHiddenByName(Part.BoneName))
			{
				OwnerMesh->UnHideBoneByName(Part.BoneName);
			}
		}
		for (const FAVGlassConfig& Glass : Definition->Glass)
		{
			if (HasBone(Glass.BoneName) && OwnerMesh->IsBoneHiddenByName(Glass.BoneName))
			{
				OwnerMesh->UnHideBoneByName(Glass.BoneName);
			}
		}
	}

	// Materiales originales.
	for (const TPair<int32, TObjectPtr<UMaterialInterface>>& Pair : OriginalSlotMaterials)
	{
		OwnerMesh->SetMaterial(Pair.Key, Pair.Value);
	}
	OriginalSlotMaterials.Reset();
	bDestroyedMaterialApplied = false;

	// Deformacion a cero.
	for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
	{
		CurrentDeform[Zone] = 0.f;
		TargetDeform[Zone] = 0.f;
	}
	ApplyDeformation();
	BoneDisplacements.Reset();
	bDeformInterpolating = false;
}

void UAVVehicleDamageComponent::UpdateDeformationTargets(bool bSnap)
{
	if (!Definition || Definition->DeformationMode == EAVDeformationMode::None)
	{
		return;
	}
	bool bAnyDiff = false;
	for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
	{
		TargetDeform[Zone] = 1.f - GetZoneHealthNormalized(static_cast<EAVVehicleZone>(Zone));
		if (bSnap || Definition->DeformInterpSpeed <= 0.f)
		{
			CurrentDeform[Zone] = TargetDeform[Zone];
		}
		bAnyDiff |= !FMath::IsNearlyEqual(CurrentDeform[Zone], TargetDeform[Zone], 0.001f);
	}
	ApplyDeformation();
	bDeformInterpolating = bAnyDiff;
}

void UAVVehicleDamageComponent::ApplyDeformation()
{
	if (!OwnerMesh || !Definition)
	{
		return;
	}
	switch (Definition->DeformationMode)
	{
	case EAVDeformationMode::MorphTargets:
		// Si dos zonas comparten morph, gana la ultima zona.
		for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
		{
			const FAVZoneDamageConfig& Config = Definition->GetZoneConfig(static_cast<EAVVehicleZone>(Zone));
			const float Weight = CurrentDeform[Zone] * Config.MaxMorphWeight;
			for (const FName& Morph : Config.MorphTargets)
			{
				if (!Morph.IsNone())
				{
					OwnerMesh->SetMorphTarget(Morph, Weight);
				}
			}
		}
		break;

	case EAVDeformationMode::BoneDisplacement:
		// Se acumula por hueso; el AnimBP del vehiculo lo aplica (GetBoneDisplacement).
		BoneDisplacements.Reset();
		for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
		{
			if (CurrentDeform[Zone] <= KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FAVZoneDamageConfig& Config = Definition->GetZoneConfig(static_cast<EAVVehicleZone>(Zone));
			for (const FName& Bone : Config.DeformBones)
			{
				if (!Bone.IsNone())
				{
					BoneDisplacements.FindOrAdd(Bone) += Config.MaxBoneDisplacement * CurrentDeform[Zone];
				}
			}
		}
		break;

	default:
		break;
	}
}

void UAVVehicleDamageComponent::SetSlotMaterial(int32 SlotIndex, UMaterialInterface* Material)
{
	if (!OwnerMesh || !Material || SlotIndex < 0 || SlotIndex >= OwnerMesh->GetNumMaterials())
	{
		return;
	}
	if (!OriginalSlotMaterials.Contains(SlotIndex))
	{
		OriginalSlotMaterials.Add(SlotIndex, OwnerMesh->GetMaterial(SlotIndex));
	}
	OwnerMesh->SetMaterial(SlotIndex, Material);
}

void UAVVehicleDamageComponent::ApplyGlassBroken(int32 GlassIndex, bool bPlayFX)
{
	if (!OwnerMesh || !Definition || !Definition->Glass.IsValidIndex(GlassIndex))
	{
		return;
	}
	const FAVGlassConfig& Glass = Definition->Glass[GlassIndex];
	UMaterialInterface* BrokenMaterial = LoadSoft(Glass.BrokenMaterial);
	if (!BrokenMaterial)
	{
		BrokenMaterial = LoadSoft(Definition->BrokenGlassMaterial);
	}

	const int32 Slot = Glass.MaterialSlotName.IsNone() ? INDEX_NONE : OwnerMesh->GetMaterialIndex(Glass.MaterialSlotName);
	const bool bMaterialSwapped = (Slot != INDEX_NONE && BrokenMaterial != nullptr);
	if (bMaterialSwapped)
	{
		SetSlotMaterial(Slot, BrokenMaterial);
	}
	if (HasBone(Glass.BoneName) && (Glass.bHideBoneWhenBroken || !bMaterialSwapped))
	{
		OwnerMesh->HideBoneByName(Glass.BoneName, EPhysBodyOp::PBO_None);
	}

	if (bPlayFX)
	{
		SpawnOneShotFX(Definition->GlassShatterFX, GetBoneOrCenterLocation(Glass.BoneName));
	}
}

void UAVVehicleDamageComponent::ApplyPartDetached(int32 PartIndex, bool bSpawnPhysicsPart)
{
	if (!OwnerMesh || !Definition || !Definition->Parts.IsValidIndex(PartIndex))
	{
		return;
	}
	const FAVDetachablePartConfig& Part = Definition->Parts[PartIndex];
	if (!HasBone(Part.BoneName))
	{
		return;
	}

	// Transform ANTES de ocultar (ocultar pone escala 0).
	FTransform PartTransform = OwnerMesh->GetSocketTransform(Part.BoneName, RTS_World);
	PartTransform.SetScale3D(OwnerMesh->GetComponentScale());
	OwnerMesh->HideBoneByName(Part.BoneName, EPhysBodyOp::PBO_None);

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	if (!bSpawnPhysicsPart || Part.PhysicsMesh.IsNull() || (Settings && Settings->MaxDetachedParts <= 0))
	{
		return;
	}
	const float MaxDistance = Settings ? Settings->DetachedPartSpawnMaxDistance : 7000.f;
	if (!IsNearLocalView(PartTransform.GetLocation(), MaxDistance))
	{
		return;
	}

	UStaticMesh* PartMesh = LoadSoft(Part.PhysicsMesh);
	UWorld* World = GetWorld();
	if (!PartMesh || !World)
	{
		return;
	}

	UClass* PartClass = AAVDetachedPartActor::StaticClass();
	if (Settings && !Settings->DetachedPartClass.IsNull())
	{
		if (UClass* Loaded = Settings->DetachedPartClass.LoadSynchronous())
		{
			PartClass = Loaded;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.ObjectFlags |= RF_Transient;
	AAVDetachedPartActor* PartActor = World->SpawnActor<AAVDetachedPartActor>(PartClass, PartTransform, SpawnParams);
	if (!IsValid(PartActor))
	{
		return;
	}

	// Velocidad heredada + empuje hacia afuera con sesgo hacia arriba.
	const FVector PartLocation = PartTransform.GetLocation();
	const FVector BaseVelocity = OwnerMesh->IsSimulatingPhysics() ? OwnerMesh->GetPhysicsLinearVelocityAtPoint(PartLocation) : GetOwner()->GetVelocity();
	FVector Outward = PartLocation - GetWorldCenter();
	Outward.Z = FMath::Max(Outward.Z, 0.f);
	Outward = (Outward.GetSafeNormal() + FVector(0.f, 0.f, 0.35f)).GetSafeNormal();
	const FVector LinearVelocity = BaseVelocity + Outward * Part.DetachSpeed;
	const FVector AngularVelocity = FMath::VRand() * Part.DetachSpinDeg;

	UMaterialInterface* InheritedMaterial = nullptr;
	if (!Part.InheritMaterialSlot.IsNone())
	{
		const int32 Slot = OwnerMesh->GetMaterialIndex(Part.InheritMaterialSlot);
		if (Slot != INDEX_NONE)
		{
			// Si el slot ya fue reemplazado (chatarra), usar el original.
			const TObjectPtr<UMaterialInterface>* Original = OriginalSlotMaterials.Find(Slot);
			InheritedMaterial = Original ? Original->Get() : OwnerMesh->GetMaterial(Slot);
		}
	}

	const float Lifetime = Part.Lifetime > 0.f ? Part.Lifetime : (Settings ? Settings->DefaultPartLifetime : 20.f);
	const bool bCollideWithVehicles = Settings ? Settings->bDetachedPartsCollideWithVehicles : false;
	PartActor->InitializePart(Part.PartId, PartMesh, InheritedMaterial, LinearVelocity, AngularVelocity, Lifetime, bCollideWithVehicles);
}

void UAVVehicleDamageComponent::ApplyDestroyedVisuals(bool bPlayExplosionFX)
{
	if (!OwnerMesh || !Definition)
	{
		return;
	}
	if (!bDestroyedMaterialApplied)
	{
		if (UMaterialInterface* Burnt = LoadSoft(Definition->DestroyedMaterial))
		{
			const int32 NumMaterials = OwnerMesh->GetNumMaterials();
			for (int32 Slot = 0; Slot < NumMaterials; ++Slot)
			{
				SetSlotMaterial(Slot, Burnt);
			}
		}
		bDestroyedMaterialApplied = true;
	}
	if (bPlayExplosionFX)
	{
		SpawnOneShotFX(Definition->ExplosionFX, GetWorldCenter());
	}
}

bool UAVVehicleDamageComponent::GetLocalViewLocation(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController())
	{
		return false;
	}
	if (PC->PlayerCameraManager)
	{
		OutLocation = PC->PlayerCameraManager->GetCameraLocation();
		return true;
	}
	FRotator Rotation;
	PC->GetPlayerViewPoint(OutLocation, Rotation);
	return true;
}

bool UAVVehicleDamageComponent::IsNearLocalView(const FVector& Location, float MaxDistance) const
{
	if (MaxDistance <= 0.f)
	{
		return true;
	}
	FVector ViewLocation;
	if (!GetLocalViewLocation(ViewLocation))
	{
		return true;   // sin espectador local (tests): no cortar
	}
	return FVector::DistSquared(ViewLocation, Location) <= FMath::Square(MaxDistance);
}

void UAVVehicleDamageComponent::SpawnOneShotFX(const TSoftObjectPtr<UNiagaraSystem>& System, const FVector& Location)
{
	if (System.IsNull())
	{
		return;
	}
	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	if (!IsNearLocalView(Location, Settings ? Settings->FXCullDistance : 12000.f))
	{
		return;
	}
	if (UNiagaraSystem* Loaded = LoadSoft(System))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Loaded, Location, FRotator::ZeroRotator, FVector(1.f), true, true, ENCPoolMethod::AutoRelease, true);
	}
}

void UAVVehicleDamageComponent::SetEffectActive(TObjectPtr<UNiagaraComponent>& Comp, const TSoftObjectPtr<UNiagaraSystem>& System, bool bActive)
{
	if (!bActive)
	{
		if (Comp && Comp->IsActive())
		{
			Comp->Deactivate();
		}
		return;
	}
	if (!Comp)
	{
		UNiagaraSystem* Loaded = LoadSoft(System);
		if (!Loaded || !OwnerMesh || !Definition)
		{
			return;
		}
		const bool bHasSocket = !Definition->EngineFXSocket.IsNone() && OwnerMesh->DoesSocketExist(Definition->EngineFXSocket);
		Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(Loaded, OwnerMesh, bHasSocket ? Definition->EngineFXSocket : NAME_None,
			bHasSocket ? FVector::ZeroVector : Definition->EngineFXOffset, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy*/ false, /*bAutoActivate*/ true, ENCPoolMethod::None, /*bPreCullCheck*/ false);
		return;
	}
	if (!Comp->IsActive())
	{
		Comp->Activate(true);
	}
}

void UAVVehicleDamageComponent::UpdateEffects()
{
	if (!Definition || !ShouldRunVisuals())
	{
		return;
	}

	const FAVVehicleDamageNetState& State = DamageState;
	const float EngineHealth = GetEngineHealthNormalized();
	const EAVVehicleFireState Fire = GetFireState();

	bool bFire = (Fire == EAVVehicleFireState::Burning);
	if (State.bDestroyed)
	{
		bFire = (GetServerTimeSeconds() - State.DestroyedServerTime) < Definition->WreckFireDuration;
	}
	const bool bSmoke = State.bDestroyed || Fire != EAVVehicleFireState::None || EngineHealth <= Definition->SmokeBelowEngineHealth;
	bWantsEffects = bFire || bSmoke;

	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	bool bEnable = bWantsEffects && IsNearLocalView(GetWorldCenter(), Settings ? Settings->FXCullDistance : 12000.f);

	UAVVehicleDamageSubsystem* Subsystem = UAVVehicleDamageSubsystem::Get(this);
	if (bEnable && !bHasFXSlot)
	{
		bHasFXSlot = Subsystem ? Subsystem->TryAcquireFXSlot() : true;
		bEnable = bHasFXSlot;
	}

	SetEffectActive(SmokeComponent, Definition->SmokeFX, bEnable && bSmoke);
	SetEffectActive(FireComponent, Definition->FireFX, bEnable && bFire);

	if (!bEnable && bHasFXSlot)
	{
		if (Subsystem)
		{
			Subsystem->ReleaseFXSlot();
		}
		bHasFXSlot = false;
	}
}

void UAVVehicleDamageComponent::PreloadCosmeticAssets()
{
	if (!Definition)
	{
		return;
	}
	UAssetManager* AssetManager = UAssetManager::GetIfInitialized();
	if (!AssetManager)
	{
		return;
	}

	TArray<FSoftObjectPath> Paths;
	auto AddPath = [&Paths](const FSoftObjectPath& Path)
	{
		if (!Path.IsNull())
		{
			Paths.AddUnique(Path);
		}
	};
	AddPath(Definition->SmokeFX.ToSoftObjectPath());
	AddPath(Definition->FireFX.ToSoftObjectPath());
	AddPath(Definition->ExplosionFX.ToSoftObjectPath());
	AddPath(Definition->GlassShatterFX.ToSoftObjectPath());
	AddPath(Definition->BrokenGlassMaterial.ToSoftObjectPath());
	AddPath(Definition->DestroyedMaterial.ToSoftObjectPath());
	for (const FAVGlassConfig& Glass : Definition->Glass)
	{
		AddPath(Glass.BrokenMaterial.ToSoftObjectPath());
	}
	for (const FAVDetachablePartConfig& Part : Definition->Parts)
	{
		AddPath(Part.PhysicsMesh.ToSoftObjectPath());
	}

	if (Paths.Num() > 0)
	{
		CosmeticPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Tick (solo cuando hace falta)
// ---------------------------------------------------------------------------------------------------------------

void UAVVehicleDamageComponent::UpdateTickState()
{
	const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
	const bool bAuthority = HasAuthorityOwner() && bInitialized && !DamageState.bDestroyed;
	const bool bVisualTick = ShouldRunVisuals() && (bDeformInterpolating || bWantsEffects);
	const bool bNeedTick = bAuthority || bVisualTick;

	if (bNeedTick)
	{
		float Interval = 0.f;
		const float SampleInterval = Settings ? Settings->ServerVelocitySampleInterval : 0.033f;
		const float VisualInterval = Settings ? Settings->VisualTickInterval : 0.05f;
		if (bAuthority && bVisualTick)
		{
			Interval = FMath::Min(SampleInterval, VisualInterval);
		}
		else
		{
			Interval = bAuthority ? SampleInterval : VisualInterval;
		}
		if (!FMath::IsNearlyEqual(GetComponentTickInterval(), Interval))
		{
			SetComponentTickInterval(Interval);
		}
	}
	if (IsComponentTickEnabled() != bNeedTick)
	{
		SetComponentTickEnabled(bNeedTick);
	}
}

void UAVVehicleDamageComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bInitialized)
	{
		return;
	}

	// Servidor: velocidad previa al paso de fisica (el callback de choque llega con velocidad ya resuelta).
	if (HasAuthorityOwner())
	{
		LastSampledVelocity = GetCurrentVelocity();
	}

	if (ShouldRunVisuals())
	{
		if (bDeformInterpolating && Definition)
		{
			bool bAnyDiff = false;
			for (int32 Zone = 0; Zone < AVVehicleDamage::NumZones; ++Zone)
			{
				CurrentDeform[Zone] = FMath::FInterpTo(CurrentDeform[Zone], TargetDeform[Zone], DeltaTime, Definition->DeformInterpSpeed);
				if (FMath::IsNearlyEqual(CurrentDeform[Zone], TargetDeform[Zone], 0.001f))
				{
					CurrentDeform[Zone] = TargetDeform[Zone];
				}
				else
				{
					bAnyDiff = true;
				}
			}
			ApplyDeformation();
			bDeformInterpolating = bAnyDiff;
		}

		if (bWantsEffects)
		{
			const UAVVehicleDamageSettings* Settings = UAVVehicleDamageSettings::Get();
			FXCheckAccumulator += DeltaTime;
			if (FXCheckAccumulator >= (Settings ? Settings->FXCullCheckInterval : 0.5f))
			{
				FXCheckAccumulator = 0.f;
				UpdateEffects();
			}
		}
	}

	UpdateTickState();
}
