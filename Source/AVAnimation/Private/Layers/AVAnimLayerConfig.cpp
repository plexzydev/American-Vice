// American Vice - tuning de las capas de animacion (P11).

#include "Layers/AVAnimLayerConfig.h"
#include "Animation/AnimSequence.h"

const UAVAnimLayerConfig* UAVAnimLayerConfig::Resolve(const UAVAnimLayerConfig* Override)
{
	return Override ? Override : GetDefault<UAVAnimLayerConfig>();
}
