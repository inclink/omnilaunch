#!/bin/bash
# OmniLaunch-Mod: rebuild the checking tools of an assistant session in a
# fresh Linux box (Ubuntu/Debian). They only CHECK the code (syntax and
# missing symbols); the real Switch build is the GitHub workflow.
#   bash tools/claude/setup.sh          (run from the repo, cloned at /home/claude/omnilaunch)
set -e
H=/home/claude
REPO=$(cd "$(dirname "$0")/../.." && pwd)
sudo_() { if command -v sudo >/dev/null 2>&1; then sudo "$@"; else "$@"; fi; }
command -v aarch64-linux-gnu-g++ >/dev/null || { sudo_ apt-get update -q; sudo_ apt-get install -y -q g++-aarch64-linux-gnu; }
mkdir -p $H/tools $H/gen $H/stubs/sys
cp "$REPO"/tools/claude/hostcheck.sh "$REPO"/tools/claude/linkcheck.sh $H/tools/
cp "$REPO"/tools/claude/gen/* $H/gen/
cp "$REPO"/tools/claude/stubs/*.h $H/stubs/ && cp "$REPO"/tools/claude/stubs/sys/*.h $H/stubs/sys/
clone() { # dir url commit
  [ -d "$H/$1/.git" ] && return
  git clone -q "$2" "$H/$1" && git -C "$H/$1" checkout -q "$3"
}
clone libnx https://github.com/switchbrew/libnx.git 29f6f4f
clone deko3d https://github.com/devkitPro/deko3d.git 373bfd4
clone atmo https://github.com/Atmosphere-NX/Atmosphere-libs 75c6889
clone espeak-ng https://github.com/espeak-ng/espeak-ng.git 8b05a27
[ "$REPO" = "$H/omnilaunch" ] || ln -sfn "$REPO" $H/omnilaunch
echo "ready: bash $H/tools/hostcheck.sh <files>  then  bash $H/tools/linkcheck.sh | grep _ZN"
