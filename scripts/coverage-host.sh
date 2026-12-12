#!/bin/sh
# Builds the host unit tests, runs them under OpenCppCoverage and prints line
# coverage per file in src/core. The team threshold is 80% of lines on every
# changed src/core file; this script reports, the verifier judges.
#
#   sh scripts/coverage-host.sh
# Output: build/host-coverage/coverage.xml (Cobertura) and build/host-coverage/html/.
set -eu

cd "$(dirname "$0")/.."
occ="/c/Program Files/OpenCppCoverage/OpenCppCoverage.exe"
[ -x "$occ" ] || { echo "error: OpenCppCoverage not found at $occ (winget install OpenCppCoverage.OpenCppCoverage)" >&2; exit 1; }

sh scripts/test-host.sh

root=$(cygpath -w "$PWD")
out=build/host-coverage
rm -rf "$out"
mkdir -p "$out"
"$occ" --quiet \
    --sources "$root\\src\\core" \
    --modules "$root\\build\\host-tests" \
    --export_type "cobertura:$(cygpath -w "$out")\\coverage.xml" \
    --export_type "html:$(cygpath -w "$out")\\html" \
    -- "$(cygpath -w build/host-tests/Debug/berryreader_host_tests.exe)"

# Summarise the Cobertura report: one line per file with its line rate.
echo "Line coverage (src/core):"
tr '>' '>\n' < "$out/coverage.xml" | grep -o '<class [^>]*' | \
    sed -n 's/.*filename="\([^"]*\)".*line-rate="\([^"]*\)".*/\2 \1/p' | \
    awk '{ printf "  %6.1f%%  %s\n", $1 * 100, $2 }'
