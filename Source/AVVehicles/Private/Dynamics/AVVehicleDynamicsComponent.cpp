// American Vice - P02: dinamica de vehiculo (CoM dinamico, transferencia de peso, antivuelco, baches, vuelco, auto-enderezado).

#include "Dynamics/AVVehicleDynamicsComponent.h"
#include "Dynamics/AVVehicleDynamicsDefinition.h"
#include "Dynamics/AVVehicleDynamicsSettings.h"
#include "AVLog.h"

#include "ChaosWheeledVehicleMovementComponent.h"
#include "ChaosVehicleWheel.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "HAL/IConsoleManager.h"
#include "DrawDebugHelpers.h"

namespace AVVehicleDynamicsPrivate
{
	static TAutoConsoleVariable<int32> CVarDynamicsEnable(
		TEXT("av.Vehicle.Dynamics.Enable"), 1,
		TEXT("1 = P02 aplica fuerzas (CoM, antivuelco, baches, vuelco, enderezado). 0 = solo estado."),
		ECVF_Cheat);

	static TAutoConsoleVariable<int32> CVarDynamicsDebug(
		TEXT("av.Vehicle.Dynamics.Debug"), 0,
		TEXT("1 = dibuja CoM, ejes y estado de dinamica de vehiculos (no Shipping)."),
		ECVF_Cheat);

	static constexpr float DefaultGravity = 980.665f;     // cm/s^2
	static constexpr float CmPerSecToKmh = 0.036f;
	static constexpr float MaxAccelG = 4.f;               // filtra picos (teleports, choques)
	static constexpr float MinForceAccel = 20.f;          // cm/s^2: debajo no se aplica torque (deja dormir al cuerpo)
	static constexpr float MinAntiRollDiff = 0.01f;

	static bool GWarnedMissingDefinition = false;
}

UAVVehicleDynamicsComponent::UAVVehicleDynamicsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

void UAVVehicleDynamicsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UAVVehicleDynamicsComponent, bAutoRightEnabled);
}

// ------------------------------------------------------------------------------------------------
// Inicializacion
// ------------------------------------------------------------------------------------------------

void UAVVehicleDynamicsComponent::InitializeDynamics(UChaosWheeledVehicleMovementComponent* InMovement, const UAVVehicleDynamicsDefinition* InDefinition)
{
	if (Movement != InMovement)
	{
		// Otro cuerpo: el COMNudge original hay que volver a capturarlo.
		bCapturedInitialCOMNudge = false;
		SuspensionAppliedFor.Reset();
	}
	Movement = InMovement;
	ResolveDefinition(InDefinition, /*bWarnIfMissing*/ true);

	// Estado limpio (se puede llamar mas de una vez).
	CachedWheelCount = -1;
	WheelCache.Reset();
	bWheelStatePrimed = false;
	bHasLastVelocity = false;
	FilteredLocalAccel = FVector::ZeroVector;
	LongitudinalLoadTransfer = 0.f;
	LateralLoadTransfer = 0.f;
	CurrentDynamicCoMShift = FVector::ZeroVector;
	bHasAppliedCOM = false;
	TimeSinceCOMApply = 0.f;
	StopAutoRight();
	AutoRightCooldownLeft = 0.f;

	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		bAutoRightEnabled = Definition->bAutoRightEnabled;
	}

	if (!Movement)
	{
		if (!bWarnedMissingMovement)
		{
			UE_LOG(LogAVVehicleDynamics, Warning, TEXT("%s: InitializeDynamics sin movimiento de Chaos; la dinamica queda inactiva."), *GetNameSafe(Owner));
			bWarnedMissingMovement = true;
		}
		bInitialized = true;
		return;
	}

	if (FBodyInstance* BI = GetRootBodyInstance())
	{
		if (!bCapturedInitialCOMNudge)
		{
			InitialCOMNudge = BI->COMNudge;
			bCapturedInitialCOMNudge = true;
		}
	}

	if (Movement->GetNumWheels() > 0)
	{
		RebuildWheelCache();
	}
	ApplySuspensionToChaosIfNeeded();

	// CoM base inmediato en todos los roles (tambien proxies, para que su simulacion local coincida).
	UpdateCenterOfMass(0.f, /*bForceApply*/ true, /*bDynamic*/ false);

	bInitialized = true;
	LastRole = ComputeRole();
	UpdateTickInterval(LastRole, false);

	UE_LOG(LogAVVehicleDynamics, Verbose, TEXT("%s: dinamica inicializada (def=%s, ruedas=%d)."),
		*GetNameSafe(Owner), *GetNameSafe(Definition), CachedWheelCount);
}

void UAVVehicleDynamicsComponent::ResolveDefinition(const UAVVehicleDynamicsDefinition* InDefinition, bool bWarnIfMissing)
{
	if (InDefinition)
	{
		Definition = const_cast<UAVVehicleDynamicsDefinition*>(InDefinition);
		return;
	}

	if (const UAVVehicleDynamicsSettings* Settings = UAVVehicleDynamicsSettings::Get())
	{
		if (!Settings->DefaultDynamicsDefinition.IsNull())
		{
			if (UAVVehicleDynamicsDefinition* Loaded = Settings->DefaultDynamicsDefinition.LoadSynchronous())
			{
				Definition = Loaded;
				return;
			}
		}
	}

	// Defaults de codigo (CDO).
	Definition = GetMutableDefault<UAVVehicleDynamicsDefinition>();
	if (bWarnIfMissing && !AVVehicleDynamicsPrivate::GWarnedMissingDefinition)
	{
		AVVehicleDynamicsPrivate::GWarnedMissingDefinition = true;
		UE_LOG(LogAVVehicleDynamics, Warning, TEXT("%s: sin UAVVehicleDynamicsDefinition (ni en el vehiculo ni en los settings); se usan defaults de codigo."),
			*GetNameSafe(GetOwner()));
	}
}

