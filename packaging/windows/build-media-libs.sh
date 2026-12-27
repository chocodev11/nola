#!/usr/bin/env bash
# Builds the static AVIF library the app links and the small ffmpeg.exe that is shipped next to it.
# usage: build-media-libs.sh <UCRT64 prefix> <work folder>
set -euo pipefail

FFMPEG_VERSION=9.1
FFMPEG_SHA256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
AVIF_VERSION=1.4.2
AVIF_SHA256=2b645287340ba5a631d268b551dc2d72bd73ac33335962dd36dcdb6d8366921d

prefix="$(cygpath -m "$1")"
mkdir -p "$2/tmp"
work="$(cd "$2" && pwd)"
jobs="${JOBS:-$(nproc)}"
export PATH="$(cygpath -u "$prefix")/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig"
export TMPDIR="$work/tmp"

fetch() {
    [ -f "$work/$2" ] || { curl -fL --retry 3 -o "$work/$2.part" "$1"; mv "$work/$2.part" "$work/$2"; }
    echo "$3 *$work/$2" | sha256sum -c -
}

fetch "https://github.com/AOMediaCodec/libavif/archive/refs/tags/v$AVIF_VERSION.tar.gz" "libavif-$AVIF_VERSION.tar.gz" "$AVIF_SHA256"
fetch "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" "ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA256"
cd "$work"
rm -rf "libavif-$AVIF_VERSION" "ffmpeg-$FFMPEG_VERSION"
tar -xf "libavif-$AVIF_VERSION.tar.gz" --exclude='*/tests/*' --exclude='*/android_jni/*'
tar -xf "ffmpeg-$FFMPEG_VERSION.tar.xz"

cmake -S "libavif-$AVIF_VERSION" -B "libavif-$AVIF_VERSION/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_C_COMPILER="$prefix/bin/gcc.exe" \
    -DCMAKE_CXX_COMPILER="$prefix/bin/g++.exe" \
    -DBUILD_SHARED_LIBS=OFF -DAVIF_CODEC_AOM=SYSTEM -DAVIF_CODEC_AOM_DECODE=OFF -DAVIF_CODEC_AOM_ENCODE=ON \
    -DAVIF_CODEC_DAV1D=SYSTEM -DAVIF_LIBYUV=SYSTEM -DAVIF_LIBSHARPYUV=OFF -DAVIF_LIBXML2=OFF -DAVIF_BUILD_APPS=OFF -DAVIF_BUILD_TESTS=OFF
cmake --build "libavif-$AVIF_VERSION/build" --parallel "$jobs"
cmake --install "libavif-$AVIF_VERSION/build"
# One archive with the codecs inside, so the linker cannot pick their import libraries instead.
mv "$prefix/lib/libavif.a" "$work/avif-only.a"
printf 'create %s\naddlib %s\naddlib %s\naddlib %s\naddlib %s\nsave\nend\n' "$prefix/lib/libavif.a" "$(cygpath -m "$work/avif-only.a")" \
    "$prefix/lib/libaom.a" "$prefix/lib/libdav1d.a" "$prefix/lib/libyuv.a" | ar -M
sed -i '/^Requires.private:/d; /^Libs.private:/d' "$prefix/lib/pkgconfig/libavif.pc"
install -Dm644 "libavif-$AVIF_VERSION/LICENSE" "$prefix/share/licenses/libavif/LICENSE"

cd "ffmpeg-$FFMPEG_VERSION"
./configure --prefix="$work/ffmpeg" --cc="$prefix/bin/gcc.exe" --cxx="$prefix/bin/g++.exe" --pkg-config=pkgconf \
    --target-os=mingw64 --arch=x86_64 --extra-ldflags=-static --enable-static --disable-shared \
    --disable-everything --disable-autodetect --disable-doc --disable-network \
    --disable-ffplay --disable-ffprobe --enable-ffmpeg --enable-small \
    --enable-ffnvcodec --enable-nvenc --enable-mediafoundation \
    --enable-protocol=file --enable-demuxer=mov --enable-muxer=mp4,null \
    --enable-decoder=h264,wrapped_avframe --enable-parser=h264,hevc,aac --enable-encoder=hevc_nvenc,hevc_mf,wrapped_avframe \
    --enable-bsf=aac_adtstoasc,hevc_mp4toannexb,h264_mp4toannexb --enable-filter=scale,format,null,color --enable-indev=lavfi
"${MAKE:-mingw32-make}" -j"$jobs" ffmpeg.exe
strip ffmpeg.exe
install -Dm755 ffmpeg.exe "$prefix/libexec/nola/ffmpeg.exe"
install -Dm644 COPYING.LGPLv2.1 "$prefix/share/licenses/ffmpeg/COPYING.LGPLv2.1"
