using UnrealBuildTool;

// The OpenUI renderer: maps the language core's keyed render tree (AshlarLang) onto the Slate
// primitives (AshlarRuntime). It is its own module so the primitives stay free of the core and
// the core stays free of Slate: AshlarRuntime is plain widgets, AshlarLang is the language, and
// this module is the only place that knows both (component registry, reconciler, surface
// widget, UMG widget and the in-world panel actor).
public class AshlarRenderer : ModuleRules
{
	public AshlarRenderer(ReadOnlyTargetRules Target) : base(Target)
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
			"UMG",
			"AshlarLang",
			"AshlarRuntime",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"Json",
			"Projects",
		});

		// The two standard component libraries (copies of spec/libraries, checked by a test).
		RuntimeDependencies.Add("$(PluginDir)/Resources/Libraries/*.json");
	}
}
