// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class SGAProjectMain : ModuleRules
{
	public SGAProjectMain(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG", "NavigationSystem", "AIModule", "AnimGraphRuntime", "AnimationLocomotionLibraryRuntime", "GameplayTasks", "Niagara", "SlateCore", "MotionWarping", "GeometryCollectionEngine", "ChaosSolverEngine" });

        PrivateDependencyModuleNames.AddRange(new string[] { "Landscape", "MoviePlayer", "Slate" });
        PrivateDependencyModuleNames.Add("AnimationCore"); // Same-frame left-hand two-bone IK.
        PrivateDependencyModuleNames.AddRange(new[] { "ControlRig", "RigVM" });

    

    }
}
