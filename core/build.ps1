# Configures (Ninja, Release and Debug), builds, and runs the tests in both configurations:
#   unit tests, the conformance fixtures, the prompt corpus, the differential runner on the committed sample and
#   on a smoke corpus with a deliberately wrong record; then the benchmark (Release).
#   -Large also replays the full reference corpus (tools/reference/out/large, ~2 minutes).
param(
    [switch]$Large,
    [switch]$NoTests
)
$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
$vcvars = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
$scripts = 'C:\Users\egori\AppData\Local\Programs\Python\Python311\Scripts'
$cmake = Join-Path $scripts 'cmake.exe'
$ctest = Join-Path $scripts 'ctest.exe'
$ninja = Join-Path $scripts 'ninja.exe'

function Invoke-InDevShell([string]$command) {
    cmd /c "`"$vcvars`" >nul 2>nul && $command"
    if ($LASTEXITCODE -ne 0) { throw "failed: $command" }
}

foreach ($config in 'Release', 'Debug') {
    $dir = Join-Path $root "build\$config"
    Invoke-InDevShell "`"$cmake`" -S `"$root`" -B `"$dir`" -G Ninja -DCMAKE_BUILD_TYPE=$config -DCMAKE_MAKE_PROGRAM=`"$ninja`""
    Invoke-InDevShell "`"$cmake`" --build `"$dir`""
}

if ($NoTests) { return }

# Debug first, so the results files are left by the Release run.
foreach ($config in 'Debug', 'Release') {
    & $ctest --test-dir (Join-Path $root "build\$config") --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "tests failed ($config)" }
}
$release = Join-Path $root 'build\Release'
if ($Large) {
    & "$release\ashlar-diff.exe" --large
    if ($LASTEXITCODE -ne 0) { throw 'differential run over the full corpus failed' }
}
& "$release\ashlar-bench.exe" --repeat 7
