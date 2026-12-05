// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class AmericanVice : ModuleRules
{
	public AmericanVice(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.AddRange(new string[] {
			"AmericanVice",
			"AmericanVice/Variant_Platforming",
			"AmericanVice/Variant_Platforming/Animation",
			"AmericanVice/Variant_Combat",
			"AmericanVice/Variant_Combat/AI",
			"AmericanVice/Variant_Combat/Animation",
			"AmericanVice/Variant_Combat/Gameplay",
			"AmericanVice/Variant_Combat/Interfaces",
			"AmericanVice/Variant_Combat/UI",
			"AmericanVice/Variant_SideScrolling",
			"AmericanVice/Variant_SideScrolling/AI",
			"AmericanVice/Variant_SideScrolling/Gameplay",
			"AmericanVice/Variant_SideScrolling/Interfaces",
			"AmericanVice/Variant_SideScrolling/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
