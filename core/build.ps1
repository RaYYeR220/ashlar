# Configures (Ninja, Release and Debug), builds, and runs the tests:
#   unit tests, the conformance fixtures, the differential runner on the committed sample,
#   and the benchmark (Release). Pass -Large to also replay the full reference corpus.
param(
    [switch]$Large,
    [switch]$NoTests
)
$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
$vcvars = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
$scripts = 'C:\Users\egori\AppData\Local\Programs\Python\Python311\Scripts'
$cmake = Join-Path $scripts 'cmake.exe'
$ninja = Join-Path $scripts 'ninja.exe'

function Invoke-InDevShell([string]$command) {
    cmd /c "`"$vcvars`" >nul && $command"
    if ($LASTEXITCODE -ne 0) { throw "failed: $command" }
}

foreach ($config in 'Release', 'Debug') {
    $dir = Join-Path $root "build\$config"
    Invoke-InDevShell "`"$cmake`" -S `"$root`" -B `"$dir`" -G Ninja -DCMAKE_BUILD_TYPE=$config -DCMAKE_MAKE_PROGRAM=`"$ninja`""
    Invoke-InDevShell "`"$cmake`" --build `"$dir`""
}

if ($NoTests) { return }

$failed = $false
foreach ($config in 'Release', 'Debug') {
    $bin = Join-Path $root "build\$config"
    & "$bin\ashlar-unit-tests.exe"
    if ($LASTEXITCODE -ne 0) { $failed = $true }
}
$release = Join-Path $root 'build\Release'
& "$release\ashlar-conformance.exe"
if ($LASTEXITCODE -ne 0) { $failed = $true }
& "$release\ashlar-diff.exe"
if ($LASTEXITCODE -ne 0) { $failed = $true }
if ($Large) {
    & "$release\ashlar-diff.exe" --large
    if ($LASTEXITCODE -ne 0) { $failed = $true }
}
& "$release\ashlar-bench.exe"
if ($failed) { throw 'tests failed' }
