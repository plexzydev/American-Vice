// American Vice - catalogo de animaciones (P15): validacion de filas al importar el CSV.

#include "Catalog/AVAnimCatalogRow.h"
#include "Animation/AnimSequenceBase.h"
#include "AVLog.h"

bool FAVAnimCatalogRow::IsAvailable() const
{
	return Status >= EAVAnimCatalogStatus::Imported && !Asset.IsNull();
}

void FAVAnimCatalogRow::OnPostDataImport(const UDataTable* InDataTable, const FName InRowName, TArray<FString>& OutCollectedImportProblems)
{
	// Saneo barato: nunca falla la importacion, solo reporta inconsistencias para corregir el CSV.
	if (Priority < 1 || Priority > 3)
	{
		OutCollectedImportProblems.Add(FString::Printf(TEXT("Row '%s': Priority %d fuera de rango [1,3], se ajusta."), *InRowName.ToString(), Priority));
		Priority = FMath::Clamp(Priority, 1, 3);
	}

	if (Status >= EAVAnimCatalogStatus::Imported && Asset.IsNull())
	{
		OutCollectedImportProblems.Add(FString::Printf(TEXT("Row '%s': Status Imported/Integrated sin Asset asignado."), *InRowName.ToString()));
	}

	if (Status <= EAVAnimCatalogStatus::InProgress && !Asset.IsNull())
	{
		UE_LOG(LogAVAnimCatalog, Verbose, TEXT("Row '%s': tiene Asset pero Status < Created; av_catalog.py lo actualizara."), *InRowName.ToString());
	}

	if (bLooping && bRootMotion && PoseSearchDatabase.IsNone())
	{
		UE_LOG(LogAVAnimCatalog, Verbose, TEXT("Row '%s': ciclo con root motion sin base de Pose Search."), *InRowName.ToString());
	}
}
