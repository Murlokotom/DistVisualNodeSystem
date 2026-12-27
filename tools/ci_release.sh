#!/usr/bin/env bash
set -euo pipefail

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) export PATH="/ucrt64/bin:$PATH" ;;
esac

PROJECT="DistVisualNodeSystem"
IPLUGIN_TARGET="distimgui_visualnodesystem_iplugin"
IPLUGIN_BASENAME="libdistimgui_visualnodesystem_iplugin"
HEADER_PATH="include/distimgui_visualnodesystem/visualnodesystem.hpp"
EXTRA_CMAKE_OPTIONS=(
  -DDISTVNS_BUILD_TESTS=OFF
  -DDISTVNS_BUILD_EXAMPLES=OFF
)
DISTIMGUI_SRC="${DISTIMGUI_SRC:-distimgui-src}"

VERSION="${GITHUB_REF_NAME:-}"
if [ -n "$VERSION" ]; then
  VERSION="${VERSION#v}"
else
  VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | head -n 1)"
fi
if [ -z "$VERSION" ]; then
  echo "cannot determine project version" >&2
  exit 1
fi

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*)
    PLATFORM="windows-x64"
    LIBEXT="dll"
    ARCHIVE_EXT="zip"
    ;;
  Linux*)
    PLATFORM="linux-x64"
    LIBEXT="so"
    ARCHIVE_EXT="tar.gz"
    ;;
  *)
    echo "unsupported platform: $(uname -s)" >&2
    exit 1
    ;;
esac

ROOT="$PWD"
if command -v cygpath >/dev/null 2>&1; then
  NATIVE_ROOT="$(cygpath -m "$ROOT")"
else
  NATIVE_ROOT="$ROOT"
fi
BUILD_ROOT="$ROOT/_ci"
NATIVE_BUILD_ROOT="$NATIVE_ROOT/_ci"
DISTIMGUI_BUILD="$BUILD_ROOT/distimgui-build"
DISTIMGUI_INSTALL="$BUILD_ROOT/distimgui-install"
PLUGIN_BUILD="$BUILD_ROOT/plugin-build"
OUT_DIR="$ROOT/dist"

rm -rf "$BUILD_ROOT" "$OUT_DIR"
mkdir -p "$OUT_DIR"

