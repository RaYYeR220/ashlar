<#
.SYNOPSIS
  Packages the Ashlar plugin as a drop-in for any UE 5.8 project's Plugins/ folder.
.DESCRIPTION
  1. Stages a clean copy of unreal/Plugins/Ashlar (the files git tracks or would track: no
     Binaries, Intermediate, Saved or generated core wrappers).
  2. Bundles the language core: core/include and core/src go to Source/ThirdParty/AshlarCore,
     where AshlarLang.Build.cs looks first, with core/README.md and the licenses.
  3. Bundles the files the plugin's automation tests read (spec/ libraries and fixtures, the demo's
     kitchen-sink programs and replays, the reference sample corpus) under Resources/TestData, in
     the repository's layout, so `Automation RunTests Ashlar` runs in any project.
  4. Builds it with RunUAT BuildPlugin for Win64 (editor Development, game Development and
     Shipping); BuildPlugin marks the packaged descriptor Installed and stamps EngineVersion.
  5. Writes <OutDir>/Ashlar-UE5.8-Win64.zip (prebuilt binaries + source) and
     <OutDir>/Ashlar-UE5.8-source.zip (source only), each with a top-level Ashlar/ folder and a
     .sha256 file next to it.
  Every run starts from an empty work folder and overwrites the zips.
.EXAMPLE
  ./package-plugin.ps1
  ./package-plugin.ps1 -OutDir D:\dist -WorkDir D:\aw -VersionName 0.1.0
  ./package-plugin.ps1 -SourceOnly         # no build, just the source zip
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[string]$OutDir = 'C:\dev\ashlar-dist',
	[string]$WorkDir = (Join-Path $env:TEMP 'ashlar-package'),
	[string]$VersionName = '',
	[switch]$SourceOnly,
	[switch]$StrictIncludes,
	[switch]$NoSymbols
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$pluginSrc = Join-Path $repo 'unreal\Plugins\Ashlar'
$runUat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
$engineTag = 'UE5.8'
if (-not $SourceOnly -and -not (Test-Path $runUat)) { throw "Unreal Engine not found at $EngineRoot (set UE_ROOT)" }

function Reset-Dir([string]$Path) {
	if (Test-Path $Path) { Remove-Item -Recurse -Force $Path }
	New-Item -ItemType Directory -Force $Path | Out-Null
}

function Write-Utf8([string]$Path, [string]$Text) {
	[IO.File]::WriteAllText($Path, $Text, (New-Object Text.UTF8Encoding $false))
}

function Copy-Into([string]$From, [string]$To) {
	New-Item -ItemType Directory -Force (Split-Path $To -Parent) | Out-Null
	Copy-Item -LiteralPath $From -Destination $To -Force
}

