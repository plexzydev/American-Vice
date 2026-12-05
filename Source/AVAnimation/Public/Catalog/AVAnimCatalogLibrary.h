// American Vice - utilidades del catalogo de animaciones (P15).
// Consultas de runtime sobre DT_AnimCatalog + ayudas de editor que usan los scripts de Python
// (Tools/Unreal/Import) para cosas que el motor no expone a Python (Pose Search, slots de montaje).

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Catalog/AVAnimCatalogRow.h"
#include "AVAnimCatalogLibrary.generated.h"

class UDataTable;
class UAnimMontage;
class USkeleton;
class UMirrorDataTable;
class UPoseSearchSchema;
class UPoseSearchDatabase;

UCLASS()
class AVANIMATION_API UAVAnimCatalogLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// ---- Runtime: consultas sobre el DataTable del catalogo ----

	/** Copia la fila AnimId. False si la tabla no es de FAVAnimCatalogRow o la fila no existe. */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog")
	static bool GetCatalogRow(const UDataTable* Catalog, FName AnimId, FAVAnimCatalogRow& OutRow);

	/** AnimIds de una categoria. bOnlyAvailable = solo las importadas con asset. */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog")
	static void GetCatalogRowsByCategory(const UDataTable* Catalog, EAVAnimCategory Category, bool bOnlyAvailable, TArray<FName>& OutAnimIds);

	/** AnimIds asignados a una base de Pose Search (columna PoseSearchDatabase). */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog")
	static void GetCatalogRowsByPoseSearchDatabase(const UDataTable* Catalog, FName DatabaseName, TArray<FName>& OutAnimIds);

	/** Cantidad de filas en un estado (para reportes de avance). */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog")
	static int32 CountCatalogRowsWithStatus(const UDataTable* Catalog, EAVAnimCatalogStatus Status);

	UFUNCTION(BlueprintPure, Category = "AV|AnimCatalog")
	static bool IsCatalogRowAvailable(const FAVAnimCatalogRow& Row);

	// ---- Editor (los usa Python; en builds sin editor devuelven false sin hacer nada) ----

	/** Asigna esqueleto/mirror/sample rate al schema y agrega canales por defecto (trayectoria + pose) si no tiene. */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog|Editor")
	static bool InitializePoseSearchSchema(UPoseSearchSchema* Schema, USkeleton* Skeleton, UMirrorDataTable* MirrorDataTable, int32 SampleRate);

	/** Asigna el schema a la base (si es distinto). */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog|Editor")
	static bool SetPoseSearchDatabaseSchema(UPoseSearchDatabase* Database, UPoseSearchSchema* Schema);

	/**
	 * Agrega la animacion a la base si no esta; si ya esta actualiza la opcion de espejado.
	 * bMirrored solo se aplica si el schema tiene MirrorDataTable. Devuelve true si la base quedo con la animacion.
	 */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog|Editor")
	static bool AddAnimationToPoseSearchDatabase(UPoseSearchDatabase* Database, UAnimSequenceBase* Animation, bool bMirrored, bool bDisableReselection);

	/** Quita entradas vacias (assets borrados). Devuelve cuantas quito. */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog|Editor")
	static int32 RemoveInvalidPoseSearchDatabaseEntries(UPoseSearchDatabase* Database);

	/** Renombra el slot de todas las pistas del montaje (ej. FullBody/UpperBody de FAVAnimNames). */
	UFUNCTION(BlueprintCallable, Category = "AV|AnimCatalog|Editor")
	static bool SetMontageSlotName(UAnimMontage* Montage, FName SlotName);
};