const UAVVehicleDynamicsDefinition* UAVVehicleDynamicsComponent::GetDynamicsDefinition() const
{
	return Definition ? Definition.Get() : GetDefault<UAVVehicleDynamicsDefinition>();
}

void UAVVehicleDynamicsComponent::RebuildWheelCache()
{
	WheelCache.Reset();
	bWheelStatePrimed = false;
	AxleLeftWheel[0] = AxleLeftWheel[1] = INDEX_NONE;
	AxleRightWheel[0] = AxleRightWheel[1] = INDEX_NONE;
	HalfTrackWidth = 80.f;

	if (!Movement)
	{
		CachedWheelCount = -1;
		return;
	}

	const int32 NumWheels = Movement->GetNumWheels();
	CachedWheelCount = NumWheels;
	if (NumWheels <= 0)
	{
		return;
	}

	// LocateBoneOffset exige malla con asset; si no hay, solo offsets.
	const USkinnedMeshComponent* SkinnedMesh = Cast<USkinnedMeshComponent>(Movement->UpdatedPrimitive);
	const bool bCanLocateBones = SkinnedMesh && SkinnedMesh->GetSkinnedAsset() != nullptr;

	WheelCache.SetNum(NumWheels);
	TArray<bool, TInlineAllocator<8>> AxleUndefined;
	AxleUndefined.Init(false, NumWheels);
	float SumX = 0.f;

	for (int32 i = 0; i < NumWheels; ++i)
	{
		FAVDynamicsWheelCache& C = WheelCache[i];
		const bool bHasSetup = Movement->WheelSetups.IsValidIndex(i);
		const UChaosVehicleWheel* WheelCDO = (bHasSetup && Movement->WheelSetups[i].WheelClass)
			? Movement->WheelSetups[i].WheelClass.GetDefaultObject()
			: nullptr;

		// Misma formula que UChaosWheeledVehicleMovementComponent::GetWheelRestingPosition (protegida).
		FVector Offset = WheelCDO ? WheelCDO->Offset : FVector::ZeroVector;
		if (bHasSetup)
		{
			Offset += Movement->WheelSetups[i].AdditionalOffset;
			const FName BoneName = bCanLocateBones ? Movement->WheelSetups[i].BoneName : NAME_None;
			C.LocalPosition = Movement->LocateBoneOffset(BoneName, Offset);
		}
		else
		{
			C.LocalPosition = Offset;
		}

		C.TravelCm = WheelCDO ? FMath::Max(1.f, FMath::Abs(WheelCDO->SuspensionMaxRaise) + FMath::Abs(WheelCDO->SuspensionMaxDrop)) : 20.f;

		if (WheelCDO && WheelCDO->AxleType == EAxleType::Front)
		{
			C.bFront = true;
		}
		else if (WheelCDO && WheelCDO->AxleType == EAxleType::Rear)
		{
			C.bFront = false;
		}
		else
		{
			AxleUndefined[i] = true;
		}
		SumX += C.LocalPosition.X;
	}

	// Ruedas sin eje definido: por posicion respecto al centro.
	const float MeanX = SumX / NumWheels;
	float SumAbsY = 0.f;
	for (int32 i = 0; i < NumWheels; ++i)
	{
		if (AxleUndefined[i])
		{
			WheelCache[i].bFront = WheelCache[i].LocalPosition.X >= MeanX;
		}
		SumAbsY += FMath::Abs(WheelCache[i].LocalPosition.Y);
	}
	if (SumAbsY / NumWheels > 1.f)
	{
		HalfTrackWidth = SumAbsY / NumWheels;
	}

	// Pares izquierda/derecha por eje (la mas a la izquierda y la mas a la derecha).
	for (int32 Axle = 0; Axle < 2; ++Axle)
	{
		const bool bFrontAxle = (Axle == 0);
		int32 Left = INDEX_NONE;
		int32 Right = INDEX_NONE;
		for (int32 i = 0; i < NumWheels; ++i)
		{
			if (WheelCache[i].bFront != bFrontAxle)
			{
				continue;
			}
			if (Left == INDEX_NONE || WheelCache[i].LocalPosition.Y < WheelCache[Left].LocalPosition.Y)
			{
				Left = i;
			}
			if (Right == INDEX_NONE || WheelCache[i].LocalPosition.Y > WheelCache[Right].LocalPosition.Y)
			{
				Right = i;
			}
		}
		if (Left != INDEX_NONE && Right != INDEX_NONE && Left != Right
			&& (WheelCache[Right].LocalPosition.Y - WheelCache[Left].LocalPosition.Y) > 10.f)
		{
			AxleLeftWheel[Axle] = Left;
			AxleRightWheel[Axle] = Right;
		}
	}

	// Si la suspension de la definicion se empujo a Chaos, el recorrido es el de la definicion.
	if (Definition && Definition->bApplySuspensionToChaos)
	{
		for (FAVDynamicsWheelCache& C : WheelCache)
		{
			const FAVAxleSuspension& S = Definition->GetAxleSuspension(C.bFront);
			C.TravelCm = FMath::Max(1.f, S.MaxRaise + S.MaxDrop);
		}
	}
}

