<#
.SYNOPSIS
  Packages the demo project (the Workshop level) as a standalone Windows game.
.DESCRIPTION
  RunUAT BuildCookRun for unreal/AshlarDemo/AshlarDemo.uproject: Win64, Shipping by default,
  build + cook + stage + pak + archive, with the prerequisites installer. The archive goes to
  <OutDir>/AshlarDemo-Win64 (AshlarDemo.exe at its root) and is zipped as AshlarDemo-Win64.zip.

  What the game reads from disk is staged by the build rules: the replays and kitchen-sink
  programs (AshlarDemo.Build.cs), the plugin's fonts, library specs and lantern GLB (the plugin's
  Build.cs files). Assets loaded by path at runtime are always cooked (Config/DefaultGame.ini).
  The game starts in the Workshop; with no model key it answers from the recorded replays.
.EXAMPLE
  ./package-demo.ps1
  ./package-demo.ps1 -Configuration Development
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[ValidateSet('Shipping', 'Development')]
	[string]$Configuration = 'Shipping',
	[string]$OutDir = 'C:\dev\ashlar-dist',
	[string]$WorkDir = (Join-Path $env:TEMP 'ashlar-demo-package')
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$project = Join-Path $repo 'unreal\AshlarDemo\AshlarDemo.uproject'
$runUat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
if (-not (Test-Path $runUat)) { throw "Unreal Engine not found at $EngineRoot (set UE_ROOT)" }

$stopwatch = [Diagnostics.Stopwatch]::StartNew()
$archive = Join-Path $WorkDir 'archive'
$staging = Join-Path $WorkDir 'staged'
foreach ($dir in @($archive, $staging)) {
	if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
	New-Item -ItemType Directory -Force $dir | Out-Null
}

# UBT keeps the expansion of the RuntimeDependencies wildcards (Replays/*.json) in its cached
# makefile and does not notice a file added there since; without the makefile it expands them again.
$makefile = Join-Path $repo "unreal\AshlarDemo\Intermediate\Build\Win64\x64\AshlarDemo\$Configuration\Makefile.bin"
if (Test-Path $makefile) { Remove-Item -Force $makefile }

Write-Host "==> BuildCookRun $Configuration Win64"
$uatArgs = @(
	'BuildCookRun', "-project=$project", '-platform=Win64', "-clientconfig=$Configuration",
	'-build', '-cook', '-map=/Game/Maps/Workshop', '-stage', "-stagingdirectory=$staging", '-pak', '-compressed',
	'-prereqs', '-nodebuginfo', '-archive', "-archivedirectory=$archive", '-unattended', '-utf8output', '-nop4'
)
& $runUat @uatArgs
if ($LASTEXITCODE -ne 0) { throw "BuildCookRun failed ($LASTEXITCODE)" }

# UAT archives into a per-platform folder (Windows/).
$built = Get-ChildItem -Recurse -File $archive -Filter 'AshlarDemo.exe' | Where-Object { $_.Directory.Name -ne 'Win64' } | Select-Object -First 1
if (-not $built) { throw "No AshlarDemo.exe under $archive" }
$out = Join-Path $OutDir 'AshlarDemo-Win64'
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
Move-Item $built.Directory.FullName $out

$readme = @"
Ashlar demo: the Workshop (Unreal Engine 5.8, Windows 64-bit, $Configuration build)

Run AshlarDemo.exe. If Windows reports a missing runtime, run
Engine\Extras\Redist\en-us\UEPrereqSetup_x64.exe once.

No key or network is needed: without a model key the chat answers from recorded model
streams (Replay mode, labelled in the chat header). Click a suggestion chip to play one.
The chip that begins "Character creation screen for a fantasy RPG" plays at a quarter of its
recorded pace: click into its Hero Name field and type while the rest of the answer streams in.
To talk to a live model instead, set THESYS_API_KEY (OpenUI Gateway) or VENICE_API_KEY
(OpenAI-compatible endpoint) before starting the game; -AshlarProvider=replay forces replays.

  Right mouse (hold)   look around; WASD / QE move while held
  F                    back to the hero shot
  1 ... 9              camera shots (hero, screen, bench, lantern, wide)
  H                    slide the chat in or out
  R                    reset: fresh conversation, idle stage screen, empty bench

Scripted takes: AshlarDemo.exe -AshlarShots=<folder> -AshlarScript=hero|lantern|game|wide|studio
plays a sequence, saves its screenshots to the folder and quits.
Windowed: AshlarDemo.exe -windowed -ResX=1920 -ResY=1080
"@
[IO.File]::WriteAllText((Join-Path $out 'README.txt'), $readme.Replace("`n", "`r`n"), (New-Object Text.UTF8Encoding $false))

# Every replay and program in the repository must be staged, and the plugin's fonts.
$needed = @('Plugins\Ashlar\Resources\Fonts\Inter-Regular.ttf')
foreach ($pattern in @('unreal\AshlarDemo\Replays\*.json', 'unreal\AshlarDemo\Programs\*.oui')) {
	$needed += @(Get-ChildItem -File (Join-Path $repo $pattern) | ForEach-Object { 'AshlarDemo\' + $_.Directory.Name + '\' + $_.Name })
}
$staged = @(Get-ChildItem -Recurse -File $out | ForEach-Object { $_.FullName })
$missing = @($needed | Where-Object { $name = $_; -not ($staged | Where-Object { $_ -like "*$name" }) })
if ($missing.Count -gt 0) { throw "Not staged: $($missing -join ', ')" }
Write-Host "  staged: $($needed.Count - 1) replays and programs, the plugin's fonts"

# Entries written one by one with '/' separators (CreateFromDirectory on PowerShell 5.1 writes '\').
$zip = Join-Path $OutDir 'AshlarDemo-Win64.zip'
if (Test-Path $zip) { Remove-Item -Force $zip }
$archiveZip = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
try {
	foreach ($file in @(Get-ChildItem -Recurse -File $out | Sort-Object FullName)) {
		$entry = 'AshlarDemo-Win64/' + $file.FullName.Substring($out.Length + 1).Replace('\', '/')
		[void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archiveZip, $file.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal)
	}
} finally { $archiveZip.Dispose() }
$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower()
Set-Content -Encoding ascii -Path "$zip.sha256" -Value "$hash  AshlarDemo-Win64.zip"
Write-Host ("  {0}  {1:N0} MB  sha256 {2}" -f $zip, ((Get-Item $zip).Length / 1MB), $hash)

Remove-Item -Recurse -Force $WorkDir
Write-Host ("Done in {0:N0} s" -f $stopwatch.Elapsed.TotalSeconds)
