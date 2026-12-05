// American Vice - modulo AVAnimation: personaje y locomocion/Motion Matching (P10), capas/IK (P11),
// traversal (P12), entrar/salir de vehiculos (P13) y struct de catalogo de animaciones (P15).
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVAnimation : ModuleRules
{
	public AVAnimation(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AVCore",
			"AVDamage",
			"AVRagdoll",
			"AVVehicles",
			"AnimGraphRuntime",
			"AnimationCore",
			"PoseSearch",
			"MotionWarping",
			"AnimationWarpingRuntime",
			"AnimationLocomotionLibraryRuntime",
			"Chooser",
			"BlendStack",
			"ControlRig",
			"RigVM",
			"PhysicsCore",
			"InputCore",
			"EnhancedInput",
			"NetCore",
			"GameplayTags",
			"DeveloperSettings"
		});
	}
}
