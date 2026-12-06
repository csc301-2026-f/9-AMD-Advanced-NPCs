// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
using UnrealBuildTool;

public class ScholaBenchmarksEditorTarget : TargetRules
{
	public ScholaBenchmarksEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		// Module keeps its upstream name so Blueprint references to /Script/ScholaExamples resolve.
		ExtraModuleNames.Add("ScholaExamples");

	}
}
