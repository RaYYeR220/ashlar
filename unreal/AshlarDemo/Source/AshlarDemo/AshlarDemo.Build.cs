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
	}
}
