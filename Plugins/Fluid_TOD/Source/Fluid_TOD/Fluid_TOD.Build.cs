// Copyright 2026 Seunghee Lee. All Rights Reserved.

using UnrealBuildTool;

public class Fluid_TOD : ModuleRules
{
	public Fluid_TOD(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Public headers only include Core/CoreUObject/Engine types
		// (level sequence types are forward-declared), plus the HUD settings
		// (UDeveloperSettings with an FKey).
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
				"InputCore"
			}
		);

		// All runtime modules: the in-game HUD is plain Slate and lists presets
		// through the Asset Registry, so it works in packaged games too.
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"LevelSequence",
				"MovieScene",
				"Slate",
				"SlateCore",
				"AssetRegistry"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"AssetTools",
					"ContentBrowser",
					"ToolMenus",
					"UMG",
					"UMGEditor",
					"Blutility"
				}
			);
		}
	}
}
