// American Vice - P17 Jugador bot: ajustes globales.

#include "Bot/AVBotSettings.h"

UAVBotSettings::UAVBotSettings()
{
	// Los defaults del tuning vienen de los inicializadores de FAVBotTuning.
}

const UAVBotSettings* UAVBotSettings::Get()
{
	return GetDefault<UAVBotSettings>();
}

FName UAVBotSettings::GetCategoryName() const
{
	return TEXT("Game");
}