void UAVVehicleDynamicsComponent::ApplySuspensionToChaosIfNeeded()
{
	if (!Definition || !Definition->bApplySuspensionToChaos || !Movement)
	{
		return;
	}
	if (SuspensionAppliedFor.Get() == Definition.Get())
	{
		return; // ya aplicada: SetSuspensionParams crea un constraint nuevo por llamada, no repetir.
	}
	if (!Movement->HasValidPhysicsState() || CachedWheelCount <= 0 || WheelCache.Num() != CachedWheelCount)
	{
		return; // se reintenta en el tick cuando Chaos tenga ruedas
	}

	// Con la suspension por constraints desactivada, SetSuspensionParams de 5.8 indexa ConstraintHandles vacio: no llamar.
	if (const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Vehicle.DisableConstraintSuspension")))
	{
		if (CVar->GetBool())
		{
			UE_LOG(LogAVVehicleDynamics, Warning, TEXT("%s: p.Vehicle.DisableConstraintSuspension=1; no se empuja la suspension de la definicion a Chaos."),
				*GetNameSafe(GetOwner()));
			SuspensionAppliedFor = Definition.Get();
			return;
		}
	}

	for (int32 i = 0; i < WheelCache.Num(); ++i)
	{
		const FAVAxleSuspension& S = Definition->GetAxleSuspension(WheelCache[i].bFront);
		Movement->SetSuspensionParams(S.SpringRate, S.DampingRatio, S.SpringPreload, S.MaxRaise, S.MaxDrop, i);
	}
	SuspensionAppliedFor = Definition.Get();
	UE_LOG(LogAVVehicleDynamics, Verbose, TEXT("%s: suspension de %s aplicada a Chaos (%d ruedas)."),
		*GetNameSafe(GetOwner()), *GetNameSafe(Definition), WheelCache.Num());
}

// ------------------------------------------------------------------------------------------------
// Ciclo de vida
// ------------------------------------------------------------------------------------------------

void UAVVehicleDynamicsComponent::BeginPlay()
{
	Super::BeginPlay();
	// La inicializacion la hace P03 (InitializeDynamics) despues de su Super::BeginPlay.
	// Si nadie la llama, el primer tick se auto-inicializa con el movimiento del owner.
	LastTickWorldTime = -1.0;
}

void UAVVehicleDynamicsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopAutoRight();
	OnVehicleFlipped.Clear();
	Super::EndPlay(EndPlayReason);
}

UPrimitiveComponent* UAVVehicleDynamicsComponent::GetBodyPrimitive() const
{
	return Movement ? Movement->UpdatedPrimitive.Get() : nullptr;
}

FBodyInstance* UAVVehicleDynamicsComponent::GetRootBodyInstance() const
{
	UPrimitiveComponent* Prim = GetBodyPrimitive();
	return Prim ? Prim->GetBodyInstance() : nullptr;
}

EAVDynamicsTickRole UAVVehicleDynamicsComponent::ComputeRole() const
{
	const AActor* Owner = GetOwner();
	UPrimitiveComponent* Prim = GetBodyPrimitive();
	if (!Owner || !Movement || !Prim)
	{
		return EAVDynamicsTickRole::None;
	}
	if (!Prim->IsSimulatingPhysics())
	{
		return EAVDynamicsTickRole::ProxyOnly;
	}
	if (Owner->HasAuthority())
	{
		return EAVDynamicsTickRole::Simulating;
	}
	const APawn* Pawn = Cast<APawn>(Owner);
	if (Pawn && Pawn->IsLocallyControlled())
	{
		return EAVDynamicsTickRole::Simulating; // conductor local: prediccion
	}
	return EAVDynamicsTickRole::ProxyOnly;
}

void UAVVehicleDynamicsComponent::UpdateTickInterval(EAVDynamicsTickRole Role, bool bSleeping)
{
	const UAVVehicleDynamicsSettings* Settings = UAVVehicleDynamicsSettings::Get();
	float Desired = 0.f;
	switch (Role)
	{
	case EAVDynamicsTickRole::Simulating:
		Desired = bSleeping ? Settings->SleepingTickInterval : Settings->ActiveTickInterval;
		break;
	case EAVDynamicsTickRole::ProxyOnly:
		Desired = Settings->SimulatedProxyTickInterval;
		break;
	default:
		Desired = Settings->SleepingTickInterval;
		break;
	}
	if (!FMath::IsNearlyEqual(Desired, AppliedTickInterval))
	{
		SetComponentTickInterval(Desired);
		AppliedTickInterval = Desired;
	}
}

void UAVVehicleDynamicsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Delta real (con TickInterval el delta del motor puede no acumular).
	const double Now = World->GetTimeSeconds();
	float Dt = (LastTickWorldTime >= 0.0) ? static_cast<float>(Now - LastTickWorldTime) : DeltaTime;
	LastTickWorldTime = Now;
	Dt = FMath::Clamp(Dt, 0.f, 0.5f);
	if (Dt <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}

	if (!bInitialized)
	{
		if (AActor* Owner = GetOwner())
		{
			if (UChaosWheeledVehicleMovementComponent* Found = Owner->FindComponentByClass<UChaosWheeledVehicleMovementComponent>())
			{
				InitializeDynamics(Found, nullptr);
			}
		}
		if (!bInitialized)
		{
			UpdateTickInterval(EAVDynamicsTickRole::None, true);
			return;
		}
	}

	const EAVDynamicsTickRole Role = ComputeRole();
	UPrimitiveComponent* Prim = GetBodyPrimitive();
	if (Role == EAVDynamicsTickRole::None || !Prim || !Definition)
	{
		UpdateTickInterval(EAVDynamicsTickRole::None, true);
		return;
	}

	if (Movement->GetNumWheels() != CachedWheelCount)
	{
		RebuildWheelCache();
	}
	ApplySuspensionToChaosIfNeeded();

	FBodyInstance* BI = Prim->GetBodyInstance();
	const FTransform BodyTM = (BI && BI->IsValidBodyInstance()) ? BI->GetUnrealWorldTransform() : Prim->GetComponentTransform();
	const FVector LinearVelocity = Prim->GetPhysicsLinearVelocity();
	const bool bSimulating = (Role == EAVDynamicsTickRole::Simulating);

	if (bSimulating != (LastRole == EAVDynamicsTickRole::Simulating))
	{
		// Cambio de rol (posesion/desposesion): reiniciar filtros.
		bHasLastVelocity = false;
		bWheelStatePrimed = false;
		if (!bSimulating)
		{
			StopAutoRight();
			FilteredLocalAccel = FVector::ZeroVector;
			LongitudinalLoadTransfer = 0.f;
			LateralLoadTransfer = 0.f;
			CurrentDynamicCoMShift = FVector::ZeroVector;
			UpdateCenterOfMass(0.f, true, false);
		}
	}
	LastRole = Role;

	if (!UpdateState(Dt, BodyTM, LinearVelocity, bSimulating))
	{
		UpdateTickInterval(Role, false);
		return;
	}

	if (!bSimulating)
	{
		// Proxy: solo mantener el CoM base si el cuerpo se recreo.
		if (BI && bHasAppliedCOM && !BI->COMNudge.Equals(LastAppliedCOMNudge, 0.01f))
		{
			UpdateCenterOfMass(0.f, true, false);
		}
		UpdateTickInterval(Role, false);
		return;
	}

	const bool bTipped = bUpsideDown || bOnSide;
	const bool bSleeping = !Prim->RigidBodyIsAwake() && !bTipped && !bAutoRighting && !bAutoRightRequested;
	UpdateTickInterval(Role, bSleeping);

	UpdateLoadTransfer(Dt, BodyTM, LinearVelocity);

	if (bSleeping || AVVehicleDynamicsPrivate::CVarDynamicsEnable.GetValueOnGameThread() == 0)
	{
		// Dormido: no tocar el cuerpo (cualquier fuerza lo despierta).
		bAutoRightRequested = false;
		return;
	}

	const float Mass = (Movement->Mass > 0.f) ? Movement->Mass : FMath::Max(1.f, Prim->GetMass());
	const FVector AngularVelocity = Prim->GetPhysicsAngularVelocityInRadians();
	const float SpeedKmh = LinearVelocity.Size() * AVVehicleDynamicsPrivate::CmPerSecToKmh;

	UpdateCenterOfMass(Dt, false, true);

	if (!bTipped && !bAutoRighting)
	{
		ApplyWeightTransferTorque(Prim, BodyTM, Mass);
		ApplyAntiRoll(Prim, BodyTM, Mass);
		ApplyBumps(Prim, BodyTM, Mass, Dt);
		ApplyRolloverResistance(Prim, BodyTM, Mass, AngularVelocity);
	}
	ApplyAirborneDamping(Prim, AngularVelocity);
	UpdateAutoRight(Prim, BodyTM, AngularVelocity, SpeedKmh, Dt);

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	if (AVVehicleDynamicsPrivate::CVarDynamicsDebug.GetValueOnGameThread() > 0)
	{
		DrawDebug(BodyTM);
	}
#endif
}

// ------------------------------------------------------------------------------------------------
// Estado
// ------------------------------------------------------------------------------------------------

bool UAVVehicleDynamicsComponent::UpdateState(float DeltaTime, const FTransform& BodyTM, const FVector& LinearVelocity, bool bSimulating)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	if (!Def || !Movement)
	{
		return false;
	}

	// Ruedas
	const int32 NumWheels = FMath::Min(Movement->GetNumWheels(), WheelCache.Num());
	NumWheelsOnGround = 0;
	for (int32 i = 0; i < NumWheels; ++i)
	{
		const FWheelStatus& Status = Movement->GetWheelState(i);
		FAVDynamicsWheelCache& C = WheelCache[i];
		const float Compression = Status.bIsValid ? (1.f - FMath::Clamp(Status.NormalizedSuspensionLength, 0.f, 1.f)) : 0.f;
		const bool bContact = Status.bIsValid && Status.bInContact;

		C.LastCompression = bWheelStatePrimed ? C.Compression : Compression;
		C.bLastContact = bWheelStatePrimed ? C.bContact : bContact;
		C.Compression = Compression;
		C.bContact = bContact;
		if (bContact)
		{
			++NumWheelsOnGround;
		}
	}
	bWheelStatePrimed = NumWheels > 0;

	// Orientacion
	const float UpDot = BodyTM.GetUnitAxis(EAxis::Z).Z;
	bUpsideDown = UpDot < Def->UpsideDownDotThreshold;
	bOnSide = !bUpsideDown && UpDot < Def->OnSideDotThreshold;
	const bool bTipped = bUpsideDown || bOnSide;
	TippedTime = bTipped ? TippedTime + DeltaTime : 0.f;

	// Evento de vuelco (solo servidor).
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		if (bTipped && !bFlipEventFired && TippedTime >= Def->FlipConfirmTime)
		{
			bFlipEventFired = true;
			UE_LOG(LogAVVehicleDynamics, Log, TEXT("%s: vehiculo volcado (%s)."), *GetNameSafe(Owner), bUpsideDown ? TEXT("boca abajo") : TEXT("de costado"));
			OnVehicleFlipped.Broadcast(GetOwner());
		}
		else if (UpDot >= Def->AutoRightUprightDot)
		{
			bFlipEventFired = false;
		}
	}

	// En el aire: sin ruedas un tiempo minimo y no apoyado volcado.
	NoContactTime = (NumWheelsOnGround == 0) ? NoContactTime + DeltaTime : 0.f;
	const bool bRestingTipped = bTipped && FMath::Abs(LinearVelocity.Z) < Def->AirborneRestingVerticalSpeed;
	bAirborne = (NumWheels > 0) && NoContactTime >= Def->AirborneMinTime && !bRestingTipped;

	return true;
}

