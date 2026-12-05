// American Vice - modulo AVCore: contratos y tipos compartidos por todos los sistemas.
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVCore : ModuleRules
{
	public AVCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
			"NetCore",
			"PhysicsCore",
			"InputCore",
			"EnhancedInput",
			"GameplayTags"
		});
	}
}
