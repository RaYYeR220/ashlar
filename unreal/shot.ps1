<#
.SYNOPSIS
  Launches the demo gallery and captures every page in light and dark themes.
.EXAMPLE
  ./shot.ps1                                  # all pages, both themes
  ./shot.ps1 -Pages charts,forms -Themes dark # a subset
  ./shot.ps1 -Pages report,report@40          # a program page finished, and held 40% into its stream
  ./shot.ps1 -Renderer                        # the renderer pages (kitchen-sink programs), final and mid-stream
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[string[]]$Pages = @(),
	[string[]]$Themes = @('light', 'dark'),
	[int]$ResX = 1600,
	[int]$ResY = 900,
	[int]$TimeoutSeconds = 1800,
	[switch]$Renderer
)
$ErrorActionPreference = 'Stop'
if ($Renderer -and $Pages.Count -eq 0) { $Pages = @('report', 'report@38', 'trip', 'signup', 'studio', 'studio@55') }
$project = Join-Path $PSScriptRoot 'AshlarDemo\AshlarDemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$out = Join-Path $PSScriptRoot 'Saved\Shots'
New-Item -ItemType Directory -Force $out | Out-Null

$args = @(
	"`"$project`"", '-game', '-windowed', "-ResX=$ResX", "-ResY=$ResY", '-nosplash', '-NoSound', '-log',
	"-AshlarShots=`"$out`"", "-AshlarThemes=$($Themes -join ',')"
)
if ($Pages.Count -gt 0) { $args += "-AshlarPages=$($Pages -join ',')" }

Write-Host "Capturing to $out (first launch compiles shaders and can take a while)"
$proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru
if (-not $proc.WaitForExit($TimeoutSeconds * 1000)) {
	Stop-Process -Id $proc.Id -Force
	throw "Timed out after $TimeoutSeconds s"
}
Get-ChildItem $out -Filter *.png | Sort-Object Name | ForEach-Object { Write-Host "  $($_.Name)" }
