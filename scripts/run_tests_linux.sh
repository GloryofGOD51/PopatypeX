#!/usr/bin/env bash
# Runs the host-side (Linux/macOS) test suite for the parts that do not depend on Windows:
#   1. JNI test on a real JVM with mock classes mirroring the Build 42.23 class layout
#      (CheatType/Capability/PlayerCheats, ClimateFloat layers, UIElementInterface, ...)
#   2. Overlay OpenGL rendering on Mesa (EGL, software rasterizer)
# Requirements: g++, a JDK (javac), GL + EGL headers/libs.
# CPPFLAGS/CXXFLAGS/LDFLAGS (e.g. -I/some/include) are honoured for non-standard locations.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-/tmp/PopatypeX1-tests}"
mkdir -p "$OUT/jni" "$OUT/gl"
cd "$ROOT"

# The portable modules: everything under src/dll except the Windows-only app layer.
PORTABLE_CPP=()
while IFS= read -r src; do PORTABLE_CPP+=("$src"); done < <(find src/dll/core src/dll/game src/dll/ui -name '*.cpp' | sort)
PORTABLE_SRC="${PORTABLE_CPP[*]}"

# --- 1. JNI test ----------------------------------------------------------------------------
JAVA_SOURCES="$(find tests/java -name '*.java')"
if command -v javac >/dev/null 2>&1; then
  javac -d "$OUT/jni" $JAVA_SOURCES
else
  ECJ="${ECJ:-/tmp/ecj.jar}"
  [ -f "$ECJ" ] || { echo "No javac and no ecj jar ($ECJ) - skipped JNI test"; exit 0; }
  java -jar "$ECJ" -source 11 -nowarn -d "$OUT/jni" $JAVA_SOURCES
fi
g++ -std=c++17 -shared -fPIC -O1 -Wall -Wextra -fno-rtti ${CPPFLAGS:-} ${CXXFLAGS:-} -Ithird_party/jni -Ithird_party/jni/unix -Isrc/dll \
    $PORTABLE_SRC tests/java/jni_test.cpp -o "$OUT/jni/libPopatypeX1jni.so" -ldl -lpthread
java -cp "$OUT/jni" -Djava.library.path="$OUT/jni" TestHarness

# --- 2. OpenGL test -----------------------------------------------------------------------------
g++ -std=c++17 -O1 -Wall -Wextra -fno-rtti ${CPPFLAGS:-} ${CXXFLAGS:-} -Ithird_party/jni -Ithird_party/jni/unix -Isrc/dll \
    src/dll/core/log.cpp src/dll/core/textutil.cpp src/dll/game/javabridge.cpp src/dll/game/playerlist.cpp src/dll/game/uitree.cpp \
    src/dll/game/mapbridge.cpp src/dll/ui/menu.cpp src/dll/render/overlay.cpp src/dll/render/overlay_font.cpp \
    src/dll/render/overlay_widgets.cpp tests/gl/gltest.cpp -o "$OUT/gl/gltest" \
    ${LDFLAGS:-} -lGL -lEGL -ldl
# Surfaceless EGL + software rendering keeps the test independent of a display server.
# When GL/EGL live outside the default paths, pass EGL_VENDOR_JSON=... (the glvnd vendor
# json) and GL_LIB_DIR=... (the directory with libGL/libEGL).
run_env=(LIBGL_ALWAYS_SOFTWARE=1)
[ -n "${EGL_VENDOR_JSON:-}" ] && run_env+=(__EGL_VENDOR_LIBRARY_FILENAMES="$EGL_VENDOR_JSON")
[ -n "${GL_LIB_DIR:-}" ] && run_env+=(LD_LIBRARY_PATH="$GL_LIB_DIR")
(cd "$OUT/gl" && env "${run_env[@]}" ./gltest)   # writes overlay_*.ppm next to the binary