void UAVVehicleDynamicsComponent::UpdateLoadTransfer(float DeltaTime, const FTransform& BodyTM, const FVector& LinearVelocity)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	const float FullScale = FMath::Max(0.1f, Def->WeightTransferFullScaleG) * AVVehicleDynamicsPrivate::DefaultGravity;

	if (bHasLastVelocity && DeltaTime > UE_KINDA_SMALL_NUMBER)
	{
		FVector LocalAccel = BodyTM.InverseTransformVectorNoScale((LinearVelocity - LastLinearVelocity) / DeltaTime);
		LocalAccel = LocalAccel.GetClampedToMaxSize(AVVehicleDynamicsPrivate::MaxAccelG * AVVehicleDynamicsPrivate::DefaultGravity);
		const float Alpha = 1.f - FMath::Exp(-Def->AccelerationFilterSpeed * DeltaTime);
		FilteredLocalAccel = FMath::Lerp(FilteredLocalAccel, LocalAccel, Alpha);
	}
	LastLinearVelocity = LinearVelocity;
	bHasLastVelocity = true;

	if (NumWheelsOnGround > 0 && !bUpsideDown && !bOnSide)
	{
		// Frenar (ax<0) -> carga adelante (+). Curva a la derecha (ay>0) -> carga a la izquierda (-).
		LongitudinalLoadTransfer = FMath::Clamp(-FilteredLocalAccel.X / FullScale, -1.f, 1.f);
		LateralLoadTransfer = FMath::Clamp(-FilteredLocalAccel.Y / FullScale, -1.f, 1.f);
	}
	else
	{
		const float Decay = FMath::Exp(-Def->AccelerationFilterSpeed * DeltaTime);
		LongitudinalLoadTransfer *= Decay;
		LateralLoadTransfer *= Decay;
	}
}

void UAVVehicleDynamicsComponent::UpdateCenterOfMass(float DeltaTime, bool bForceApply, bool bDynamic)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	FBodyInstance* BI = GetRootBodyInstance();
	if (!Def || !BI || !BI->IsValidBodyInstance())
	{
		return;
	}
	if (!bCapturedInitialCOMNudge)
	{
		InitialCOMNudge = BI->COMNudge;
		bCapturedInitialCOMNudge = true;
	}

	if (bDynamic)
	{
		// Desplazamiento hacia el lado cargado (configurable en signo por la definicion).
		const FVector TargetShift(LongitudinalLoadTransfer * Def->LongitudinalCoMShift, LateralLoadTransfer * Def->LateralCoMShift, 0.f);
		CurrentDynamicCoMShift = FMath::VInterpTo(CurrentDynamicCoMShift, TargetShift, DeltaTime, Def->CoMShiftInterpSpeed);
	}

	const FVector Desired = InitialCOMNudge + Def->BaseCenterOfMassOffset + CurrentDynamicCoMShift;
	TimeSinceCOMApply += DeltaTime;

	// Si alguien recreo el cuerpo (COMNudge distinto al aplicado) hay que reaplicar.
	const bool bBodyReset = bHasAppliedCOM && !BI->COMNudge.Equals(LastAppliedCOMNudge, 0.01f);
	const bool bChangedEnough = FVector::DistSquared(Desired, LastAppliedCOMNudge) >= FMath::Square(Def->CoMApplyThreshold);
	const bool bIntervalOk = TimeSinceCOMApply >= Def->CoMUpdateInterval;

	if (bForceApply || !bHasAppliedCOM || bBodyReset || (bIntervalOk && bChangedEnough))
	{
		// Igual que UPrimitiveComponent::SetCenterOfMass; Chaos reaplica su override/masa en OnRecalculatedMassProperties.
		BI->COMNudge = Desired;
		BI->UpdateMassProperties();
		LastAppliedCOMNudge = Desired;
		bHasAppliedCOM = true;
		TimeSinceCOMApply = 0.f;
	}
}

// ------------------------------------------------------------------------------------------------
// Fuerzas (solo donde se simula)
// ------------------------------------------------------------------------------------------------

