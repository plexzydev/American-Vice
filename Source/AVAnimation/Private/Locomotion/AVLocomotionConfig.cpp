// American Vice - configuracion de locomocion (P10).

#include "Locomotion/AVLocomotionConfig.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "AVLog.h"

UAVLocomotionConfig::UAVLocomotionConfig()
{
	// Defaults de trayectoria pensados para locomocion de personaje a pie (similar a la muestra de Epic, valores propios).
	TrajectoryData.RotateTowardsMovementSpeed = 10.f;
	TrajectoryData.MaxControllerYawRate = 100.f;
	TrajectoryData.BendVelocityTowardsAcceleration = 0.5f;
}

UPoseSearchDatabase* UAVLocomotionConfig::FindDatabase(EAVLocomotionDatabaseKey Key, bool bFallbackToStanding) const
{
	if (const TObjectPtr<UPoseSearchDatabase>* Found = MotionMatchingDatabases.Find(Key))
	{
		if (UPoseSearchDatabase* Database = Found->Get())
		{
			return Database;
		}
	}

	if (bFallbackToStanding && Key != EAVLocomotionDatabaseKey::Standing)
	{
		if (const TObjectPtr<UPoseSearchDatabase>* Standing = MotionMatchingDatabases.Find(EAVLocomotionDatabaseKey::Standing))
		{
			return Standing->Get();
		}
	}

	return nullptr;
}

float UAVLocomotionConfig::GetGaitSpeed(EAVGait Gait) const
{
	switch (Gait)
	{
	case EAVGait::Walk:   return WalkSpeed;
	case EAVGait::Jog:    return JogSpeed;
	case EAVGait::Sprint: return SprintSpeed;
	default:              return JogSpeed;
	}
}

EAVGait UAVLocomotionConfig::ClassifyGait(float Speed2D) const
{
	// Umbrales en el punto medio entre pasos consecutivos.
	const float WalkJogThreshold = 0.5f * (WalkSpeed + JogSpeed);
	const float JogSprintThreshold = 0.5f * (JogSpeed + SprintSpeed);

	if (Speed2D >= JogSprintThreshold)
	{
		return EAVGait::Sprint;
	}
	if (Speed2D >= WalkJogThreshold)
	{
		return EAVGait::Jog;
	}
	return EAVGait::Walk;
}

UAVLocomotionConfig* UAVLocomotionConfig::GetFallbackConfig()
{
	static bool bWarned = false;
	if (!bWarned)
	{
		bWarned = true;
		UE_LOG(LogAVAnimation, Warning, TEXT("UAVLocomotionConfig: no hay asset asignado; se usan los defaults de codigo (sin bases de Motion Matching)."));
	}
	return GetMutableDefault<UAVLocomotionConfig>();
}
