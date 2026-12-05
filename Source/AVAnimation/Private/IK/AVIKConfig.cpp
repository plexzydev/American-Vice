// American Vice - tuning del IK del personaje (P11).

#include "IK/AVIKConfig.h"

const UAVIKConfig* UAVIKConfig::Resolve(const UAVIKConfig* Override)
{
	return Override ? Override : GetDefault<UAVIKConfig>();
}
