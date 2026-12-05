// American Vice - modulo AVVehicles: neumaticos (P01), dinamica (P02), definicion/asistencias/pawn base (P03), red (P04).
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVVehicles : ModuleRules
{
	public AVVehicles(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AVCore",
			"AVDamage",
			"ChaosVehicles",
			"ChaosVehiclesCore",
			"ChaosVehiclesEngine",
			"PhysicsCore",
			"Chaos",
			"InputCore",
			"EnhancedInput",
			"Niagara",
			"NetCore",
			"DeveloperSettings"
		});

		SetupModulePhysicsSupport(Target);
	}
}
