// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class AmericanViceEditorTarget : TargetRules
{
	public AmericanViceEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("AmericanVice");

		// Modulos de American Vice (ver Docs/Architecture.md).
		ExtraModuleNames.AddRange(new string[] { "AVCore", "AVDamage", "AVRagdoll", "AVVehicles", "AVAnimation", "AVTesting" });
	}
}
