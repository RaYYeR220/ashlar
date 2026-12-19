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
		});

		// Inter, JetBrains Mono and the Lucide icon font are loaded from disk at runtime; stage them with the build.
		RuntimeDependencies.Add("$(PluginDir)/Resources/Fonts/*.ttf");
		RuntimeDependencies.Add("$(PluginDir)/Resources/Fonts/*.txt");
		RuntimeDependencies.Add("$(PluginDir)/Resources/Fonts/*.json");
	}
}
