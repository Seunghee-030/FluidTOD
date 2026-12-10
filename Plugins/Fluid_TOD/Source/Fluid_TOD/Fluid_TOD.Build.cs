// Copyright 2026 Seunghee Lee. All Rights Reserved.

using UnrealBuildTool;

public class Fluid_TOD : ModuleRules
{
	public Fluid_TOD(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Public headers only include Core/CoreUObject/Engine types
		// (level sequence types are forward-declared).
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"LevelSequence",
				"MovieScene"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"Slate",
					"SlateCore",
					"AssetTools",
					"AssetRegistry",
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
