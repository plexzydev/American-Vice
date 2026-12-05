// American Vice - utilidades del catalogo de animaciones (P15).

#include "Catalog/AVAnimCatalogLibrary.h"
#include "Engine/DataTable.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimMontage.h"
#include "Animation/Skeleton.h"
#include "Animation/MirrorDataTable.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "AVLog.h"

namespace AVAnimCatalog
{
	// True si la tabla usa FAVAnimCatalogRow (o derivada); Warning si es de otro tipo.
	static bool IsCatalogTable(const UDataTable* Catalog)
	{
		if (!Catalog)
		{
			return false;
		}
		const UScriptStruct* RowStruct = Catalog->GetRowStruct();
		if (!RowStruct || !RowStruct->IsChildOf(FAVAnimCatalogRow::StaticStruct()))
		{
			UE_LOG(LogAVAnimCatalog, Warning, TEXT("DataTable '%s' no usa FAVAnimCatalogRow."), *Catalog->GetName());
			return false;
		}
		return true;
	}

	// Normaliza "PSD_Standing" y "Standing" al mismo nombre para comparar.
	static FString NormalizeDatabaseName(const FName Name)
	{
		FString Result = Name.ToString();
		Result.RemoveFromStart(TEXT("PSD_"), ESearchCase::IgnoreCase);
		return Result;
	}
}

bool UAVAnimCatalogLibrary::GetCatalogRow(const UDataTable* Catalog, FName AnimId, FAVAnimCatalogRow& OutRow)
{
	if (!AVAnimCatalog::IsCatalogTable(Catalog))
	{
		return false;
	}
	if (const FAVAnimCatalogRow* Row = Catalog->FindRow<FAVAnimCatalogRow>(AnimId, TEXT("UAVAnimCatalogLibrary::GetCatalogRow"), false))
	{
		OutRow = *Row;
		return true;
	}
	return false;
}

void UAVAnimCatalogLibrary::GetCatalogRowsByCategory(const UDataTable* Catalog, EAVAnimCategory Category, bool bOnlyAvailable, TArray<FName>& OutAnimIds)
{
	OutAnimIds.Reset();
	if (!AVAnimCatalog::IsCatalogTable(Catalog))
	{
		return;
	}
	for (const TPair<FName, uint8*>& Pair : Catalog->GetRowMap())
	{
		const FAVAnimCatalogRow* Row = reinterpret_cast<const FAVAnimCatalogRow*>(Pair.Value);
		if (Row && Row->Category == Category && (!bOnlyAvailable || Row->IsAvailable()))
		{
			OutAnimIds.Add(Pair.Key);
		}
	}
}

void UAVAnimCatalogLibrary::GetCatalogRowsByPoseSearchDatabase(const UDataTable* Catalog, FName DatabaseName, TArray<FName>& OutAnimIds)
{
	OutAnimIds.Reset();
	if (!AVAnimCatalog::IsCatalogTable(Catalog) || DatabaseName.IsNone())
	{
		return;
	}
	const FString Wanted = AVAnimCatalog::NormalizeDatabaseName(DatabaseName);
	for (const TPair<FName, uint8*>& Pair : Catalog->GetRowMap())
	{
		const FAVAnimCatalogRow* Row = reinterpret_cast<const FAVAnimCatalogRow*>(Pair.Value);
		if (Row && !Row->PoseSearchDatabase.IsNone()
			&& AVAnimCatalog::NormalizeDatabaseName(Row->PoseSearchDatabase).Equals(Wanted, ESearchCase::IgnoreCase))
		{
			OutAnimIds.Add(Pair.Key);
		}
	}
}

int32 UAVAnimCatalogLibrary::CountCatalogRowsWithStatus(const UDataTable* Catalog, EAVAnimCatalogStatus Status)
{
	if (!AVAnimCatalog::IsCatalogTable(Catalog))
	{
		return 0;
	}
	int32 Count = 0;
	for (const TPair<FName, uint8*>& Pair : Catalog->GetRowMap())
	{
		const FAVAnimCatalogRow* Row = reinterpret_cast<const FAVAnimCatalogRow*>(Pair.Value);
		if (Row && Row->Status == Status)
		{
			++Count;
		}
	}
	return Count;
}

bool UAVAnimCatalogLibrary::IsCatalogRowAvailable(const FAVAnimCatalogRow& Row)
{
	return Row.IsAvailable();
}

