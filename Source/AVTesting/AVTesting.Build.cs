// American Vice - modulo AVTesting: jugador bot (P17), servidor de comandos + cheats (P18),
// pruebas automaticas (P19). Modulo de tipo DeveloperTool en el .uproject: NO se compila en Shipping/Test.
// Propiedad: arquitecto. Los implementadores NO modifican este archivo.

using UnrealBuildTool;

public class AVTesting : ModuleRules
{
	public AVTesting(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Doble proteccion: el modulo es DeveloperTool, y ademas el codigo de red/servidor se envuelve en AV_WITH_DEV_TOOLS.
		bool bWithDevTools = Target.Configuration != UnrealTargetConfiguration.Shipping;
		PublicDefinitions.Add("AV_WITH_DEV_TOOLS=" + (bWithDevTools ? "1" : "0"));

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AVCore",
			"AVDamage",
			"AVRagdoll",
			"AVVehicles",
			"AVAnimation",
			"InputCore",
			"EnhancedInput",
			"Json",
			"JsonUtilities",
			"FunctionalTesting",
			"NetCore",
			"DeveloperSettings"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"HTTP",
			"HTTPServer",
			"Sockets",
			"Networking",
			"ImageWrapper",
			"RenderCore",
			"RHI",
			"Slate",
			"SlateCore",
			"EngineSettings",
			"ChaosVehicles",
			"PhysicsCore"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "LevelEditor" });
		}
	}
}
