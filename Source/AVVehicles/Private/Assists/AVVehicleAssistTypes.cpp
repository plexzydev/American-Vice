// American Vice - tipos de asistencias (P03).

#include "Assists/AVVehicleAssistTypes.h"

FAVVehicleAssistConfig::FAVVehicleAssistConfig()
{
	// Limite de direccion por velocidad (km/h -> fraccion maxima). Suave: Chaos ya limita con su propia curva.
	if (FRichCurve* Curve = SteeringLimitBySpeedKmh.GetRichCurve())
	{
		Curve->Reset();
		Curve->AddKey(0.f, 1.f);
		Curve->AddKey(60.f, 1.f);
		Curve->AddKey(120.f, 0.75f);
		Curve->AddKey(200.f, 0.5f);
	}
}
