// American Vice - modulo AVRagdoll. Propiedad: arquitecto (ver Docs/Architecture.md).

#include "AVRagdollModule.h"
#include "Modules/ModuleManager.h"

void FAVRagdollModule::StartupModule()
{
	// Sin inicializacion global: cada sistema se registra en sus propios subsistemas/componentes.
}

void FAVRagdollModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FAVRagdollModule, AVRagdoll)
