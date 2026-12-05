// American Vice - tipos de traversal (P12).

#include "Traversal/AVTraversalTypes.h"

bool FAVTraversalCheckResult::IsValid() const
{
	return Type != EAVTraversalType::None
		&& !FrontLedgeLocation.ContainsNaN()
		&& !FrontLedgeNormal.ContainsNaN()
		&& !BackLedgeLocation.ContainsNaN()
		&& !BackFloorLocation.ContainsNaN()
		&& FMath::IsFinite(ObstacleHeight)
		&& FMath::IsFinite(ObstacleDepth);
}

FVector FAVTraversalCheckResult::GetTraversalForward() const
{
	const FVector Forward(-FrontLedgeNormal.X, -FrontLedgeNormal.Y, 0.f);
	return Forward.GetSafeNormal();
}
