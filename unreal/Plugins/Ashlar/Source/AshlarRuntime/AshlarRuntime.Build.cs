using UnrealBuildTool;

public class AshlarRuntime : ModuleRules
{
	public AshlarRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"SlateCore",
			"Slate",
			"InputCore",
			"HTTP",
			"Json",
			"DeveloperSettings",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"ImageWrapper",
			"Projects",
			"RenderCore",
			"AshlarLang",
		});
	}
}
