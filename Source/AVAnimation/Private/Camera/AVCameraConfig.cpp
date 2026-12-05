// American Vice - perfiles de camara por contexto (P11).

#include "Camera/AVCameraConfig.h"

UAVCameraConfig::UAVCameraConfig()
{
	// Calle: distancia media, hombro derecho.
	FAVCameraProfile Street;
	Street.ArmLength = 300.f;
	Street.ShoulderOffset = FVector(0.0, 45.0, 60.0);
	Street.PivotOffset = FVector(0.0, 0.0, 50.0);
	Street.FieldOfView = 80.f;
	Street.BlendTime = 0.35f;
	Street.LocationLagSpeed = 12.f;
	Street.MaxLagDistance = 100.f;
	Profiles.Add(EAVCameraContext::Street, Street);

	// Interior: cerca, FOV mas cerrado, transicion mas lenta.
	FAVCameraProfile Interior = Street;
	Interior.ArmLength = 170.f;
	Interior.ShoulderOffset = FVector(0.0, 40.0, 55.0);
	Interior.FieldOfView = 75.f;
	Interior.BlendTime = 0.5f;
	Interior.LocationLagSpeed = 14.f;
	Interior.MaxLagDistance = 60.f;
	Profiles.Add(EAVCameraContext::Interior, Interior);

	// Vehiculo: lejos y centrada, auto-alineado al rumbo, brazo/FOV extra por velocidad.
	FAVCameraProfile Vehicle;
	Vehicle.ArmLength = 650.f;
	Vehicle.ShoulderOffset = FVector(0.0, 0.0, 60.0);
	// Ojo: con bUseVehicleDefinitionOverrides se suma CameraOffset de la definicion de P03 (default Z=150).
	Vehicle.PivotOffset = FVector(0.0, 0.0, 60.0);
	Vehicle.FieldOfView = 85.f;
	Vehicle.BlendTime = 0.6f;
	Vehicle.LocationLagSpeed = 20.f;
	Vehicle.MaxLagDistance = 120.f;
	Vehicle.PitchMin = -50.f;
	Vehicle.PitchMax = 40.f;
	Vehicle.bAutoAlignBehindTarget = true;
	Vehicle.AutoAlignDelay = 1.5f;
	Vehicle.AutoAlignSpeed = 3.f;
	Vehicle.AutoAlignMinSpeedKmh = 10.f;
	Vehicle.SpeedArmLengthBonus = 150.f;
	Vehicle.SpeedForMaxBonusKmh = 120.f;
	Vehicle.SpeedFieldOfViewBonus = 5.f;
	Profiles.Add(EAVCameraContext::Vehicle, Vehicle);

	// Apuntando: zoom al hombro, sin lag (precision).
	FAVCameraProfile Aiming = Street;
	Aiming.ArmLength = 110.f;
	Aiming.ShoulderOffset = FVector(0.0, 60.0, 65.0);
	Aiming.FieldOfView = 60.f;
	Aiming.BlendTime = 0.15f;
	Aiming.LocationLagSpeed = 0.f;
	Aiming.MaxLagDistance = 0.f;
	Profiles.Add(EAVCameraContext::Aiming, Aiming);

	// Ragdoll: sigue a la pelvis desde un poco mas lejos, con lag suave.
	FAVCameraProfile Ragdoll = Street;
	Ragdoll.ArmLength = 380.f;
	Ragdoll.ShoulderOffset = FVector(0.0, 0.0, 60.0);
	Ragdoll.PivotOffset = FVector(0.0, 0.0, 30.0);
	Ragdoll.FieldOfView = 80.f;
	Ragdoll.BlendTime = 0.4f;
	Ragdoll.LocationLagSpeed = 6.f;
	Ragdoll.MaxLagDistance = 150.f;
	Profiles.Add(EAVCameraContext::Ragdoll, Ragdoll);
}

FAVCameraProfile UAVCameraConfig::GetProfile(EAVCameraContext Context) const
{
	if (const FAVCameraProfile* Found = Profiles.Find(Context))
	{
		return *Found;
	}
	// Faltante en el asset: usar el default del CDO para ese contexto.
	const UAVCameraConfig* Defaults = GetDefault<UAVCameraConfig>();
	if (Defaults != this)
	{
		if (const FAVCameraProfile* DefaultFound = Defaults->Profiles.Find(Context))
		{
			return *DefaultFound;
		}
	}
	return FAVCameraProfile();
}
