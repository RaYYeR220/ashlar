<#
.SYNOPSIS
  Builds the Ashlar demo project (editor target, optionally the game target).
.EXAMPLE
  ./build.ps1                 # AshlarDemoEditor Win64 Development
  ./build.ps1 -Game           # also builds the standalone game target
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[string]$Configuration = 'Development',
	[int]$MaxParallelActions = 4,
	[switch]$Game
)
$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot 'AshlarDemo\AshlarDemo.uproject'
$buildBat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
if (-not (Test-Path $buildBat)) { throw "Unreal Engine not found at $EngineRoot (set UE_ROOT)" }

function Invoke-Ubt([string]$target) {
	Write-Host "==> $target Win64 $Configuration"
	& $buildBat $target Win64 $Configuration "-Project=$project" -WaitMutex -NoHotReload "-MaxParallelActions=$MaxParallelActions"
	if ($LASTEXITCODE -ne 0) { throw "$target build failed ($LASTEXITCODE)" }
}

Invoke-Ubt 'AshlarDemoEditor'
if ($Game) { Invoke-Ubt 'AshlarDemo' }
Write-Host 'Build succeeded.'
