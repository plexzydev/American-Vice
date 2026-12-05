// American Vice - catalogo de animaciones (P15). Fila de DataTable (/Game/Data/DT_AnimCatalog) importada desde
// Content/Data/AnimCatalog.csv. Los scripts de Tools/Unreal/Import actualizan Status/SourceFile/Asset.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "UObject/SoftObjectPtr.h"
#include "AVAnimCatalogRow.generated.h"

class UAnimSequenceBase;

/** Estado de produccion de una animacion del catalogo (orden = avance del pipeline). */
UENUM(BlueprintType)
enum class EAVAnimCatalogStatus : uint8
{
	Pending     UMETA(DisplayName = "Pendiente"),
	InProgress  UMETA(DisplayName = "En progreso"),
	Created     UMETA(DisplayName = "Creada (FBX exportado)"),
	Imported    UMETA(DisplayName = "Importada"),
	Integrated  UMETA(DisplayName = "Integrada")
};

/** Categoria = carpeta de export (Art/Export/Animations/<Category>) y de contenido (/Game/AV/Animations/<Category>). */
UENUM(BlueprintType)
enum class EAVAnimCategory : uint8
{
	Locomotion,
	Parkour,
	Vehicle,
	Melee,
	Weapons,
	Reactions,
	Police,
	Robbery,
	Pedestrian,
	Social,
	Phone,
	Arrest,     // rendirse, ser arrestado/esposado, arrestar
	Loot,       // bolso de botin, meter dinero, caja fuerte
	Hideout,    // construir/colocar objetos del escondite, banco de trabajo
	Gang        // gestos y saludos de banda
};

/**
 * Fila del catalogo de animaciones. RowName = AnimId (columna Name del CSV) = nombre del asset en
 * /Game/AV/Animations/<Category>/<AnimId> y del FBX en Art/Export/Animations/<Category>/<AnimId>.fbx.
 */
USTRUCT(BlueprintType)
struct AVANIMATION_API FAVAnimCatalogRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	EAVAnimCategory Category = EAVAnimCategory::Locomotion;

	/** Escena / situacion de juego donde se usa. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	FString Scene;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog", meta = (MultiLine = "true"))
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	EAVAnimCatalogStatus Status = EAVAnimCatalogStatus::Pending;

	/** FBX fuente relativo a la raiz del proyecto (Art/Export/Animations/<Category>/<AnimId>.fbx). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	FString SourceFile;

	/** Asset importado (secuencia o montaje). Vacio mientras no se importe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	TSoftObjectPtr<UAnimSequenceBase> Asset;

	/** Base de Pose Search (nombre sin prefijo, ej. "Standing" -> PSD_Standing). None = no va a Motion Matching. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	FName PoseSearchDatabase;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	bool bLooping = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	bool bRootMotion = false;

	/** Puede usarse espejada (Pose Search con MirrorDataTable o lado opuesto). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog")
	bool bMirrorable = false;

	/** 1 = imprescindible para sistemas base, 2 = normal, 3 = deseable. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog", meta = (ClampMin = "1", ClampMax = "3"))
	int32 Priority = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Catalog", meta = (MultiLine = "true"))
	FString Notes;

	/** True si la animacion ya esta importada y tiene asset asignado. */
	bool IsAvailable() const;

	//~ FTableRowBase
	virtual void OnPostDataImport(const UDataTable* InDataTable, const FName InRowName, TArray<FString>& OutCollectedImportProblems) override;
};