void UAVVehicleDynamicsComponent::ApplyWeightTransferTorque(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	if (NumWheelsOnGround < 2 || Def->WeightTransferLeverArm <= 0.f)
	{
		return;
	}
	const float FullScale = FMath::Max(0.1f, Def->WeightTransferFullScaleG) * AVVehicleDynamicsPrivate::DefaultGravity;
	const float Ax = FMath::Clamp(FilteredLocalAccel.X, -1.5f * FullScale, 1.5f * FullScale);
	const float Ay = FMath::Clamp(FilteredLocalAccel.Y, -1.5f * FullScale, 1.5f * FullScale);

	const float PitchGain = Def->LongitudinalWeightTransferScale * Mass * Def->WeightTransferLeverArm;
	const float RollGain = Def->LateralWeightTransferScale * Mass * Def->WeightTransferLeverArm;

	FVector Torque = FVector::ZeroVector;
	if (PitchGain > 0.f && FMath::Abs(Ax) > AVVehicleDynamicsPrivate::MinForceAccel)
	{
		// Torque positivo sobre +Y baja la trompa: frenar (Ax<0) -> trompa abajo; acelerar -> cola abajo.
		Torque += BodyTM.GetUnitAxis(EAxis::Y) * (-Ax * PitchGain);
	}
	if (RollGain > 0.f && FMath::Abs(Ay) > AVVehicleDynamicsPrivate::MinForceAccel)
	{
		// Torque positivo sobre +X levanta el lado derecho: curva a la derecha (Ay>0) -> carroceria hacia afuera.
		Torque += BodyTM.GetUnitAxis(EAxis::X) * (Ay * RollGain);
	}
	if (!Torque.IsNearlyZero())
	{
		Prim->AddTorqueInRadians(Torque, NAME_None, false);
	}
}

void UAVVehicleDynamicsComponent::ApplyAntiRoll(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	const float Weight = Mass * AVVehicleDynamicsPrivate::DefaultGravity;
	const FVector Up = BodyTM.GetUnitAxis(EAxis::Z);

	for (int32 Axle = 0; Axle < 2; ++Axle)
	{
		const int32 L = AxleLeftWheel[Axle];
		const int32 R = AxleRightWheel[Axle];
		if (!WheelCache.IsValidIndex(L) || !WheelCache.IsValidIndex(R))
		{
			continue;
		}
		const FAVDynamicsWheelCache& WL = WheelCache[L];
		const FAVDynamicsWheelCache& WR = WheelCache[R];
		// Una barra real solo transmite fuerza con ambas ruedas apoyadas.
		if (!WL.bContact || !WR.bContact)
		{
			continue;
		}
		const float K = Def->GetAxleSuspension(Axle == 0).AntiRollStiffness;
		const float Diff = WL.Compression - WR.Compression;
		if (K <= 0.f || FMath::Abs(Diff) < AVVehicleDynamicsPrivate::MinAntiRollDiff)
		{
			continue;
		}
		// Lado mas comprimido empuja la carroceria hacia arriba, el otro hacia abajo (par puro).
		const float Force = K * Diff * Weight * 0.5f;
		Prim->AddForceAtLocation(Up * Force, BodyTM.TransformPositionNoScale(WL.LocalPosition), NAME_None);
		Prim->AddForceAtLocation(Up * -Force, BodyTM.TransformPositionNoScale(WR.LocalPosition), NAME_None);
	}
}

void UAVVehicleDynamicsComponent::ApplyBumps(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass, float DeltaTime)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	const bool bEnabled = Def->BumpImpulseScale > 0.f && Def->MaxBumpImpulse > 0.f && DeltaTime > UE_KINDA_SMALL_NUMBER;
	const float MassPerWheel = Mass / FMath::Max(1, WheelCache.Num());
	const FVector Up = BodyTM.GetUnitAxis(EAxis::Z);

	for (FAVDynamicsWheelCache& C : WheelCache)
	{
		C.BumpCooldownLeft = FMath::Max(0.f, C.BumpCooldownLeft - DeltaTime);
		// Solo rodando (no al aterrizar: eso ya lo resuelve la suspension).
		if (!bEnabled || !C.bContact || !C.bLastContact || C.BumpCooldownLeft > 0.f)
		{
			continue;
		}
		const float Rate = (C.Compression - C.LastCompression) / DeltaTime;
		const float Excess = Rate - Def->BumpCompressionRateThreshold;
		if (Excess <= 0.f)
		{
			continue;
		}
		const float CompressionSpeedCm = Excess * C.TravelCm;
		const float Impulse = FMath::Min(Def->BumpImpulseScale * MassPerWheel * CompressionSpeedCm, Def->MaxBumpImpulse);
		Prim->AddImpulseAtLocation(Up * Impulse, BodyTM.TransformPositionNoScale(C.LocalPosition), NAME_None);
		C.BumpCooldownLeft = Def->BumpCooldown;
	}
}

