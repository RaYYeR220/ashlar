using UnrealBuildTool;

public class AshlarEditor : ModuleRules
{
	public AshlarEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
			"SlateCore",
			"Slate",
			"InputCore",
			"Json",
			"UnrealEd",
			"LevelEditor",
			"ToolMenus",
			"AssetRegistry",
			"WorkspaceMenuStructure",
			"ImageWrapper",
			"AshlarLang",
			"AshlarRuntime",
			"AshlarRenderer",
			"AshlarChat",
			"AshlarScene",
		});
	}
}
