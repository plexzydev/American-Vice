// American Vice - modulo AVAnimation. Propiedad: arquitecto (ver Docs/Architecture.md).

#include "AVAnimationModule.h"
#include "Modules/ModuleManager.h"

void FAVAnimationModule::StartupModule()
{
	// Sin inicializacion global: cada sistema se registra en sus propios subsistemas/componentes.
}

void FAVAnimationModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FAVAnimationModule, AVAnimation)
