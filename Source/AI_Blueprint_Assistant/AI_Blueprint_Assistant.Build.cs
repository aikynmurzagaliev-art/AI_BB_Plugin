using UnrealBuildTool;

public class AI_Blueprint_Assistant : ModuleRules
{
	public AI_Blueprint_Assistant(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings"
		});

		// Editor-only modules: Blueprint graph editing lives here.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"UnrealEd",
			"BlueprintGraph",
			"KismetCompiler",
			"Kismet",
			"ToolMenus",
			"AssetTools",
			"AssetRegistry",
			"Json",
			"HTTP"
		});
	}
}