# A zip whose entries start with the folder's name. Entries are written one by one with '/'
# separators: ZipFile.CreateFromDirectory on Windows PowerShell 5.1 writes '\' (not portable).
function New-Zip([string]$Folder, [string]$Zip) {
	if (Test-Path $Zip) { Remove-Item -Force $Zip }
	$base = (Split-Path $Folder -Parent).TrimEnd('\')
	$archive = [System.IO.Compression.ZipFile]::Open($Zip, [System.IO.Compression.ZipArchiveMode]::Create)
	try {
		foreach ($file in @(Get-ChildItem -Recurse -File $Folder | Sort-Object FullName)) {
			$entry = $file.FullName.Substring($base.Length + 1).Replace('\', '/')
			[void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal)
		}
	} finally { $archive.Dispose() }
	$hash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLower()
	Set-Content -Encoding ascii -Path "$Zip.sha256" -Value "$hash  $(Split-Path $Zip -Leaf)"
	$mb = (Get-Item $Zip).Length / 1MB
	Write-Host ("  {0}  {1:N1} MB  sha256 {2}" -f $Zip, $mb, $hash)
}

$stopwatch = [Diagnostics.Stopwatch]::StartNew()
New-Item -ItemType Directory -Force $OutDir | Out-Null
Reset-Dir $WorkDir
$stage = Join-Path $WorkDir 'stage\Ashlar'
New-Item -ItemType Directory -Force $stage | Out-Null

# 1. The plugin as git sees it: tracked files plus new ones that are not ignored.
Write-Host "==> Staging $pluginSrc"
Push-Location $repo
try {
	$files = @(git ls-files --cached --others --exclude-standard -- 'unreal/Plugins/Ashlar')
	if ($LASTEXITCODE -ne 0 -or $files.Count -eq 0) { throw 'git ls-files failed (run from a clone of the repository)' }
} finally { Pop-Location }
$prefix = 'unreal/Plugins/Ashlar/'
foreach ($file in $files) {
	$from = Join-Path $repo $file
	if (-not (Test-Path -LiteralPath $from)) { continue }   # deleted in the working tree
	Copy-Into $from (Join-Path $stage ($file.Substring($prefix.Length)))
}
Write-Host "  $($files.Count) plugin files"

# 2. The language core, where AshlarLang.Build.cs looks before falling back to the repository.
$coreDst = Join-Path $stage 'Source\ThirdParty\AshlarCore'
New-Item -ItemType Directory -Force $coreDst | Out-Null
Copy-Item -Recurse (Join-Path $repo 'core\include') (Join-Path $coreDst 'include')
Copy-Item -Recurse (Join-Path $repo 'core\src') (Join-Path $coreDst 'src')
Copy-Into (Join-Path $repo 'core\README.md') (Join-Path $coreDst 'README.md')
Copy-Into (Join-Path $repo 'LICENSE') (Join-Path $coreDst 'LICENSE')
Write-Host "  core: $(@(Get-ChildItem -Recurse -File $coreDst).Count) files"

# 3. Test data, in the repository's layout (AshlarTestUtils::RepoDir falls back to it).
$testData = Join-Path $stage 'Resources\TestData'
$testFiles = @(
	'spec\README.md',
	'spec\libraries\*.json',
	'unreal\AshlarDemo\Programs\*.oui',
	'unreal\AshlarDemo\Replays\*.json',
	'tools\reference\out\sample.jsonl'
)
foreach ($pattern in $testFiles) {
	foreach ($item in @(Get-ChildItem -File (Join-Path $repo $pattern))) {
		Copy-Into $item.FullName (Join-Path $testData $item.FullName.Substring($repo.Length + 1))
	}
}
New-Item -ItemType Directory -Force (Join-Path $testData 'spec') | Out-Null
Copy-Item -Recurse (Join-Path $repo 'spec\fixtures') (Join-Path $testData 'spec\fixtures')
Write-Host "  test data: $(@(Get-ChildItem -Recurse -File $testData).Count) files"

# Licenses at the plugin root, and a short install note.
Copy-Into (Join-Path $repo 'LICENSE') (Join-Path $stage 'LICENSE')
Copy-Into (Join-Path $repo 'THIRD_PARTY_NOTICES.md') (Join-Path $stage 'THIRD_PARTY_NOTICES.md')
$descriptorPath = Join-Path $stage 'Ashlar.uplugin'
$descriptor = Get-Content -Raw $descriptorPath | ConvertFrom-Json
if ($VersionName) { $descriptor.VersionName = $VersionName }
$readme = @"
# Ashlar $($descriptor.VersionName) for Unreal Engine 5.8 (Win64)

Native Slate renderer for OpenUI Lang.

Install: put this Ashlar folder in your project's Plugins folder, so you have
YourProject/Plugins/Ashlar/Ashlar.uplugin, open the project and enable Ashlar under
Edit > Plugins. In a C++ project the plugin builds with your project like any other plugin;
Source/ThirdParty/AshlarCore holds the OpenUI Lang core it compiles.

Settings: Project Settings > Plugins > Ashlar (provider, key environment variable, Monid).
Without a key, conversations answer from recorded replays.

Tests: UnrealEditor-Cmd YourProject.uproject -nullrhi -unattended -ExecCmds="Automation RunTests Ashlar;Quit"
(Resources/TestData holds the files they read.)

License: MIT (LICENSE). Third-party notices: THIRD_PARTY_NOTICES.md.
"@
Write-Utf8 (Join-Path $stage 'README.md') $readme

# BuildPlugin copies Source, Resources, Content and the build products; these add the root files.
$filter = "[FilterPlugin]`r`n/README.md`r`n/LICENSE`r`n/THIRD_PARTY_NOTICES.md`r`n"
New-Item -ItemType Directory -Force (Join-Path $stage 'Config') | Out-Null
Write-Utf8 (Join-Path $stage 'Config\FilterPlugin.ini') $filter

# The descriptor: Win64 is the platform built and tested. Installed stays false in the source
# package (it compiles); BuildPlugin sets it, and EngineVersion, in the binary package.
$descriptor | Add-Member -Force -NotePropertyName SupportedTargetPlatforms -NotePropertyValue @('Win64')
$json = $descriptor | ConvertTo-Json -Depth 8
Write-Utf8 $descriptorPath $json

# Source zip: the staged tree as it is.
Write-Host '==> Source package'
New-Zip (Join-Path $WorkDir 'stage\Ashlar') (Join-Path $OutDir "Ashlar-$engineTag-source.zip")
if ($SourceOnly) { return }

# 4. Build. The launcher engine is already an installed build, so 5.8's BuildPlugin needs no -Rocket.
# On an installed engine UBT takes writable source files for files being edited and compiles each
# one on its own (adaptive unity); read-only staged sources build as unity files, several times faster.
Get-ChildItem -Recurse -File (Join-Path $stage 'Source') | ForEach-Object { $_.IsReadOnly = $true }
$packageDir = Join-Path $WorkDir 'build\Ashlar'
Write-Host "==> RunUAT BuildPlugin -> $packageDir"
$uatArgs = @('BuildPlugin', "-Plugin=$descriptorPath", "-Package=$packageDir", '-HostPlatforms=Win64', '-TargetPlatforms=Win64', '-unattended', '-utf8output')
if ($StrictIncludes) { $uatArgs += '-StrictIncludes' }
& $runUat @uatArgs
if ($LASTEXITCODE -ne 0) { throw "BuildPlugin failed ($LASTEXITCODE)" }

# BuildPlugin keeps the generated core wrappers; they are rewritten by the build anyway.
Get-ChildItem -Recurse -File (Join-Path $packageDir 'Source\AshlarLang\Private\Core') -Filter '*.gen.cpp' -ErrorAction SilentlyContinue | Remove-Item -Force
if ($NoSymbols) { Get-ChildItem -Recurse -File $packageDir -Filter '*.pdb' | Remove-Item -Force }

$packaged = Get-Content -Raw (Join-Path $packageDir 'Ashlar.uplugin') | ConvertFrom-Json
Write-Host "  descriptor: VersionName $($packaged.VersionName), EngineVersion $($packaged.EngineVersion), Installed $($packaged.Installed)"
foreach ($dll in @(Get-ChildItem (Join-Path $packageDir 'Binaries\Win64') -Filter '*.dll')) { Write-Host "  $($dll.Name)" }

# 5. Binary zip.
Write-Host '==> Win64 package'
New-Zip $packageDir (Join-Path $OutDir "Ashlar-$engineTag-Win64.zip")
Write-Host ("Done in {0:N0} s" -f $stopwatch.Elapsed.TotalSeconds)
