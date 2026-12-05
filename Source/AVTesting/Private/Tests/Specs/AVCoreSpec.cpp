// American Vice - Automation Specs de AVCore (P19): zonas de hueso, cadenas, zonas de vehiculo,
// eventos de impacto y entrada por defecto. Sin mundo: rapidas, corren en cada build de editor.
// Session Frontend > Automation > "AmericanVice.Core".

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AVCoreTypes.h"
#include "AVImpactTypes.h"
#include "AVImpactLibrary.h"
#include "Input/AVInputConfig.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/Class.h"

namespace AVCoreSpecPrivate
{
	/** Compara enums UENUM mostrando nombres legibles en el error. */
	template <typename TEnum>
	static bool TestEnumEqual(FAutomationTestBase& Test, const FString& What, TEnum Actual, TEnum Expected)
	{
		return Test.TestEqual(What, UEnum::GetValueAsString(Actual), UEnum::GetValueAsString(Expected));
	}
}

// ---------------------------------------------------------------------------------------------
// Zonas del cuerpo y cadenas del ragdoll
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVCoreBodyZoneSpec, "AmericanVice.Core.BodyZones", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVCoreBodyZoneSpec)

void FAVCoreBodyZoneSpec::Define()
{
	using namespace AVCoreSpecPrivate;

	Describe(TEXT("GetDefaultBodyZoneForBone (SK_Mannequin)"), [this]()
	{
		It(TEXT("mapea cabeza, cuello y torso"), [this]()
		{
			TestEnumEqual(*this, TEXT("head"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("head")), EAVBodyZone::Head);
			TestEnumEqual(*this, TEXT("neck_01"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("neck_01")), EAVBodyZone::Neck);
			TestEnumEqual(*this, TEXT("neck_02"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("neck_02")), EAVBodyZone::Neck);
			TestEnumEqual(*this, TEXT("spine_01"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("spine_01")), EAVBodyZone::Abdomen);
			TestEnumEqual(*this, TEXT("spine_02"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("spine_02")), EAVBodyZone::Abdomen);
			TestEnumEqual(*this, TEXT("spine_03"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("spine_03")), EAVBodyZone::Chest);
			TestEnumEqual(*this, TEXT("spine_05"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("spine_05")), EAVBodyZone::Chest);
			TestEnumEqual(*this, TEXT("pelvis"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("pelvis")), EAVBodyZone::Pelvis);
		});

		It(TEXT("mapea brazos y manos con lado"), [this]()
		{
			TestEnumEqual(*this, TEXT("clavicle_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("clavicle_l")), EAVBodyZone::LeftArm);
			TestEnumEqual(*this, TEXT("upperarm_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("upperarm_l")), EAVBodyZone::LeftArm);
			TestEnumEqual(*this, TEXT("lowerarm_r"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("lowerarm_r")), EAVBodyZone::RightArm);
			TestEnumEqual(*this, TEXT("hand_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("hand_l")), EAVBodyZone::LeftHand);
			TestEnumEqual(*this, TEXT("hand_r"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("hand_r")), EAVBodyZone::RightHand);
			TestEnumEqual(*this, TEXT("index_01_r"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("index_01_r")), EAVBodyZone::RightHand);
			TestEnumEqual(*this, TEXT("thumb_02_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("thumb_02_l")), EAVBodyZone::LeftHand);
		});

		It(TEXT("mapea piernas y pies con lado"), [this]()
		{
			TestEnumEqual(*this, TEXT("thigh_r"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("thigh_r")), EAVBodyZone::RightLeg);
			TestEnumEqual(*this, TEXT("calf_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("calf_l")), EAVBodyZone::LeftLeg);
			TestEnumEqual(*this, TEXT("foot_l"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("foot_l")), EAVBodyZone::LeftFoot);
			TestEnumEqual(*this, TEXT("ball_r"), UAVImpactLibrary::GetDefaultBodyZoneForBone(TEXT("ball_r")), EAVBodyZone::RightFoot);
		});

		It(TEXT("devuelve None sin hueso"), [this]()
		{
			TestEnumEqual(*this, TEXT("NAME_None"), UAVImpactLibrary::GetDefaultBodyZoneForBone(NAME_None), EAVBodyZone::None);
		});
	});

	Describe(TEXT("GetBodyChainForZone"), [this]()
	{
		It(TEXT("agrupa zonas en cadenas del ragdoll"), [this]()
		{
			TestEnumEqual(*this, TEXT("Head"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::Head), EAVBodyChain::Head);
			TestEnumEqual(*this, TEXT("Neck"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::Neck), EAVBodyChain::Head);
			TestEnumEqual(*this, TEXT("LeftArm"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::LeftArm), EAVBodyChain::Arms);
			TestEnumEqual(*this, TEXT("RightHand"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::RightHand), EAVBodyChain::Arms);
			TestEnumEqual(*this, TEXT("LeftLeg"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::LeftLeg), EAVBodyChain::Legs);
			TestEnumEqual(*this, TEXT("RightFoot"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::RightFoot), EAVBodyChain::Legs);
			TestEnumEqual(*this, TEXT("Chest"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::Chest), EAVBodyChain::Torso);
			TestEnumEqual(*this, TEXT("Pelvis"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::Pelvis), EAVBodyChain::Torso);
			TestEnumEqual(*this, TEXT("None"), UAVImpactLibrary::GetBodyChainForZone(EAVBodyZone::None), EAVBodyChain::Torso);
		});

		It(TEXT("cubre todas las zonas con una cadena valida"), [this]()
		{
			const UEnum* ZoneEnum = StaticEnum<EAVBodyZone>();
			if (!TestNotNull(TEXT("StaticEnum<EAVBodyZone>"), ZoneEnum))
			{
				return;
			}
			for (int32 Index = 0; Index < ZoneEnum->NumEnums() - 1; ++Index)
			{
				const EAVBodyZone Zone = static_cast<EAVBodyZone>(ZoneEnum->GetValueByIndex(Index));
				const EAVBodyChain Chain = UAVImpactLibrary::GetBodyChainForZone(Zone);
				TestTrue(FString::Printf(TEXT("Cadena valida para %s"), *UEnum::GetValueAsString(Zone)),
					static_cast<uint8>(Chain) < static_cast<uint8>(EAVBodyChain::Count));
			}
		});
	});
}

// ---------------------------------------------------------------------------------------------
// Zonas de vehiculo
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVCoreVehicleZoneSpec, "AmericanVice.Core.VehicleZones", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVCoreVehicleZoneSpec)

void FAVCoreVehicleZoneSpec::Define()
{
	using namespace AVCoreSpecPrivate;

	It(TEXT("clasifica direcciones locales cardinales"), [this]()
	{
		TestEnumEqual(*this, TEXT("+X"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(1.0, 0.0, 0.0)), EAVVehicleZone::Front);
		TestEnumEqual(*this, TEXT("-X"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(-1.0, 0.0, 0.0)), EAVVehicleZone::Rear);
		TestEnumEqual(*this, TEXT("+Y"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.0, 1.0, 0.0)), EAVVehicleZone::Right);
		TestEnumEqual(*this, TEXT("-Y"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.0, -1.0, 0.0)), EAVVehicleZone::Left);
		TestEnumEqual(*this, TEXT("+Z"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.0, 0.0, 1.0)), EAVVehicleZone::Roof);
	});

	It(TEXT("usa el umbral de techo sobre la direccion normalizada"), [this]()
	{
		// Casi vertical (z normalizado ~0.98) -> techo; diagonal baja (z ~0.48) -> frente.
		TestEnumEqual(*this, TEXT("(0.2,0,0.9)"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.2, 0.0, 0.9)), EAVVehicleZone::Roof);
		TestEnumEqual(*this, TEXT("(0.9,0.1,0.5)"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.9, 0.1, 0.5)), EAVVehicleZone::Front);
		// Umbral propio: con 0.99 la diagonal alta ya no es techo.
		TestEnumEqual(*this, TEXT("(0.3,0,0.9) umbral 0.99"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.3, 0.0, 0.9), 0.99f), EAVVehicleZone::Front);
	});

	It(TEXT("no falla con direccion nula"), [this]()
	{
		TestEnumEqual(*this, TEXT("Zero"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector::ZeroVector), EAVVehicleZone::Front);
	});

	It(TEXT("desempata por el eje dominante"), [this]()
	{
		TestEnumEqual(*this, TEXT("(0.6,-0.8,0)"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(0.6, -0.8, 0.0)), EAVVehicleZone::Left);
		TestEnumEqual(*this, TEXT("(-0.8,0.6,0)"), UAVImpactLibrary::GetVehicleZoneFromLocalDirection(FVector(-0.8, 0.6, 0.0)), EAVVehicleZone::Rear);
	});
}

// ---------------------------------------------------------------------------------------------
// Eventos de impacto
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVCoreImpactTypesSpec, "AmericanVice.Core.ImpactTypes", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVCoreImpactTypesSpec)

void FAVCoreImpactTypesSpec::Define()
{
	It(TEXT("FAVImpactEvent: IsValid y vector de impulso"), [this]()
	{
		FAVImpactEvent Event;
		TestFalse(TEXT("Evento por defecto invalido"), Event.IsValid());

		Event.Type = EAVImpactType::Bullet;
		Event.Direction = FVector_NetQuantizeNormal(0.0, 1.0, 0.0);
		Event.Impulse = 500.f;
		TestTrue(TEXT("Evento Bullet valido"), Event.IsValid());
		TestEqual(TEXT("GetImpulseVector"), Event.GetImpulseVector(), FVector(0.0, 500.0, 0.0), 0.01f);
	});

	It(TEXT("FAVDamageResult::Accumulate combina resultados"), [this]()
	{
		FAVDamageResult A;
		A.bHandled = true;
		A.AppliedDamage = 10.f;
		A.RemainingHealthNormalized = 0.8f;

		FAVDamageResult B;
		B.bHandled = false;
		B.AppliedDamage = 25.f;
		B.RemainingHealthNormalized = 0.3f;
		B.bKilledOrDestroyed = true;
		B.BodyZone = EAVBodyZone::Head;

		A.Accumulate(B);
		TestTrue(TEXT("bHandled"), A.bHandled);
		TestEqual(TEXT("AppliedDamage"), A.AppliedDamage, 35.f, 0.001f);
		TestEqual(TEXT("RemainingHealthNormalized (minimo)"), A.RemainingHealthNormalized, 0.3f, 0.001f);
		TestTrue(TEXT("bKilledOrDestroyed"), A.bKilledOrDestroyed);
		TestTrue(TEXT("BodyZone tomada del otro"), A.BodyZone == EAVBodyZone::Head);
	});

	It(TEXT("UAVImpactLibrary no aplica nada sin objetivo"), [this]()
	{
		FAVImpactEvent Event;
		Event.Type = EAVImpactType::Explosion;
		const FAVDamageResult Result = UAVImpactLibrary::ApplyImpactToActor(nullptr, Event);
		TestFalse(TEXT("bHandled sin actor"), Result.bHandled);
		TestNull(TEXT("FindRagdoll(nullptr)"), UAVImpactLibrary::FindRagdoll(nullptr));
		TestNull(TEXT("FindVehicleOccupant(nullptr)"), UAVImpactLibrary::FindVehicleOccupant(nullptr));
		TestNull(TEXT("FindVehicle(nullptr)"), UAVImpactLibrary::FindVehicle(nullptr));
	});
}

// ---------------------------------------------------------------------------------------------
// Entrada por defecto (la usan personaje, vehiculo y bot)
// ---------------------------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FAVCoreInputDefaultSpec, "AmericanVice.Core.InputDefault", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAVCoreInputDefaultSpec)

void FAVCoreInputDefaultSpec::Define()
{
	It(TEXT("el default de codigo tiene todas las acciones y ambos contextos"), [this]()
	{
		const UAVInputConfig* Config = UAVInputConfig::GetCodeDefault();
		if (!TestNotNull(TEXT("GetCodeDefault"), Config))
		{
			return;
		}
		TestNotNull(TEXT("OnFootMappingContext"), Config->OnFootMappingContext.Get());
		TestNotNull(TEXT("VehicleMappingContext"), Config->VehicleMappingContext.Get());
		TestTrue(TEXT("Prioridad vehiculo > a pie"), Config->VehicleContextPriority > Config->OnFootContextPriority);

		const UEnum* ActionEnum = StaticEnum<EAVInputAction>();
		if (!TestNotNull(TEXT("StaticEnum<EAVInputAction>"), ActionEnum))
		{
			return;
		}
		for (int32 Index = 0; Index < ActionEnum->NumEnums() - 1; ++Index)
		{
			const EAVInputAction Action = static_cast<EAVInputAction>(ActionEnum->GetValueByIndex(Index));
			TestNotNull(FString::Printf(TEXT("Accion %s"), *UEnum::GetValueAsString(Action)), Config->FindAction(Action));
		}
	});

	It(TEXT("los tipos de valor siguen el contrato"), [this]()
	{
		const UAVInputConfig* Config = UAVInputConfig::GetCodeDefault();
		if (!TestNotNull(TEXT("GetCodeDefault"), Config))
		{
			return;
		}

		auto ExpectType = [this, Config](EAVInputAction Action, EInputActionValueType Expected)
		{
			const UInputAction* InputAction = Config->FindAction(Action);
			if (TestNotNull(FString::Printf(TEXT("Accion %s"), *UEnum::GetValueAsString(Action)), InputAction))
			{
				TestEqual(FString::Printf(TEXT("Tipo de %s"), *UEnum::GetValueAsString(Action)),
					UEnum::GetValueAsString(InputAction->ValueType), UEnum::GetValueAsString(Expected));
			}
		};

		ExpectType(EAVInputAction::Move, EInputActionValueType::Axis2D);
		ExpectType(EAVInputAction::Look, EInputActionValueType::Axis2D);
		ExpectType(EAVInputAction::VehicleLook, EInputActionValueType::Axis2D);
		ExpectType(EAVInputAction::VehicleAirControl, EInputActionValueType::Axis2D);
		ExpectType(EAVInputAction::VehicleThrottle, EInputActionValueType::Axis1D);
		ExpectType(EAVInputAction::VehicleBrake, EInputActionValueType::Axis1D);
		ExpectType(EAVInputAction::VehicleSteer, EInputActionValueType::Axis1D);
		ExpectType(EAVInputAction::Jump, EInputActionValueType::Boolean);
		ExpectType(EAVInputAction::Interact, EInputActionValueType::Boolean);
		ExpectType(EAVInputAction::VehicleExit, EInputActionValueType::Boolean);
		ExpectType(EAVInputAction::CameraSwitchShoulder, EInputActionValueType::Boolean);
	});

	It(TEXT("Resolve respeta el override y nunca queda sin config por defecto"), [this]()
	{
		const UAVInputConfig* CodeDefault = UAVInputConfig::GetCodeDefault();
		TestTrue(TEXT("Resolve(Override) devuelve el override"), UAVInputConfig::Resolve(CodeDefault) == CodeDefault);
		TestNotNull(TEXT("Resolve(nullptr)"), UAVInputConfig::Resolve(nullptr));
		TestTrue(TEXT("GetCodeDefault cacheado"), UAVInputConfig::GetCodeDefault() == CodeDefault);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
