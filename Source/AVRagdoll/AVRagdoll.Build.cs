// American Vice - modulo AVRagdoll: ragdoll activo (P05), reacciones (P06), recuperacion (P07).
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVRagdoll : ModuleRules
{
	public AVRagdoll(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AVCore",
			"AVDamage",
			"PhysicsCore",
			"Chaos",
			"AnimGraphRuntime",
			"AnimationCore",
			"PhysicsControl",
			"NetCore",
			"DeveloperSettings"
		});

		SetupModulePhysicsSupport(Target);
	}
}
