// American Vice - modulo AVRagdoll. Propiedad: arquitecto (ver Docs/Architecture.md).

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FAVRagdollModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
