// American Vice - modulo AVDamage: danio de vehiculos (P08) y objetos rompibles (P09).
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVDamage : ModuleRules
{
	public AVDamage(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AVCore",
			"PhysicsCore",
			"Chaos",
			"ChaosCore",
			"ChaosSolverEngine",
			"GeometryCollectionEngine",
			"FieldSystemEngine",
			"Niagara",
			"NetCore",
			"DeveloperSettings"
		});

		SetupModulePhysicsSupport(Target);
	}
}
