using UnrealBuildTool;

public class AshlarDemo : ModuleRules
{
	public AshlarDemo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"SlateCore",
			"Slate",
			"AshlarRuntime",
			"AshlarRenderer",
			"AshlarChat",
			"AshlarScene",
			"AshlarLang",
			"UMG",
			"CinematicCamera",
			"ProceduralMeshComponent",
			"RHI",
			"RenderCore",
			"Json",
		});

		// Read from disk at runtime (the chat's recorded answers, the gallery's kitchen-sink programs);
		// staged next to the packaged game as loose files.
		RuntimeDependencies.Add("$(ProjectDir)/Replays/*.json");
		// Files recorded runs made (the generated lantern), when present: not in the repository.
		RuntimeDependencies.Add("$(ProjectDir)/Replays/assets/*.glb");
		RuntimeDependencies.Add("$(ProjectDir)/Programs/*.oui");
	}
}
