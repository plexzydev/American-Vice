// American Vice - modulo AVVehicles. Propiedad: arquitecto (ver Docs/Architecture.md).

#include "AVVehiclesModule.h"
#include "Modules/ModuleManager.h"

void FAVVehiclesModule::StartupModule()
{
	// Sin inicializacion global: cada sistema se registra en sus propios subsistemas/componentes.
}

void FAVVehiclesModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FAVVehiclesModule, AVVehicles)
