// American Vice - AVCore: contratos compartidos. Propiedad: arquitecto (ver Docs/Architecture.md).

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FAVCoreModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
