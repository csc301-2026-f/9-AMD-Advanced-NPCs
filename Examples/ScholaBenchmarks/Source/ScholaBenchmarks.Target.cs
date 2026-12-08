// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
using UnrealBuildTool;

public class ScholaBenchmarksTarget : TargetRules
{
	public ScholaBenchmarksTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		// Module keeps its upstream name so Blueprint references to /Script/ScholaExamples resolve.
		ExtraModuleNames.Add("ScholaExamples");
		ProjectDefinitions.Add("UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING=1");
	}
}