void UAVVehicleDynamicsComponent::ApplyRolloverResistance(UPrimitiveComponent* Prim, const FTransform& BodyTM, float Mass, const FVector& AngularVelocity)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	if (NumWheelsOnGround <= 0 || bAirborne || Def->RolloverResistance <= 0.f)
	{
		return;
	}

	const FVector Fwd = BodyTM.GetUnitAxis(EAxis::X);
	const FVector Right = BodyTM.GetUnitAxis(EAxis::Y);
	const float RollRad = FMath::Asin(FMath::Clamp(Right.Z, -1.f, 1.f)); // >0: lado derecho arriba
	const float AbsRollDeg = FMath::RadiansToDegrees(FMath::Abs(RollRad));
	if (AbsRollDeg < 1.f)
	{
		return;
	}

	float Factor = 0.f;
	if (AbsRollDeg <= Def->RolloverAngleDeg)
	{
		Factor = AbsRollDeg / Def->RolloverAngleDeg;
	}
	else
	{
		// Pasado el angulo de vuelco la resistencia se desvanece: el auto vuelca de forma natural.
		Factor = 1.f - FMath::Clamp((AbsRollDeg - Def->RolloverAngleDeg) / FMath::Max(1.f, Def->RolloverFadeDeg), 0.f, 1.f);
	}
	if (Factor <= 0.f)
	{
		return;
	}

	UWorld* World = GetWorld();
	const float Gravity = World ? FMath::Abs(World->GetGravityZ()) : AVVehicleDynamicsPrivate::DefaultGravity;
	const float Sign = FMath::Sign(RollRad);

	// Momento restaurador ~ fraccion del momento del peso sobre media trocha.
	const float TorqueMag = Def->RolloverResistance * Mass * Gravity * HalfTrackWidth * Factor;
	Prim->AddTorqueInRadians(Fwd * (-Sign * TorqueMag), NAME_None, false);

	// Amortiguar solo si sigue rolando hacia el vuelco.
	const float RollRate = FVector::DotProduct(AngularVelocity, Fwd);
	if (Def->RolloverDamping > 0.f && RollRate * Sign > 0.f)
	{
		const float DampAccel = RollRate * Def->RolloverDamping * Def->RolloverResistance * Factor;
		Prim->AddTorqueInRadians(Fwd * -DampAccel, NAME_None, true);
	}
}

void UAVVehicleDynamicsComponent::ApplyAirborneDamping(UPrimitiveComponent* Prim, const FVector& AngularVelocity)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	if (!bAirborne || bAutoRighting || Def->AirborneAngularDamping <= 0.f || AngularVelocity.IsNearlyZero(0.05f))
	{
		return;
	}
	// Aceleracion angular (independiente de la masa); el control aereo de P03 se suma aparte.
	Prim->AddTorqueInRadians(-AngularVelocity * Def->AirborneAngularDamping, NAME_None, true);
}

// ------------------------------------------------------------------------------------------------
// Auto-enderezado
// ------------------------------------------------------------------------------------------------

bool UAVVehicleDynamicsComponent::CanStartAutoRight(float SpeedKmh) const
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	return Def && !bAutoRighting && (bUpsideDown || bOnSide)
		&& SpeedKmh <= Def->AutoRightMaxSpeedKmh
		&& AutoRightCooldownLeft <= 0.f;
}

void UAVVehicleDynamicsComponent::StartAutoRight(UPrimitiveComponent* Prim)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	bAutoRighting = true;
	AutoRightElapsed = 0.f;
	Prim->WakeRigidBody();
	if (Def->AutoRightLiftSpeed > 0.f)
	{
		// Despegar el techo/costado del piso (cambio de velocidad, independiente de la masa).
		Prim->AddImpulse(FVector::UpVector * Def->AutoRightLiftSpeed, NAME_None, true);
	}
	UE_LOG(LogAVVehicleDynamics, Verbose, TEXT("%s: inicia auto-enderezado."), *GetNameSafe(GetOwner()));
}

void UAVVehicleDynamicsComponent::StopAutoRight()
{
	if (bAutoRighting)
	{
		const UAVVehicleDynamicsDefinition* Def = GetDynamicsDefinition();
		AutoRightCooldownLeft = Def->AutoRightCooldown;
	}
	bAutoRighting = false;
	AutoRightElapsed = 0.f;
}

void UAVVehicleDynamicsComponent::UpdateAutoRight(UPrimitiveComponent* Prim, const FTransform& BodyTM, const FVector& AngularVelocity, float SpeedKmh, float DeltaTime)
{
	const UAVVehicleDynamicsDefinition* Def = Definition.Get();
	AutoRightCooldownLeft = FMath::Max(0.f, AutoRightCooldownLeft - DeltaTime);

	if (!bAutoRighting)
	{
		bool bTrigger = false;
		if (bAutoRightRequested)
		{
			bAutoRightRequested = false;
			bTrigger = CanStartAutoRight(SpeedKmh);
		}
		else if (bAutoRightEnabled && TippedTime >= Def->AutoRightDelay)
		{
			bTrigger = CanStartAutoRight(SpeedKmh);
		}
		if (!bTrigger)
		{
			return;
		}
		StartAutoRight(Prim);
	}

	AutoRightElapsed += DeltaTime;
	const FVector Up = BodyTM.GetUnitAxis(EAxis::Z);
	if (Up.Z >= Def->AutoRightUprightDot || AutoRightElapsed >= Def->AutoRightMaxDuration)
	{
		StopAutoRight();
		return;
	}

	// Eje que lleva Up hacia +Z. Boca abajo exacto: rolar sobre el eje longitudinal.
	FVector Axis = FVector::CrossProduct(Up, FVector::UpVector);
	const float SinAngle = Axis.Size();
	Axis = (SinAngle > 1.e-3f) ? Axis / SinAngle : BodyTM.GetUnitAxis(EAxis::X);

	const float Angle = FMath::Acos(FMath::Clamp(Up.Z, -1.f, 1.f));
	const float Strength = Def->AutoRightTorque * FMath::Clamp(Angle / UE_HALF_PI, 0.25f, 1.f);
	const FVector AngularAccel = Axis * Strength - AngularVelocity * Def->AutoRightDamping;
	Prim->AddTorqueInRadians(AngularAccel, NAME_None, true);
}

