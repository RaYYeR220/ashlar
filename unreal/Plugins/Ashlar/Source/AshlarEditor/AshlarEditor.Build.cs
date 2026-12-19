using UnrealBuildTool;

public class AshlarEditor : ModuleRules
{
	public AshlarEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"SlateCore",
			"Slate",
			"UnrealEd",
			"WorkspaceMenuStructure",
			"AshlarRuntime",
		});
	}
}
