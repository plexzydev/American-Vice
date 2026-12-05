// American Vice - modulo AVDamage. Propiedad: arquitecto (ver Docs/Architecture.md).

#include "AVDamageModule.h"
#include "Modules/ModuleManager.h"

void FAVDamageModule::StartupModule()
{
	// Sin inicializacion global: cada sistema se registra en sus propios subsistemas/componentes.
}

void FAVDamageModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FAVDamageModule, AVDamage)
