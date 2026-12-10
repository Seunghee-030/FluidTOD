// Copyright 2026 Seunghee Lee. All Rights Reserved.

using UnrealBuildTool;

public class Fluid_TOD : ModuleRules
{
	public Fluid_TOD(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"LevelSequence",
				"MovieScene"
				// ... add other public dependencies that you statically link with here ...
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
        			"InputCore",
				"LevelSequence", 
				"MovieScene"
				// ... add private dependencies that you statically link with here ...	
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
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