void UAVVehicleDynamicsComponent::RequestAutoRight()
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}
	bAutoRightRequested = true; // se procesa en el proximo tick (respeta velocidad y cooldown)
	if (UPrimitiveComponent* Prim = GetBodyPrimitive())
	{
		// Si el tick esta en intervalo de dormido, que el proximo tick ya cuente.
		Prim->WakeRigidBody();
	}
}

void UAVVehicleDynamicsComponent::SetAutoRightEnabled(bool bEnabled)
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	if (Owner->HasAuthority())
	{
		bAutoRightEnabled = bEnabled;
		if (!bEnabled)
		{
			StopAutoRight();
		}
		return;
	}

	// Cliente: prediccion local + pedido al servidor (solo el conductor tiene conexion duenia).
	const APawn* Pawn = Cast<APawn>(Owner);
	if (Pawn && Pawn->IsLocallyControlled() && UAVVehicleDynamicsSettings::Get()->bAllowClientAutoRightToggle)
	{
		bAutoRightEnabled = bEnabled;
		ServerSetAutoRightEnabled(bEnabled);
	}
}

bool UAVVehicleDynamicsComponent::ServerSetAutoRightEnabled_Validate(bool bEnabled)
{
	return true; // bool: no hay valores absurdos; el permiso se chequea en la implementacion
}

void UAVVehicleDynamicsComponent::ServerSetAutoRightEnabled_Implementation(bool bEnabled)
{
	if (!UAVVehicleDynamicsSettings::Get()->bAllowClientAutoRightToggle)
	{
		return; // el valor replicado corrige la prediccion del cliente
	}
	SetAutoRightEnabled(bEnabled);
}

bool UAVVehicleDynamicsComponent::ServerRequestAutoRight_Validate()
{
	return true;
}

void UAVVehicleDynamicsComponent::ServerRequestAutoRight_Implementation()
{
	// Cooldown y velocidad maxima de la definicion limitan el abuso.
	if (UAVVehicleDynamicsSettings::Get()->bAllowClientAutoRightRequest)
	{
		RequestAutoRight();
	}
}

// ------------------------------------------------------------------------------------------------
// Consultas
// ------------------------------------------------------------------------------------------------

FVector UAVVehicleDynamicsComponent::GetCurrentCenterOfMassOffset() const
{
	const UAVVehicleDynamicsDefinition* Def = GetDynamicsDefinition();
	return Def->BaseCenterOfMassOffset + CurrentDynamicCoMShift;
}

float UAVVehicleDynamicsComponent::GetLongitudinalLoadTransfer() const
{
	return LongitudinalLoadTransfer;
}

float UAVVehicleDynamicsComponent::GetLateralLoadTransfer() const
{
	return LateralLoadTransfer;
}

int32 UAVVehicleDynamicsComponent::GetNumWheelsOnGround() const
{
	return NumWheelsOnGround;
}

bool UAVVehicleDynamicsComponent::IsAirborne() const
{
	return bAirborne;
}

bool UAVVehicleDynamicsComponent::IsUpsideDown() const
{
	return bUpsideDown;
}

bool UAVVehicleDynamicsComponent::IsOnSide() const
{
	return bOnSide;
}

float UAVVehicleDynamicsComponent::GetUpsideDownTime() const
{
	return TippedTime;
}

// ------------------------------------------------------------------------------------------------
// Debug
// ------------------------------------------------------------------------------------------------

void UAVVehicleDynamicsComponent::DrawDebug(const FTransform& BodyTM) const
{
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	UWorld* World = GetWorld();
	FBodyInstance* BI = GetRootBodyInstance();
	if (!World || !BI || !BI->IsValidBodyInstance())
	{
		return;
	}

	const FVector COM = BI->GetCOMPosition();
	const FColor StateColor = bAutoRighting ? FColor::Cyan : (bUpsideDown ? FColor::Red : (bOnSide ? FColor::Orange : (bAirborne ? FColor::Yellow : FColor::Green)));
	DrawDebugSphere(World, COM, 12.f, 8, StateColor, false, -1.f, 0, 1.5f);
	DrawDebugDirectionalArrow(World, COM, COM + BodyTM.GetUnitAxis(EAxis::Z) * 120.f, 20.f, StateColor, false, -1.f, 0, 1.5f);

	// Transferencia de carga (adelante/derecha en ejes del cuerpo).
	const FVector LoadDir = BodyTM.GetUnitAxis(EAxis::X) * LongitudinalLoadTransfer + BodyTM.GetUnitAxis(EAxis::Y) * LateralLoadTransfer;
	DrawDebugLine(World, COM, COM + LoadDir * 150.f, FColor::Magenta, false, -1.f, 0, 3.f);

	for (const FAVDynamicsWheelCache& C : WheelCache)
	{
		const FVector P = BodyTM.TransformPositionNoScale(C.LocalPosition);
		const FColor WheelColor = C.bContact ? FColor::Green : FColor::Red;
		DrawDebugLine(World, P, P + BodyTM.GetUnitAxis(EAxis::Z) * (C.Compression * 60.f + 5.f), WheelColor, false, -1.f, 0, 2.f);
	}
#endif
}
