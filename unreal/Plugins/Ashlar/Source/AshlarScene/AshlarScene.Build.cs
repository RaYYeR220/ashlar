using UnrealBuildTool;

// Unreal-native components for generated UI: a 3D model preview (GLB/glTF loaded at runtime
// with cgltf into a procedural mesh, rendered by a scene capture in its own preview world),
// placing a model in the level, and the library profile that adds them to openui-chat.
public class AshlarScene : ModuleRules
{
	public AshlarScene(ReadOnlyTargetRules Target) : base(Target)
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
			"ProceduralMeshComponent",
			"AshlarLang",
			"AshlarRuntime",
			"AshlarRenderer",
			"AshlarChat",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"HTTP",
			"ImageWrapper",
			"Json",
			"Projects",
			"RenderCore",
		});

		// The test and sample model.
		RuntimeDependencies.Add("$(PluginDir)/Resources/Models/*.glb");
	}
}
