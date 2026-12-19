<#
.SYNOPSIS
  Runs the Ashlar automation tests headless and records the pass counts.
.DESCRIPTION
  UnrealEditor-Cmd <uproject> -nullrhi -unattended -ExecCmds="Automation RunTests Ashlar;Quit"
  The automation report is exported to Saved/TestReport and summarised into
  results/unreal-tests.json at the repository root.
#>
param(
	[string]$EngineRoot = $(if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Epic\UE_5.8\UE_5.8' }),
	[string]$Filter = 'Ashlar',
	[int]$TimeoutSeconds = 1200
)
$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot 'AshlarDemo\AshlarDemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$report = Join-Path $PSScriptRoot 'Saved\TestReport'
$results = Join-Path (Split-Path $PSScriptRoot -Parent) 'results\unreal-tests.json'
if (Test-Path $report) { Remove-Item -Recurse -Force $report }

$args = @(
	"`"$project`"", '-nullrhi', '-unattended', '-nopause', '-nosplash', '-NoSound',
	"-ExecCmds=`"Automation RunTests $Filter;Quit`"", "-ReportExportPath=`"$report`"", '-log'
)
$proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru -NoNewWindow
if (-not $proc.WaitForExit($TimeoutSeconds * 1000)) {
	Stop-Process -Id $proc.Id -Force
	throw "Tests timed out after $TimeoutSeconds s"
}

$index = Join-Path $report 'index.json'
if (-not (Test-Path $index)) { throw "No automation report at $index (exit code $($proc.ExitCode))" }
# The report is UTF-8 with a BOM.
$data = Get-Content -Raw -Encoding UTF8 $index | ConvertFrom-Json

$tests = @($data.tests | ForEach-Object {
	[ordered]@{
		name = $_.fullTestPath
		state = $_.state
		errors = @($_.entries | Where-Object { $_.event.type -eq 'Error' } | ForEach-Object { $_.event.message })
	}
})
$summary = [ordered]@{
	engine = '5.8'
	filter = $Filter
	succeeded = [int]$data.succeeded
	succeededWithWarnings = [int]$data.succeededWithWarnings
	failed = [int]$data.failed
	notRun = [int]$data.notRun
	total = $tests.Count
	tests = $tests
}
New-Item -ItemType Directory -Force (Split-Path $results) | Out-Null
$summary | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 $results

Write-Host ("Ashlar tests: {0} passed, {1} with warnings, {2} failed, {3} not run" -f $summary.succeeded, $summary.succeededWithWarnings, $summary.failed, $summary.notRun)
foreach ($t in $tests) { if ($t.state -ne 'Success') { Write-Host "  $($t.state): $($t.name) $($t.errors -join '; ')" } }
if ($summary.failed -gt 0) { exit 1 }
