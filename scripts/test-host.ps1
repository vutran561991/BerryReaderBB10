# Builds and runs the host unit tests for src/core (tests/host) with the
# Visual Studio 2022 C++ tools and the CMake bundled with Visual Studio.
#
#   powershell -ExecutionPolicy Bypass -File scripts/test-host.ps1
#
# Exit code is non-zero when the build or any test fails.
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install Visual Studio 2022 with C++ tools" }

$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio with the C++ x64 tools not found" }

$cmakeDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$cmake = Join-Path $cmakeDir 'cmake.exe'
$ctest = Join-Path $cmakeDir 'ctest.exe'
if (-not (Test-Path $cmake)) { throw "CMake bundled with Visual Studio not found at $cmake" }

$src = Join-Path $root 'tests\host'
$out = Join-Path $root 'build\host-tests'

& $cmake -S $src -B $out -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build $out --config Debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $ctest --test-dir $out -C Debug --output-on-failure
exit $LASTEXITCODE
