// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class AmericanViceTarget : TargetRules
{
	public AmericanViceTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("AmericanVice");

		// Modulos de American Vice (ver Docs/Architecture.md). Orden: AVCore <- AVDamage <- AVRagdoll / AVVehicles <- AVAnimation <- AVTesting
		ExtraModuleNames.AddRange(new string[] { "AVCore", "AVDamage", "AVRagdoll", "AVVehicles", "AVAnimation" });

		// AVTesting (bot, servidor de comandos, pruebas) nunca entra en Shipping/Test.
		if (Configuration != UnrealTargetConfiguration.Shipping && Configuration != UnrealTargetConfiguration.Test)
		{
			ExtraModuleNames.Add("AVTesting");
		}
	}
}
