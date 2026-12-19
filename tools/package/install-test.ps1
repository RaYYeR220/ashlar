<#
.SYNOPSIS
  Installs the packaged plugin into brand-new projects and runs its tests there.
.DESCRIPTION
  The check a user (or a judge) can repeat: nothing from the repository is used except the zip.

  1. C++ project: writes a minimal project (one runtime module, game and editor targets, and an
     automation test that streams a program through the plugin's public C++ API, as in the README),
     unzips Ashlar-UE5.8-Win64.zip into its Plugins/, enables Ashlar, builds the editor target
     and runs `Automation RunTests Ashlar` headless.
  2. Blueprint-only project (unless -SkipBlueprint): the same zip in a project with no code, not
     built; the editor loads the prebuilt binaries and runs the same tests.

  Model keys (THESYS_API_KEY, VENICE_API_KEY, MONID_API_KEY, OPENAI_API_KEY) are removed from the
  test processes' environment, so everything runs offline on recorded data.
  Writes results/install-test.json.
.EXAMPLE
  ./install-test.ps1
  ./install-test.ps1 -Zip D:\dist\Ashlar-UE5.8-Win64.zip -WorkDir D:\install-test
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[string]$Zip = 'C:\dev\ashlar-dist\Ashlar-UE5.8-Win64.zip',
	[string]$WorkDir = 'C:\dev\ashlar-dist\install-test',
	[string]$Filter = 'Ashlar',
	[int]$TimeoutSeconds = 2400,
	[switch]$SkipBlueprint
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$resultsFile = Join-Path $repo 'results\install-test.json'
$buildBat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
$editorCmd = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if (-not (Test-Path $editorCmd)) { throw "Unreal Engine not found at $EngineRoot (set UE_ROOT)" }
if (-not (Test-Path $Zip)) { throw "No plugin zip at $Zip (run package-plugin.ps1)" }
$version = Get-Content -Raw (Join-Path $EngineRoot 'Engine\Build\Build.version') | ConvertFrom-Json
$engine = "$($version.MajorVersion).$($version.MinorVersion).$($version.PatchVersion)"
$zipHash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLower()

function Write-Utf8([string]$Path, [string]$Text) {
	New-Item -ItemType Directory -Force (Split-Path $Path -Parent) | Out-Null
	[IO.File]::WriteAllText($Path, $Text, (New-Object Text.UTF8Encoding $false))
}

function New-Project([string]$Dir, [string]$Name, [bool]$WithCode) {
	if (Test-Path $Dir) { Remove-Item -Recurse -Force $Dir }
	New-Item -ItemType Directory -Force $Dir | Out-Null
	$modules = if ($WithCode) { "`n`t`"Modules`": [ { `"Name`": `"$Name`", `"Type`": `"Runtime`", `"LoadingPhase`": `"Default`" } ]," } else { '' }
	Write-Utf8 (Join-Path $Dir "$Name.uproject") @"
{
	"FileVersion": 3,
	"EngineAssociation": "$($version.MajorVersion).$($version.MinorVersion)",
	"Description": "Install test for the Ashlar plugin",$modules
	"Plugins": [ { "Name": "Ashlar", "Enabled": true } ]
}
"@
	if (-not $WithCode) { return }

	foreach ($kind in @('Game', 'Editor')) {
		$target = if ($kind -eq 'Game') { $Name } else { "${Name}Editor" }
		Write-Utf8 (Join-Path $Dir "Source\$target.Target.cs") @"
using UnrealBuildTool;

public class ${target}Target : TargetRules
{
	public ${target}Target(TargetInfo Target) : base(Target)
	{
		Type = TargetType.$kind;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("$Name");
	}
}
"@
	}
	Write-Utf8 (Join-Path $Dir "Source\$Name\$Name.Build.cs") @"
using UnrealBuildTool;

public class $Name : ModuleRules
{
	public $Name(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SlateCore", "Slate", "AshlarRenderer" });
	}
}
"@
	Write-Utf8 (Join-Path $Dir "Source\$Name\$Name.cpp") @"
#include "Modules/ModuleManager.h"
#include "Misc/AutomationTest.h"
#include "SAshlarSurface.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, $Name, "$Name");

#if WITH_DEV_AUTOMATION_TESTS

// The README's C++ example from a project that only has the plugin: stream a program into a
// surface a few characters at a time, end the stream, check the widgets and that nothing failed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(F${Name}Example, "$Name.ReadmeExample",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool F${Name}Example::RunTest(const FString&)
{
	const TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).Library(EAshlarLibrary::Chat).RevealSeconds(0.f);
	const FString Program =
		TEXT("root = Card([header, chart])\n")
		TEXT("header = CardHeader(\"Installed\", \"Ashlar in a fresh project\")\n")
		TEXT("chart = BarChart([\"Mon\", \"Tue\", \"Wed\"], [Series(\"Builds\", [3, 5, 4])])\n");
	int32 Created = 0;
	for (int32 Index = 0; Index < Program.Len(); Index += 6)
	{
		Surface->AppendChunk(Program.Mid(Index, 6));
		Surface->Flush();
		Created += Surface->GetLastStats().Created;
	}
	Surface->EndStream();
	Surface->Flush();
	TestFalse(TEXT("stream ended"), Surface->IsStreaming());
	TestEqual(TEXT("errors"), Surface->GetErrors().Num(), 0);
	TestTrue(TEXT("widgets created"), Created >= 3);
	return true;
}

#endif
"@
}

function Invoke-Tests([string]$Project, [string]$Label) {
	$dir = Split-Path $Project -Parent
	$report = Join-Path $dir 'Saved\TestReport'
	$log = Join-Path $WorkDir "$Label-tests.log"
	if (Test-Path $report) { Remove-Item -Recurse -Force $report }
	$cmdArgs = @("`"$Project`"", '-nullrhi', '-unattended', '-nopause', '-nosplash', '-NoSound',
		"-ExecCmds=`"Automation RunTests $Filter;Quit`"", "-ReportExportPath=`"$report`"", "-abslog=`"$log`"")
	$watch = [Diagnostics.Stopwatch]::StartNew()
	$proc = Start-Process -FilePath $editorCmd -ArgumentList $cmdArgs -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $WorkDir "$Label-stdout.txt")
	if (-not $proc.WaitForExit($TimeoutSeconds * 1000)) {
		Stop-Process -Id $proc.Id -Force
		throw "$Label tests timed out after $TimeoutSeconds s"
	}
	$index = Join-Path $report 'index.json'
	if (-not (Test-Path $index)) { throw "${Label}: no automation report at $index (exit code $($proc.ExitCode), log $log)" }
	$data = Get-Content -Raw -Encoding UTF8 $index | ConvertFrom-Json
	$tests = @($data.tests | ForEach-Object {
		$entry = [ordered]@{ name = $_.fullTestPath; state = $_.state }
		$errors = @($_.entries | Where-Object { $_.event.type -eq 'Error' } | ForEach-Object { $_.event.message })
		if ($errors.Count -gt 0) { $entry.errors = $errors }
		$entry
	})
	$passed = @($tests | Where-Object { $_.state -eq 'Success' }).Count
	Write-Host ("  {0}: {1}/{2} passed in {3:N0} s" -f $Label, $passed, $tests.Count, $watch.Elapsed.TotalSeconds)
	foreach ($t in $tests) { if ($t.state -ne 'Success') { Write-Host "    $($t.state): $($t.name)" } }
	return [ordered]@{ run = $tests.Count; passed = $passed; seconds = [math]::Round($watch.Elapsed.TotalSeconds); tests = $tests }
}

