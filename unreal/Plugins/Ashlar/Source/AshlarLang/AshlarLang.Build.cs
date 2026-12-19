using UnrealBuildTool;

// Home of the OpenUI Lang core (parser, evaluator, element tree). The core is portable
// standard C++ shared with non-Unreal builds, so it compiles like a third-party library:
// no PCH, C++20, no exceptions or RTTI, and without Unreal's stricter shadowing checks.
public class AshlarLang : ModuleRules
{
	public AshlarLang(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		CppStandard = CppStandardVersion.Cpp20;
		bUseRTTI = false;
		bEnableExceptions = false;
		bUseUnity = false;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Off;

		PublicDependencyModuleNames.Add("Core");
	}
}