bool UAVAnimCatalogLibrary::InitializePoseSearchSchema(UPoseSearchSchema* Schema, USkeleton* Skeleton, UMirrorDataTable* MirrorDataTable, int32 SampleRate)
{
#if WITH_EDITOR
	if (!Schema || !Skeleton)
	{
		UE_LOG(LogAVAnimCatalog, Warning, TEXT("InitializePoseSearchSchema: schema o esqueleto nulo."));
		return false;
	}

	Schema->Modify();
	Schema->SampleRate = FMath::Clamp(SampleRate, 1, 240);

	if (Schema->GetRoledSkeletons().IsEmpty())
	{
		Schema->AddSkeleton(Skeleton, MirrorDataTable);
	}
	else if (FPoseSearchRoledSkeleton* Roled = Schema->GetRoledSkeleton(Schema->GetDefaultRole()))
	{
		Roled->Skeleton = Skeleton;
		if (MirrorDataTable)
		{
			Roled->MirrorDataTable = MirrorDataTable;
		}
	}

	// Canales por defecto del motor (trayectoria + pose) solo si el schema esta vacio: no pisa ajustes manuales.
	if (Schema->GetChannels().IsEmpty())
	{
		Schema->AddDefaultChannels();
	}

	Schema->PostEditChange();
	Schema->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool UAVAnimCatalogLibrary::SetPoseSearchDatabaseSchema(UPoseSearchDatabase* Database, UPoseSearchSchema* Schema)
{
#if WITH_EDITOR
	if (!Database || !Schema)
	{
		return false;
	}
	if (Database->Schema.Get() != Schema)
	{
		Database->Modify();
		Database->Schema = Schema;
		Database->PostEditChange();
		Database->MarkPackageDirty();
	}
	return true;
#else
	return false;
#endif
}

bool UAVAnimCatalogLibrary::AddAnimationToPoseSearchDatabase(UPoseSearchDatabase* Database, UAnimSequenceBase* Animation, bool bMirrored, bool bDisableReselection)
{
#if WITH_EDITOR
	if (!Database || !Animation)
	{
		UE_LOG(LogAVAnimCatalog, Warning, TEXT("AddAnimationToPoseSearchDatabase: base o animacion nula."));
		return false;
	}

	// El espejado requiere MirrorDataTable en el schema; si no hay, se indexa solo el original.
	const UPoseSearchSchema* Schema = Database->Schema;
	const bool bCanMirror = bMirrored && Schema && Schema->GetMirrorDataTable(Schema->GetDefaultRole()) != nullptr;
	const EPoseSearchMirrorOption WantedMirror = bCanMirror ? EPoseSearchMirrorOption::UnmirroredAndMirrored : EPoseSearchMirrorOption::UnmirroredOnly;

	const int32 NumAssets = Database->GetNumAnimationAssets();
	for (int32 Index = 0; Index < NumAssets; ++Index)
	{
		if (Database->GetAnimationAsset(Index) != Animation)
		{
			continue;
		}
		if (const FPoseSearchDatabaseAnimationAsset* Existing = Database->GetDatabaseAnimationAsset(Index))
		{
			if (Existing->MirrorOption != WantedMirror || Existing->bDisableReselection != bDisableReselection)
			{
				FPoseSearchDatabaseAnimationAsset Updated = *Existing;
				Updated.MirrorOption = WantedMirror;
				Updated.bDisableReselection = bDisableReselection;
				Database->Modify();
				Database->SetAnimationAssetAt(Updated, Index);
				Database->PostEditChange();
				Database->MarkPackageDirty();
			}
		}
		return true;
	}

	FPoseSearchDatabaseAnimationAsset Entry;
	Entry.AnimAsset = Animation;
	Entry.MirrorOption = WantedMirror;
	Entry.bDisableReselection = bDisableReselection;

	Database->Modify();
	Database->AddAnimationAsset(Entry);
	Database->PostEditChange();
	Database->MarkPackageDirty();
	UE_LOG(LogAVAnimCatalog, Log, TEXT("'%s' agregada a '%s'."), *Animation->GetName(), *Database->GetName());
	return true;
#else
	return false;
#endif
}

int32 UAVAnimCatalogLibrary::RemoveInvalidPoseSearchDatabaseEntries(UPoseSearchDatabase* Database)
{
#if WITH_EDITOR
	if (!Database)
	{
		return 0;
	}
	int32 Removed = 0;
	for (int32 Index = Database->GetNumAnimationAssets() - 1; Index >= 0; --Index)
	{
		if (Database->GetAnimationAsset(Index) == nullptr)
		{
			if (Removed == 0)
			{
				Database->Modify();
			}
			Database->RemoveAnimationAssetAt(Index);
			++Removed;
		}
	}
	if (Removed > 0)
	{
		Database->PostEditChange();
		Database->MarkPackageDirty();
	}
	return Removed;
#else
	return 0;
#endif
}

bool UAVAnimCatalogLibrary::SetMontageSlotName(UAnimMontage* Montage, FName SlotName)
{
#if WITH_EDITOR
	if (!Montage || SlotName.IsNone() || Montage->SlotAnimTracks.IsEmpty())
	{
		return false;
	}
	Montage->Modify();
	for (FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
	{
		Track.SlotName = SlotName;
	}
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}
