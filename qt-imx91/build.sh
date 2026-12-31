#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! -x $1/configure || ! -f $1/src/gui/configure.cmake ]]; then
    printf 'Usage: %s /path/to/unpacked/qtbase\n' "$0" >&2
    exit 2
fi

project=$(cd -- "$(dirname -- "$0")" && pwd)
qt_source=$(cd -- "$1" && pwd)
build=$(realpath -m -- "${BUILD_DIR:-$project/build}")
jobs=${JOBS:-4}
font=${FONT_FILE:-/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc}
font_license=${FONT_LICENSE:-/usr/share/doc/fonts-noto-cjk/copyright}
locale=/usr/lib/locale/C.utf8
export CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
export IMX91_TARGET_ROOT=${IMX91_TARGET_ROOT:-/usr/aarch64-linux-gnu}

for tool in cmake ninja "${CROSS_COMPILE}gcc" "${CROSS_COMPILE}g++" "${CROSS_COMPILE}strip"; do
    command -v "$tool" >/dev/null || { printf 'Required tool not found: %s\n' "$tool" >&2; exit 1; }
done
if [[ ! -r $font || ! -r $font_license || ! -r $locale/LC_CTYPE ]]; then
    printf 'Install fonts-noto-cjk and libc-bin, or set FONT_FILE and FONT_LICENSE for your font.\n' >&2
    exit 1
fi

options=(
    -release -opensource -confirm-license
    -nomake examples -nomake tests
    -no-opengl -no-xcb -no-dbus -no-glib -no-icu -no-openssl
    -no-feature-vulkan -no-feature-zstd
    -qt-zlib -qt-libpng -qt-libjpeg -qt-freetype -qt-harfbuzz -qt-pcre
    -no-fontconfig
)

mkdir -p "$build/target"
if [[ -n ${QT_IMX91_HOST:-} ]]; then
    host=$(realpath -- "$QT_IMX91_HOST")
else
    host="$build/host"
    mkdir -p "$host"
    if [[ ! -f $host/build.ninja ]]; then
        (cd "$host" && "$qt_source/configure" "${options[@]}" -prefix "$build/host-sdk")
    fi
    cmake --build "$host" --target host_tools --parallel "$jobs"
    ln -sf qmake "$host/bin/qmake6"
    ln -sf qtpaths "$host/bin/qtpaths6"
fi

if [[ ! -f $build/target/build.ninja ]]; then
    (
        cd "$build/target"
        export PKG_CONFIG_PATH=
        export PKG_CONFIG_LIBDIR="$IMX91_TARGET_ROOT/lib/pkgconfig:$IMX91_TARGET_ROOT/usr/lib/aarch64-linux-gnu/pkgconfig"
        "$qt_source/configure" "${options[@]}" \
            -prefix /opt/imx91-qt -extprefix "$build/sdk" \
            -qt-host-path "$host" \
            -feature-linuxfb -feature-evdev \
            -no-feature-libinput -no-feature-libudev -no-feature-tslib -no-feature-kms \
            -no-feature-network -no-feature-sql -no-feature-printsupport -no-feature-testlib \
            -- -DCMAKE_TOOLCHAIN_FILE="$project/aarch64.cmake"
    )
fi
cmake --build "$build/target" --parallel "$jobs"
cmake --install "$build/target"

cmake -S "$project" -B "$build/demo" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$project/aarch64.cmake" \
    -DQt6_DIR="$build/sdk/lib/cmake/Qt6" -DQT_HOST_PATH="$host"
cmake --build "$build/demo" --parallel "$jobs"

stage=$(mktemp -d "$build/runtime.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
runtime="$stage/imx91-qt"
mkdir -p "$runtime"/{lib,plugins/platforms,fonts,licenses,locale}
cmake --install "$build/demo" --prefix "$runtime"
install -m 0755 "$project/run-qt" "$runtime/"
install -m 0644 "$font" "$runtime/fonts/"
install -m 0644 "$font_license" "$runtime/licenses/font-copyright"
cp -a "$locale" "$runtime/locale/"
install -m 0644 /usr/share/doc/libc-bin/copyright "$runtime/licenses/glibc-copyright"
cp -a "$qt_source/LICENSES/." "$runtime/licenses/"
for module in Core Gui Widgets; do
    cp -a "$build/sdk/lib/libQt6$module.so.6"* "$runtime/lib/"
done
for plugin in linuxfb offscreen; do
    install -m 0755 "$build/sdk/plugins/platforms/libq$plugin.so" "$runtime/plugins/platforms/"
done
"${CROSS_COMPILE}strip" --strip-unneeded \
    "$runtime/bin/imx91-qt-touch" "$runtime"/plugins/platforms/*.so "$runtime"/lib/*.so.6.*
tar -C "$stage" -czf "$stage/imx91-qt-arm64.tar.gz" imx91-qt
mv -f -- "$stage/imx91-qt-arm64.tar.gz" "$build/"
printf '%s\n' "$host" > "$build/qt-host-path"
printf 'Runtime: %s\nQt SDK: %s\n' "$build/imx91-qt-arm64.tar.gz" "$build/sdk"
