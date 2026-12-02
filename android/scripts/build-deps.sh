#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <android-abi>" >&2
    exit 2
fi

abi=$1
case "$abi" in
    arm64-v8a) target=aarch64-linux-android ;;
    *) echo "unsupported Android ABI: $abi" >&2; exit 2 ;;
esac

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/../.." && pwd)
# shellcheck source=../deps.lock
. "$root/android/deps.lock"

ndk=${ANDROID_NDK_ROOT:-/data/data/com.termux/files/home/qt-android/sdk/ndk/27.2.12479018}
toolchain_file="$ndk/build/cmake/android.toolchain.cmake"
tool_bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
api=${ANDROID_PLATFORM_LEVEL:-30}
prefix="$root/deps/android/$abi"
cache="$root/deps/downloads/android"
work="$root/deps/build/android/$abi"

for required in "$toolchain_file" "$tool_bin/${target}${api}-clang" "$tool_bin/${target}${api}-clang++"; do
    if [[ ! -e "$required" ]]; then
        echo "required NDK file is missing: $required" >&2
        exit 1
    fi
done

mkdir -p "$cache" "$work" "$prefix"

# A finished prefix records what it was built from: the pins, this script, the
# NDK revision, the API level and the ABI. CI restores the prefix from a cache,
# and with a matching stamp there is nothing to build. EAPO_DEPS_FORCE=1
# rebuilds anyway.
ndk_revision=$(sed -n 's/^Pkg\.Revision *= *//p' "$ndk/source.properties" 2>/dev/null || true)
stamp="$prefix/.eapo-deps-stamp"
stamp_value=$({ cat "$root/android/deps.lock" "${BASH_SOURCE[0]}"
    echo "ndk=${ndk_revision:-$(basename "$ndk")} api=$api abi=$abi"; } | sha256sum | cut -d' ' -f1)
if [[ "${EAPO_DEPS_FORCE:-0}" != 1 && -f "$stamp" && "$(cat "$stamp")" == "$stamp_value" ]]; then
    echo "Android dependencies in $prefix are up to date."
    exit 0
fi
rm -f "$stamp"

fetch() {
    local name=$1 url=$2 expected=$3
    local archive="$cache/$name"
    if [[ ! -f "$archive" ]]; then
        curl --fail --location --retry 3 --user-agent 'EqualizerAPO-XT-dependency-fetcher' \
            --output "$archive.part" "$url"
        mv "$archive.part" "$archive"
    fi
    local actual
    actual=$(sha256sum "$archive" | cut -d' ' -f1)
    if [[ "$actual" != "$expected" ]]; then
        echo "SHA-256 mismatch for $name" >&2
        echo "expected: $expected" >&2
        echo "actual:   $actual" >&2
        exit 1
    fi
}

cmake_android() {
    local sysroot_lib="$tool_bin/../sysroot/usr/lib/aarch64-linux-android/$api"
    local link_flags="-L$sysroot_lib -Wl,-z,max-page-size=16384"
    cmake -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$toolchain_file" \
        -DCMAKE_C_COMPILER="$tool_bin/${target}${api}-clang" \
        -DCMAKE_CXX_COMPILER="$tool_bin/${target}${api}-clang++" \
        -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
        -DANDROID_ABI="$abi" \
        -DANDROID_PLATFORM="android-$api" \
        -DANDROID_STL=c++_static \
        -DCMAKE_SHARED_LINKER_FLAGS="$link_flags" \
        -DCMAKE_EXE_LINKER_FLAGS="$link_flags" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        "$@"
}

fetch "fftw-$FFTW_VERSION.tar.gz" "$FFTW_URL" "$FFTW_SHA256"
fetch "libsndfile-$LIBSNDFILE_VERSION.tar.xz" "$LIBSNDFILE_URL" "$LIBSNDFILE_SHA256"
fetch "$MUPARSERX_ASSET" "$MUPARSERX_URL" "$MUPARSERX_SHA256"
fetch "highway-$HIGHWAY_COMMIT.tar.gz" "$HIGHWAY_URL" "$HIGHWAY_SHA256"

rm -rf "$work/fftw-src" "$work/fftw-build"
mkdir -p "$work/fftw-src" "$work/fftw-build"
tar -xzf "$cache/fftw-$FFTW_VERSION.tar.gz" -C "$work/fftw-src" --strip-components=1
(
    cd "$work/fftw-build"
    CC="$tool_bin/${target}${api}-clang" \
    AR="$tool_bin/llvm-ar" RANLIB="$tool_bin/llvm-ranlib" STRIP="$tool_bin/llvm-strip" \
    LDFLAGS="-Wl,-z,max-page-size=16384" \
    "$work/fftw-src/configure" \
        --host="$target" --prefix="$prefix" --enable-static --disable-shared \
        --enable-neon --enable-threads --disable-fortran --disable-mpi --disable-openmp --with-pic
    make -j"$(getconf _NPROCESSORS_ONLN)"
    make install
)

rm -rf "$work/libsndfile-src" "$work/libsndfile-build"
mkdir -p "$work/libsndfile-src"
tar -xJf "$cache/libsndfile-$LIBSNDFILE_VERSION.tar.xz" -C "$work/libsndfile-src" --strip-components=1
cmake_android -S "$work/libsndfile-src" -B "$work/libsndfile-build" \
    -DBUILD_SHARED_LIBS=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF \
    -DBUILD_TESTING=OFF -DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF \
    -DENABLE_CPACK=OFF -DINSTALL_MANPAGES=OFF
cmake --build "$work/libsndfile-build" --parallel
cmake --install "$work/libsndfile-build"

rm -rf "$work/muparserx-src" "$work/muparserx-obj"
mkdir -p "$work/muparserx-src" "$work/muparserx-obj" "$prefix/include/muparserx/parser" "$prefix/lib"
unzip -q "$cache/$MUPARSERX_ASSET" -d "$work/muparserx-src"
mapfile -t muparser_sources < <(find "$work/muparserx-src/parser" -maxdepth 1 -name '*.cpp' -print | sort)
if [[ ${#muparser_sources[@]} -eq 0 ]]; then
    echo "muparserx archive contains no parser sources" >&2
    exit 1
fi
muparser_objects=()
for source in "${muparser_sources[@]}"; do
    object="$work/muparserx-obj/$(basename "${source%.cpp}").o"
    "$tool_bin/${target}${api}-clang++" -std=c++20 -O3 -DNDEBUG -DMUP_USE_WIDE_STRING \
        -fPIC -I"$work/muparserx-src" -c "$source" -o "$object"
    muparser_objects+=("$object")
done
"$tool_bin/llvm-ar" rcs "$prefix/lib/libmuparserx.a" "${muparser_objects[@]}"
cp -a "$work/muparserx-src/parser/." "$prefix/include/muparserx/parser/"

rm -rf "$work/highway-src"
mkdir -p "$work/highway-src" "$prefix/include"
tar -xzf "$cache/highway-$HIGHWAY_COMMIT.tar.gz" -C "$work/highway-src" --strip-components=1
rm -rf "$prefix/include/hwy"
cp -a "$work/highway-src/hwy" "$prefix/include/hwy"
mkdir -p "$prefix/share/licenses/highway"
cp "$work/highway-src/LICENSE" "$prefix/share/licenses/highway/LICENSE"

echo "$stamp_value" > "$stamp"
echo "Android dependencies installed in $prefix"
echo "FFTW uses double precision (libfftw3) with aarch64 NEON enabled."
echo "libsndfile external codecs are disabled (no FLAC/Ogg/Opus IR support)."
