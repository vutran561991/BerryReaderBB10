#!/bin/sh
# Builds and runs the host unit tests for src/core (tests/host) from Git Bash,
# with the CMake and MSVC that ship with Visual Studio 2022. Same steps as
# scripts/test-host.ps1.
#
#   sh scripts/test-host.sh
set -eu

cd "$(dirname "$0")/.."
vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
[ -x "$vswhere" ] || { echo "error: vswhere.exe not found; install Visual Studio 2022 with C++ tools" >&2; exit 1; }
vs=$("$vswhere" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
     -property installationPath | tr -d '\r')
[ -n "$vs" ] || { echo "error: Visual Studio with the C++ x64 tools not found" >&2; exit 1; }
bin="$(cygpath -u "$vs")/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"

"$bin/cmake.exe" -S tests/host -B build/host-tests -G "Visual Studio 17 2022" -A x64
"$bin/cmake.exe" --build build/host-tests --config Debug
"$bin/ctest.exe" --test-dir build/host-tests -C Debug --output-on-failure
