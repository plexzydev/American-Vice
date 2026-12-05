// American Vice - estado global de entorno. Propiedad: arquitecto.

#include "Environment/AVEnvironmentSubsystem.h"
#include "AVCoreSettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void UAVEnvironmentSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TimeOfDayHours = UAVCoreSettings::Get()->DefaultTimeOfDayHours;
	SetWeather(EAVWeather::Clear);
}

void UAVEnvironmentSubsystem::SetTimeOfDayHours(float NewHours)
{
	TimeOfDayHours = FMath::Fmod(NewHours, 24.f);
	if (TimeOfDayHours < 0.f)
	{
		TimeOfDayHours += 24.f;
	}
	OnEnvironmentChanged.Broadcast();
}

void UAVEnvironmentSubsystem::SetWeather(EAVWeather NewWeather)
{
	Weather = NewWeather;
	const float* Wetness = UAVCoreSettings::Get()->WeatherSurfaceWetness.Find(NewWeather);
	WeatherWetness = Wetness ? FMath::Clamp(*Wetness, 0.f, 1.f) : 0.f;
	OnEnvironmentChanged.Broadcast();
}

float UAVEnvironmentSubsystem::GetSurfaceWetness() const
{
	return WetnessOverride >= 0.f ? WetnessOverride : WeatherWetness;
}

void UAVEnvironmentSubsystem::SetSurfaceWetnessOverride(float Wetness)
{
	WetnessOverride = Wetness < 0.f ? -1.f : FMath::Clamp(Wetness, 0.f, 1.f);
	OnEnvironmentChanged.Broadcast();
}

UAVEnvironmentSubsystem* UAVEnvironmentSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext || !GEngine)
	{
		return nullptr;
	}
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UAVEnvironmentSubsystem>() : nullptr;
}
