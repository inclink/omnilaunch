#!/bin/bash
# Prisma DS: a size of the 3D that closed the program is not used again by itself.
#   bash tools/ds_test/finer.sh <melonDS with the patch>
set -e
M="$(realpath "$1")"; O="$(mktemp -d)"; cd "$O"
sed -n '/^\/\/ -* how fine the 3D may be/,/^\/\/ -* text/p' "$M/src/frontend/switch/Prisma.cpp" | sed 's|"/config/OmniLaunch/ds/3d.txt"|"3d.txt"|' > finer.inc
test -s finer.inc
cat > t.cpp <<'C'
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#define Log(...) (printf("  " __VA_ARGS__), puts(""))
#include "finer.inc"
// each run of the program: what it wants, and how it ends (works, closes, by hand first)
int main(int c, char** v) {
    if (!strcmp(v[2], "hand")) ForgetFiner();
    const int want = std::min(atoi(v[1]), FinestThatWorks());
    if (want > 1) TryFiner(want);
    if (!strcmp(v[2], "closes") && want > 1) _Exit(want);
    FinerWorks(); _Exit(want);
}
C
g++ -std=c++17 -w t.cpp -o t
run() { set +e; ./t $1 $2 >/dev/null; local got=$?; set -e; [ $got = $3 ] || { echo "finer: FAIL wants $1, $2: x$got, not x$3"; exit 1; }; }
run 2 works 2; run 3 works 3; [ ! -e 3d.txt ]   # all well: nothing is left written
run 3 closes 3; run 3 closes 2; run 3 works 1; run 2 works 1   # one less each time, and it stays
run 2 hand 2; [ ! -e 3d.txt ]; run 3 works 3
run 3 closes 3; run 3 works 2; run 3 works 2
echo "another-build 1 0" > 3d.txt; run 3 works 3   # a new version tries again
echo "finer: OK"
