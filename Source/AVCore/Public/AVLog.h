// American Vice - categorias de log por modulo/sistema. Propiedad: arquitecto.
// Uso: UE_LOG(LogAVTires, Verbose, TEXT("...")). Todas exportadas desde AVCore.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"

AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVCore, Log, All);

// AVVehicles
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVVehicles, Log, All);        // P03 (general)
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVTires, Log, All);           // P01
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVVehicleDynamics, Log, All); // P02
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVVehicleNet, Log, All);      // P04

// AVDamage
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVDamage, Log, All);          // P08
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVBreakables, Log, All);      // P09

// AVRagdoll
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVRagdoll, Log, All);         // P05
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVImpactReaction, Log, All);  // P06
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVRagdollRecovery, Log, All); // P07

// AVAnimation
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVAnimation, Log, All);       // P10 / P11
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVTraversal, Log, All);       // P12
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVVehicleInteraction, Log, All); // P13
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVAnimCatalog, Log, All);     // P15

// AVTesting
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVBot, Log, All);             // P17
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVCommandServer, Log, All);   // P18
AVCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogAVTests, Log, All);           // P19
