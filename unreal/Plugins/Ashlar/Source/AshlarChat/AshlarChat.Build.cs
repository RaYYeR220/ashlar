using UnrealBuildTool;

// Conversations with a model around the renderer: the turn loop (OpenUI Gateway, any
// OpenAI-compatible endpoint, or recorded replays), the system prompt built from the library
// and its tools, tool sets the model and the generated programs call (Monid), and the chat
// panel that shows each answer as a live SAshlarSurface.
public class AshlarChat : ModuleRules
{
	public AshlarChat(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"SlateCore",
			"Slate",
			"InputCore",
			"Json",
			"UMG",
			"AshlarLang",
			"AshlarRuntime",
			"AshlarRenderer",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"Projects",
		});

		// Official prompt options of the standard libraries.
		RuntimeDependencies.Add("$(PluginDir)/Resources/Libraries/*.json");
	}
}
