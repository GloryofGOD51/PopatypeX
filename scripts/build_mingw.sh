#!/usr/bin/env bash
# Builds PopatypeX1_x64.dll and PopatypeX1_injector.exe with a mingw-w64 toolchain
# (MSYS2 on Windows, or a cross toolchain such as llvm-mingw on Linux).
#
#   scripts/build_mingw.sh [output-dir]
#   CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ scripts/build_mingw.sh
#   CC=x86_64-w64-mingw32-clang CXX=x86_64-w64-mingw32-clang++ scripts/build_mingw.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/build}"
: "${CC:=x86_64-w64-mingw32-gcc}"
: "${CXX:=x86_64-w64-mingw32-g++}"
rm -rf "$OUT/obj"
mkdir -p "$OUT/obj"

CFLAGS=(-O2 -Wall -Wextra -std=c11 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS)
CXXFLAGS=(-O2 -Wall -Wextra -std=c++17 -fno-rtti -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS)
INC=(-I"$ROOT/third_party/minhook/include" -I"$ROOT/third_party/minhook/src" -I"$ROOT/third_party/jni" -I"$ROOT/third_party/jni/win32" -I"$ROOT/src/dll")

echo "CC=$CC"
echo "CXX=$CXX"

# --- MinHook (C) -----------------------------------------------------------------------------
for f in buffer hook trampoline hde/hde64 hde/hde32; do
  "$CC" "${CFLAGS[@]}" "${INC[@]}" -c "$ROOT/third_party/minhook/src/$f.c" -o "$OUT/obj/$(basename "$f").o"
done

# --- DLL (C++): every translation unit under src/dll -----------------------------------------
DLL_SOURCES=()
while IFS= read -r src; do DLL_SOURCES+=("$src"); done < <(find "$ROOT/src/dll" -name '*.cpp' | sort)
echo "DLL sources: ${#DLL_SOURCES[@]}"
for src in "${DLL_SOURCES[@]}"; do
  obj="$OUT/obj/dll_$(echo "${src#"$ROOT/src/dll/"}" | tr '/' '_' | sed 's/\.cpp$//').o"
  "$CXX" "${CXXFLAGS[@]}" "${INC[@]}" -c "$src" -o "$obj"
done
# -static: no dependency on libstdc++/libgcc DLLs, the game process only needs Windows' own DLLs.
"$CXX" -shared -static -Wl,--exclude-all-symbols -o "$OUT/PopatypeX1_x64.dll" "$OUT"/obj/*.o -lopengl32 -lgdi32 -luser32 -lpsapi

# --- Injector (C++) : -municode makes the CRT call wmain() ---
"$CXX" "${CXXFLAGS[@]}" -static -municode -o "$OUT/PopatypeX1_injector.exe" "$ROOT/src/injector/injector.cpp" -lpsapi

echo "Built:"
ls -la "$OUT/PopatypeX1_x64.dll" "$OUT/PopatypeX1_injector.exe"
