// American Vice - ayudas de editor para el contenido de prueba (P19).
#include "Tests/AVTestContentLibrary.h"

#include "AVLog.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"

bool UAVTestContentLibrary::BuildVehicleChassisPhysics(USkeletalMesh* Mesh, FName ChassisBone, FVector BoxCenter, FVector BoxExtent)
{
#if WITH_EDITOR
	if (!Mesh)
	{
		UE_LOG(LogAVTests, Error, TEXT("BuildVehicleChassisPhysics: malla nula."));
		return false;
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 ChassisBoneIndex = RefSkeleton.FindBoneIndex(ChassisBone);
	if (ChassisBoneIndex == INDEX_NONE)
	{
		UE_LOG(LogAVTests, Error, TEXT("BuildVehicleChassisPhysics: %s no tiene el hueso '%s'."), *Mesh->GetName(), *ChassisBone.ToString());
		return false;
	}
	if (BoxExtent.X <= 0.0 || BoxExtent.Y <= 0.0 || BoxExtent.Z <= 0.0)
	{
		UE_LOG(LogAVTests, Error, TEXT("BuildVehicleChassisPhysics: extension de caja invalida %s."), *BoxExtent.ToString());
		return false;
	}

	UPhysicsAsset* PhysicsAsset = Mesh->GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		const FString Name = Mesh->GetName() + TEXT("_PhysicsAsset");
		PhysicsAsset = NewObject<UPhysicsAsset>(Mesh->GetOutermost(), *Name, RF_Public | RF_Standalone | RF_Transactional);
		Mesh->SetPhysicsAsset(PhysicsAsset);
		Mesh->MarkPackageDirty();
	}

	PhysicsAsset->Modify();
	PhysicsAsset->SkeletalBodySetups.Reset();
	PhysicsAsset->ConstraintSetup.Reset();

	USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
	Body->BoneName = ChassisBone;
	Body->PhysicsType = PhysType_Default;
	Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	Body->bConsiderForBounds = true;

	// La caja viene en espacio de componente (X adelante, Z arriba); el cuerpo vive en el espacio del hueso, que puede
	// estar rotado (el exportador de Blender deja la raiz con yaw 90). Se pasa con la pose de referencia del hueso.
	FTransform BoneComponentTransform = FTransform::Identity;
	for (int32 BoneIndex = ChassisBoneIndex; BoneIndex != INDEX_NONE; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
	{
		BoneComponentTransform = BoneComponentTransform * RefSkeleton.GetRefBonePose()[BoneIndex];
	}

	// El importador FBX deja en la raiz la conversion m->cm como escala (100): las formas del cuerpo se escalan con el
	// hueso, asi que la caja se divide por esa escala (uniforme) para medir lo pedido en cm.
	const double BoneScale = FMath::Max(BoneComponentTransform.GetScale3D().GetAbsMax(), UE_KINDA_SMALL_NUMBER);
	FKBoxElem Box(BoxExtent.X * 2.0 / BoneScale, BoxExtent.Y * 2.0 / BoneScale, BoxExtent.Z * 2.0 / BoneScale);
	Box.Center = BoneComponentTransform.InverseTransformPosition(BoxCenter);
	Box.Rotation = BoneComponentTransform.GetRotation().Inverse().Rotator();
	Body->AggGeom.BoxElems.Add(Box);

	PhysicsAsset->SkeletalBodySetups.Add(Body);
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	Body->InvalidatePhysicsData();
	Body->CreatePhysicsMeshes();
	PhysicsAsset->RefreshPhysicsAssetChange();
	PhysicsAsset->MarkPackageDirty();

	UE_LOG(LogAVTests, Log, TEXT("BuildVehicleChassisPhysics: %s -> 1 cuerpo en '%s', caja centro %s extension %s cm."),
		*PhysicsAsset->GetName(), *ChassisBone.ToString(), *BoxCenter.ToString(), *BoxExtent.ToString());
	return true;
#else
	return false;
#endif
}