function Read-Json([string]$Path) {
	if (Test-Path $Path) { return Get-Content -Raw -Encoding UTF8 $Path | ConvertFrom-Json }
	return $null
}

$total = [Diagnostics.Stopwatch]::StartNew()
New-Item -ItemType Directory -Force $WorkDir | Out-Null

# Offline: no model or Monid key reaches the test processes.
$keyVars = @('THESYS_API_KEY', 'VENICE_API_KEY', 'MONID_API_KEY', 'OPENAI_API_KEY')
$savedKeys = @{}
foreach ($name in $keyVars) { $savedKeys[$name] = [Environment]::GetEnvironmentVariable($name, 'Process'); [Environment]::SetEnvironmentVariable($name, $null, 'Process') }

try {
	# 1. C++ project.
	$name = 'AshlarInstallTest'
	$dir = Join-Path $WorkDir $name
	$project = Join-Path $dir "$name.uproject"
	Write-Host "==> C++ project $project"
	New-Project $dir $name $true
	[System.IO.Compression.ZipFile]::ExtractToDirectory($Zip, (Join-Path $dir 'Plugins'))
	if (-not (Test-Path (Join-Path $dir 'Plugins\Ashlar\Ashlar.uplugin'))) { throw 'The zip did not unpack to Plugins/Ashlar/Ashlar.uplugin' }

	$buildLog = Join-Path $WorkDir 'cpp-build.log'
	$buildWatch = [Diagnostics.Stopwatch]::StartNew()
	& $buildBat "${name}Editor" Win64 Development "-Project=$project" -WaitMutex -NoHotReload *> $buildLog
	$built = ($LASTEXITCODE -eq 0)
	$buildSeconds = [math]::Round($buildWatch.Elapsed.TotalSeconds)
	$compiledCore = @(Select-String -Path $buildLog -Pattern 'Core\.[a-z_]+\.gen\.cpp' -SimpleMatch:$false).Count
	Write-Host ("  build: {0} in {1} s ({2} core files compiled; log {3})" -f $(if ($built) { 'ok' } else { 'FAILED' }), $buildSeconds, $compiledCore, $buildLog)

	$cpp = $null
	if ($built) { $cpp = Invoke-Tests $project 'cpp' }

	# 2. Blueprint-only project: the prebuilt binaries, nothing compiled.
	$blueprint = $null
	if (-not $SkipBlueprint) {
		$bpName = 'AshlarInstallTestBP'
		$bpDir = Join-Path $WorkDir $bpName
		$bpProject = Join-Path $bpDir "$bpName.uproject"
		Write-Host "==> Blueprint-only project $bpProject"
		New-Project $bpDir $bpName $false
		[System.IO.Compression.ZipFile]::ExtractToDirectory($Zip, (Join-Path $bpDir 'Plugins'))
		$blueprint = Invoke-Tests $bpProject 'blueprint'
	}

	$streaming = Read-Json (Join-Path $dir 'Saved\Ashlar\streaming.json')
	$coverage = Read-Json (Join-Path $dir 'Saved\Ashlar\coverage.json')
	$summary = [ordered]@{
		engine = $engine
		project = "$name (new C++ project: one module, game and editor targets, Ashlar enabled in the .uproject)"
		zip = Split-Path $Zip -Leaf
		zipBytes = (Get-Item $Zip).Length
		sha256 = $zipHash
		built = $built
		buildSeconds = $buildSeconds
		coreFilesCompiled = $compiledCore
		filter = $Filter
		testsRun = $(if ($cpp) { $cpp.run } else { 0 })
		testsPassed = $(if ($cpp) { $cpp.passed } else { 0 })
		seconds = [math]::Round($total.Elapsed.TotalSeconds)
		keysInEnvironment = 'none (removed from the test processes)'
		testData = 'Plugins/Ashlar/Resources/TestData (spec libraries and fixtures, kitchen-sink programs, replays, the reference sample corpus)'
	}
	if ($streaming) {
		$summary.streaming = [ordered]@{ programs = $streaming.programs; chunks = $streaming.chunks; widgetsCreated = $streaming.widgetsCreated; recreations = $streaming.recreations; mismatches = $streaming.mismatches }
	}
	if ($coverage) {
		$summary.coverage = [ordered]@{ components = "$($coverage.renderedNatively)/$($coverage.components)"; enumValues = "$($coverage.enumValuesExercised)/$($coverage.enumValuesTotal)" }
	}
	if ($blueprint) {
		$summary.blueprintOnly = [ordered]@{
			project = 'AshlarInstallTestBP (new project with no code: the prebuilt binaries are loaded, nothing is compiled)'
			testsRun = $blueprint.run; testsPassed = $blueprint.passed; seconds = $blueprint.seconds; tests = $blueprint.tests
		}
	}
	if ($cpp) { $summary.tests = $cpp.tests }
	Write-Utf8 $resultsFile ($summary | ConvertTo-Json -Depth 8)
	Write-Host "Wrote $resultsFile"
	if (-not $built -or ($cpp -and $cpp.passed -ne $cpp.run) -or ($blueprint -and $blueprint.passed -ne $blueprint.run)) { exit 1 }
} finally {
	foreach ($name in $keyVars) { [Environment]::SetEnvironmentVariable($name, $savedKeys[$name], 'Process') }
}
