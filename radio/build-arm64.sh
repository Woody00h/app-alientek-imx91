#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! -x $1/configure || ! -f $1/libavformat/hls.c ]]; then
    printf 'Usage: %s /path/to/unpacked/ffmpeg\n' "$0" >&2
    exit 2
fi

project=$(cd -- "$(dirname -- "$0")" && pwd)
ffmpeg_source=$(cd -- "$1" && pwd)
qt_build=$(realpath -m -- "${QT_IMX91_BUILD:-$project/../qt-imx91/build}")
build=$(realpath -m -- "${BUILD_DIR:-$project/build}")
jobs=${JOBS:-4}
export CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}

if [[ ! -r $qt_build/qt-host-path || ! -r $qt_build/sdk/lib/cmake/Qt6/Qt6Config.cmake ]]; then
    printf 'Build Qt first, or set QT_IMX91_BUILD to the Qt build directory.\n' >&2
    exit 1
fi
host=$(<"$qt_build/qt-host-path")
cmake -S "$project" -B "$build/qt" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$project/../qt-imx91/aarch64.cmake" \
    -DQt6_DIR="$qt_build/sdk/lib/cmake/Qt6" -DQT_HOST_PATH="$host"
cmake --build "$build/qt" --parallel "$jobs"

mkdir -p "$build/ffmpeg"
(
    cd "$build/ffmpeg"
    "$ffmpeg_source/configure" --arch=aarch64 --cpu=cortex-a55 --target-os=linux \
        --cross-prefix="$CROSS_COMPILE" --enable-cross-compile \
        --disable-autodetect --disable-everything --disable-doc \
        --disable-ffplay --disable-ffprobe --disable-avdevice --disable-swscale \
        --enable-protocol=http,tcp,pipe --enable-demuxer=mp3,aac,hls,mpegts \
        --enable-decoder=mp3,aac --enable-parser=mpegaudio,aac \
        --enable-encoder=pcm_s16le --enable-muxer=pcm_s16le \
        --enable-filter=aresample,aformat
    make -j"$jobs" ffmpeg
)

stage=$(mktemp -d "$build/stage.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
runtime="$stage/imx91-radio"
cmake --install "$build/qt" --prefix "$runtime"
install -m 0755 "$build/ffmpeg/ffmpeg" "$runtime/"
install -Dm 0644 "$ffmpeg_source/COPYING.LGPLv2.1" "$runtime/licenses/ffmpeg-LGPL-2.1"
install -m 0644 "$ffmpeg_source/VERSION" "$runtime/licenses/ffmpeg-version"
"${CROSS_COMPILE}strip" --strip-unneeded "$runtime/"{imx91-radio,ffmpeg}
tar -C "$stage" -czf "$stage/imx91-radio-arm64.tar.gz" imx91-radio
mv -f -- "$stage/imx91-radio-arm64.tar.gz" "$build/"
printf 'Runtime: %s\n' "$build/imx91-radio-arm64.tar.gz"
