// American Vice - modulo AVTesting. Propiedad: arquitecto (ver Docs/Architecture.md).

#include "AVTestingModule.h"
#include "Modules/ModuleManager.h"

void FAVTestingModule::StartupModule()
{
	// Sin inicializacion global: cada sistema se registra en sus propios subsistemas/componentes.
}

void FAVTestingModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FAVTestingModule, AVTesting)
