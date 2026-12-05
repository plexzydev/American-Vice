// American Vice - ajustes globales de AVCore. Propiedad: arquitecto.

#include "AVCoreSettings.h"

UAVCoreSettings::UAVCoreSettings()
{
	WeatherSurfaceWetness.Add(EAVWeather::Clear, 0.f);
	WeatherSurfaceWetness.Add(EAVWeather::Cloudy, 0.f);
	WeatherSurfaceWetness.Add(EAVWeather::Fog, 0.15f);
	WeatherSurfaceWetness.Add(EAVWeather::Rain, 0.7f);
	WeatherSurfaceWetness.Add(EAVWeather::Storm, 1.f);
}