case "$DISTIMGUI_SRC" in
  /*|[A-Za-z]:/*) ;;
  *) DISTIMGUI_SRC="$ROOT/$DISTIMGUI_SRC" ;;
esac
if command -v cygpath >/dev/null 2>&1; then
  DISTIMGUI_SRC_NATIVE="$(cygpath -m "$DISTIMGUI_SRC")"
else
  DISTIMGUI_SRC_NATIVE="$DISTIMGUI_SRC"
fi
if [ ! -f "$DISTIMGUI_SRC/CMakeLists.txt" ]; then
  echo "distimgui sources not found at $DISTIMGUI_SRC" >&2
  exit 1
fi

CMAKE_EXTRA=()
if [ "$(uname -s)" = "Linux" ]; then
  LIBCLANG_DIR="$(dirname "$(find /usr/lib -name 'libclang.so*' | head -n 1)")"
  CMAKE_EXTRA+=("-DDISTIMGUI_LIBCLANG=$LIBCLANG_DIR")
elif command -v cygpath >/dev/null 2>&1; then
  # Force the MSYS2 Python (it provides the clang bindings) and libclang directory.
  PYTHON_EXE="$(cygpath -m "$(command -v python3)")"
  LIBCLANG_DIR="$(cygpath -m "$(dirname "$(command -v clang)")")"
  CMAKE_EXTRA+=("-DPython3_EXECUTABLE=$PYTHON_EXE" "-DDISTIMGUI_LIBCLANG=$LIBCLANG_DIR")
fi

echo "=== building distimgui ==="
cmake -S "$DISTIMGUI_SRC_NATIVE" -B "$NATIVE_BUILD_ROOT/distimgui-build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DEXAMPLE=OFF -DDISTIMGUI_BUILD_TESTS=OFF -DDISTIMGUI_ENABLE_INSTALL=ON \
  -DCMAKE_INSTALL_PREFIX="$NATIVE_BUILD_ROOT/distimgui-install" \
  "${CMAKE_EXTRA[@]}"
cmake --build "$NATIVE_BUILD_ROOT/distimgui-build" --parallel
cmake --install "$NATIVE_BUILD_ROOT/distimgui-build" >/dev/null

echo "=== building $PROJECT IPLUGIN ==="
cmake -S "$NATIVE_ROOT" -B "$NATIVE_BUILD_ROOT/plugin-build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTATIC=OFF -DSHARED=OFF -DIPLUGIN=ON \
  -DDistImgui_DIR="$NATIVE_BUILD_ROOT/distimgui-install/lib/cmake/DistImgui" \
  "${EXTRA_CMAKE_OPTIONS[@]}"
cmake --build "$PLUGIN_BUILD" --target "$IPLUGIN_TARGET" --parallel

BINARY="$PLUGIN_BUILD/src/${IPLUGIN_BASENAME}.${LIBEXT}"
if [ ! -f "$BINARY" ]; then
  BINARY="$(find "$PLUGIN_BUILD/src" -maxdepth 1 -type f -name "${IPLUGIN_BASENAME}.${LIBEXT}" | head -n 1)"
fi
if [ -z "$BINARY" ] || [ ! -f "$BINARY" ]; then
  echo "plugin binary not found" >&2
  exit 1
fi

echo "=== checking binary dependencies ==="
if [ "$PLATFORM" = "windows-x64" ]; then
  DEPS="$(objdump -p "$BINARY" | sed -n 's/.*DLL Name: //p' | tr -d '\r' | sort -u)"
  printf '%s\n' "$DEPS"
  FORBIDDEN="$(printf '%s\n' "$DEPS" | grep -Ei '^(libstdc|libgcc|libwinpthread|libfreetype|libpng|libbz2|zlib|libbrotli|libharfbuzz|libX11|libluajit|imgui|dist_imgui|distimgui)' || true)"
  if [ -n "$FORBIDDEN" ]; then
    echo "unexpected external dependencies: $FORBIDDEN" >&2
    exit 1
  fi
  if ! objdump -p "$BINARY" | grep -q 'distimgui_plugin_export_v1'; then
    echo "missing plugin export distimgui_plugin_export_v1" >&2
    exit 1
  fi
else
  DEPS="$(readelf -d "$BINARY" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u)"
  printf '%s\n' "$DEPS"
  FORBIDDEN="$(printf '%s\n' "$DEPS" | grep -Ev '^(libc\.so\.|libm\.so\.|libdl\.so\.|libpthread\.so\.|librt\.so\.|ld-linux-.*\.so\.)' || true)"
  if [ -n "$FORBIDDEN" ]; then
    echo "unexpected external dependencies: $FORBIDDEN" >&2
    exit 1
  fi
  if ! nm -D --defined-only "$BINARY" | grep -q ' distimgui_plugin_export_v1$'; then
    echo "missing plugin export distimgui_plugin_export_v1" >&2
    exit 1
  fi
fi

PKG_NAME="${PROJECT}-${VERSION}-${PLATFORM}"
PKG_DIR="$BUILD_ROOT/pkg/$PKG_NAME"
mkdir -p "$PKG_DIR/$(dirname "$HEADER_PATH")"
cp "$BINARY" "$PKG_DIR/"
cp "$HEADER_PATH" "$PKG_DIR/$HEADER_PATH"
cp LICENSE "$PKG_DIR/"
cp README.md "$PKG_DIR/"

ARCHIVE_NAME="${PKG_NAME}.${ARCHIVE_EXT}"
ARCHIVE="$OUT_DIR/$ARCHIVE_NAME"
NATIVE_ARCHIVE="$NATIVE_ROOT/dist/$ARCHIVE_NAME"
(
  cd "$BUILD_ROOT/pkg"
  if [ "$ARCHIVE_EXT" = "zip" ]; then
    cmake -E tar cf "$NATIVE_ARCHIVE" --format=zip "$PKG_NAME"
  else
    cmake -E tar czf "$NATIVE_ARCHIVE" "$PKG_NAME"
  fi
)
echo "created $ARCHIVE"
ls -l "$OUT_DIR"
