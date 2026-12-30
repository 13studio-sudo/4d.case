#!/bin/bash
# Builds the apps and puts them, ready to run, in "4DCASE_HYBRID_X/". Run from build.cmd, or in an MSYS2 UCRT64 shell.
#   bash build/build.sh [4DCASE] [4DCASE_CFD] [4DCASE_RENDERING] [4DCASE_HUB]
# JOBS=n: compiler processes at once. OUT=folder: where the apps go. NO_PACMAN=1: do not install packages. UCRT64_BIN=folder: another compiler.
set -e
cd "$(dirname "$0")/.."
bin="$(cygpath -u "${UCRT64_BIN:-/ucrt64/bin}")"; [ -e "$bin/gcc.exe" ] || [ -z "$UCRT64_BIN" ] || { echo "no compiler in $bin"; exit 1; }
export PATH="$bin:$PATH" CC=gcc CXX=g++
apps=("$@"); [ $# -gt 0 ] || apps=(4DCASE 4DCASE_CFD 4DCASE_RENDERING 4DCASE_HUB)
if [ -z "$NO_PACMAN" ]; then
  echo "== compiler and libraries (pacman, the first time about 1 GB)"
  p=mingw-w64-ucrt-x86_64; list="$p-gcc $p-cmake $p-ninja $p-python"
  case " ${apps[*]} " in *" 4DCASE "*|*RENDERING*) list="$list $p-opencascade";; esac
  case " ${apps[*]} " in *RENDERING*) list="$list $p-glfw $p-glew $p-glm $p-nlohmann-json $p-openimagedenoise";; esac
  if pacman -Q $list > /dev/null 2>&1; then echo "all there"      # an update of single packages can clash with an older MSYS2
  else pacman -Sy --needed --noconfirm $list || { echo; echo "MSYS2 is older than its package list. Open the MSYS2 window, run: pacman -Syu   and start the build again."; exit 1; }
  fi
fi
half=$(( $(nproc) / 2 )); jobs=${JOBS:-$(( half > 0 ? half : 1 ))}
start=$SECONDS
for a in "${apps[@]}"; do
  echo; echo "== $a ($jobs jobs)"
  cmake -S "apps/$a" -B "apps/$a/build/msys2" -G Ninja -DCMAKE_BUILD_TYPE=Release > "apps/$a/build_cmake.log" 2>&1 || { tail -30 "apps/$a/build_cmake.log"; exit 1; }
  cmake --build "apps/$a/build/msys2" -j "$jobs"
  python build/stage.py "$a" ${OUT:+--out "$OUT"}
done
echo; echo "== done in $(( (SECONDS - start) / 60 )) min. Your apps are in: ${OUT:-$(pwd -W)/4DCASE_HYBRID_X}"
