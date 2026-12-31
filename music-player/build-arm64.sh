#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! -x $1/configure || ! -f $1/libavformat/wavdec.c ]]; then
    printf '用法：%s /path/to/unpacked/ffmpeg\n' "$0" >&2
    exit 2
fi

project=$(cd -- "$(dirname -- "$0")" && pwd)
ffmpeg_source=$(cd -- "$1" && pwd)
apps=$(realpath -m -- "${IMX91_APP_DIR:-$project/..}")
qt_build=$(realpath -m -- "${QT_IMX91_BUILD:-$apps/qt-imx91/build}")
build=$(realpath -m -- "${BUILD_DIR:-$project/build}")
jobs=${JOBS:-4}
export CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}

if ! command -v "${CROSS_COMPILE}g++" >/dev/null; then
    printf '缺少 AArch64 C++ 交叉编译器：%s\n' "${CROSS_COMPILE}g++" >&2
    exit 1
fi
if [[ ! -r $qt_build/qt-host-path || ! -r $qt_build/sdk/lib/cmake/Qt6/Qt6Config.cmake ||
      ! -r $apps/qt-imx91/aarch64.cmake ]]; then
    printf '请通过 IMX91_APP_DIR 和 QT_IMX91_BUILD 指定已有的 Qt 工程及 SDK。\n' >&2
    exit 1
fi
host=$(<"$qt_build/qt-host-path")

cmake -S "$project" -B "$build/qt" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$apps/qt-imx91/aarch64.cmake" \
    -DQt6_DIR="$qt_build/sdk/lib/cmake/Qt6" -DQT_HOST_PATH="$host"
cmake --build "$build/qt" --parallel "$jobs"

mkdir -p "$build/ffmpeg"
(
    cd "$build/ffmpeg"
    "$ffmpeg_source/configure" --arch=aarch64 --cpu=cortex-a55 --target-os=linux \
        --cross-prefix="$CROSS_COMPILE" --enable-cross-compile \
        --disable-autodetect --disable-everything --disable-doc \
        --disable-ffplay --disable-avdevice --disable-swscale \
        --enable-protocol=file,pipe --enable-demuxer=mp3,wav,flac,ogg,mov,aac \
        --enable-decoder=mp3,aac,alac,flac,vorbis,opus,pcm_s16le,pcm_s24le,pcm_s32le,pcm_s64le,pcm_u8,pcm_f32le,pcm_f64le,pcm_alaw,pcm_mulaw \
        --enable-parser=mpegaudio,aac,flac,vorbis,opus \
        --enable-encoder=pcm_s16le --enable-muxer=pcm_s16le \
        --enable-filter=aresample,aformat
    make -j"$jobs" ffmpeg ffprobe
)

stage=$(mktemp -d "$build/stage.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
runtime="$stage/imx91-music"
cmake --install "$build/qt" --prefix "$runtime"
install -m 0755 "$build/ffmpeg/"{ffmpeg,ffprobe} "$runtime/"
install -Dm 0644 "$ffmpeg_source/COPYING.LGPLv2.1" "$runtime/licenses/ffmpeg-LGPL-2.1"
install -m 0644 "$ffmpeg_source/VERSION" "$runtime/licenses/ffmpeg-version"
"${CROSS_COMPILE}strip" --strip-unneeded "$runtime/"{imx91-music,ffmpeg,ffprobe}
tar -C "$stage" -czf "$stage/imx91-music-arm64.tar.gz" imx91-music
mv -f -- "$stage/imx91-music-arm64.tar.gz" "$build/"
printf 'ARM64 安装包：%s\n' "$build/imx91-music-arm64.tar.gz"
