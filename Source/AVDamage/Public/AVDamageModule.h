// American Vice - modulo AVDamage. Propiedad: arquitecto (ver Docs/Architecture.md).

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FAVDamageModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
