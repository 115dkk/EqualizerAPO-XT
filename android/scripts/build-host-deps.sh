#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 0 ]]; then
    echo "usage: $0" >&2
    exit 2
fi

machine=$(uname -m)
case "$machine" in
    aarch64) fftw_simd=(--enable-neon) ;;
    x86_64) fftw_simd=(--enable-sse2 --enable-avx2) ;;
    *) echo "unsupported host architecture: $machine" >&2; exit 2 ;;
esac

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/../.." && pwd)
# shellcheck source=../deps.lock
. "$root/android/deps.lock"

CC=${CC:-cc}
CXX=${CXX:-c++}
# 1 to 8, the range every script that reads EAPO_BUILD_JOBS accepts
# (docs/EnvironmentVariables.md). Unset, it is the processor count, at most 8.
processors=$(getconf _NPROCESSORS_ONLN)
jobs=${EAPO_BUILD_JOBS:-$(( processors > 8 ? 8 : processors ))}
if [[ ! "$jobs" =~ ^[1-8]$ ]]; then
    echo "EAPO_BUILD_JOBS must be 1 to 8" >&2
    exit 2
fi
prefix="$root/deps/host/$machine"
work="$root/deps/build/host/$machine"
cache="$root/deps/downloads/android"

mkdir -p "$cache" "$work" "$prefix"

stamp="$prefix/.eapo-host-deps-stamp"
compiler_version=$("$CXX" --version | head -1)
stamp_value=$({ cat "$root/android/deps.lock" "${BASH_SOURCE[0]}"
    echo "cxx=$compiler_version machine=$machine"; } | sha256sum | cut -d' ' -f1)
if [[ "${EAPO_DEPS_FORCE:-0}" != 1 && -f "$stamp" && "$(cat "$stamp")" == "$stamp_value" ]]; then
    echo "Host dependencies in $prefix are up to date."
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

fetch "fftw-$FFTW_VERSION.tar.gz" "$FFTW_URL" "$FFTW_SHA256"
fetch "libsndfile-$LIBSNDFILE_VERSION.tar.xz" "$LIBSNDFILE_URL" "$LIBSNDFILE_SHA256"
fetch "$MUPARSERX_ASSET" "$MUPARSERX_URL" "$MUPARSERX_SHA256"
fetch "highway-$HIGHWAY_COMMIT.tar.gz" "$HIGHWAY_URL" "$HIGHWAY_SHA256"

rm -rf "$work/fftw-src" "$work/fftw-build"
mkdir -p "$work/fftw-src" "$work/fftw-build"
tar -xzf "$cache/fftw-$FFTW_VERSION.tar.gz" -C "$work/fftw-src" --strip-components=1
(
    cd "$work/fftw-build"
    CC="$CC" CFLAGS="${CFLAGS:-} -fPIC" \
    "$work/fftw-src/configure" \
        --prefix="$prefix" --enable-static --disable-shared \
        "${fftw_simd[@]}" --enable-threads --disable-fortran --disable-mpi --disable-openmp --with-pic
    make -j"$jobs"
    make install
)

rm -rf "$work/libsndfile-src" "$work/libsndfile-build"
mkdir -p "$work/libsndfile-src"
tar -xJf "$cache/libsndfile-$LIBSNDFILE_VERSION.tar.xz" -C "$work/libsndfile-src" --strip-components=1
cmake -G Ninja -S "$work/libsndfile-src" -B "$work/libsndfile-build" \
    -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DBUILD_SHARED_LIBS=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF \
    -DBUILD_TESTING=OFF -DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF \
    -DENABLE_CPACK=OFF -DINSTALL_MANPAGES=OFF
cmake --build "$work/libsndfile-build" --parallel "$jobs"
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
    "$CXX" -std=c++20 -O3 -DNDEBUG -DMUP_USE_WIDE_STRING \
        -fPIC -I"$work/muparserx-src" -c "$source" -o "$object"
    muparser_objects+=("$object")
done
"${AR:-ar}" rcs "$prefix/lib/libmuparserx.a" "${muparser_objects[@]}"
cp -a "$work/muparserx-src/parser/." "$prefix/include/muparserx/parser/"

rm -rf "$work/highway-src"
mkdir -p "$work/highway-src" "$prefix/include"
tar -xzf "$cache/highway-$HIGHWAY_COMMIT.tar.gz" -C "$work/highway-src" --strip-components=1
rm -rf "$prefix/include/hwy"
cp -a "$work/highway-src/hwy" "$prefix/include/hwy"
mkdir -p "$prefix/share/licenses/highway"
cp "$work/highway-src/LICENSE" "$prefix/share/licenses/highway/LICENSE"

echo "$stamp_value" > "$stamp"
echo "Host dependencies installed in $prefix"
echo "FFTW uses double precision (libfftw3) with threads and ${machine} SIMD enabled."
echo "libsndfile external codecs are disabled (no FLAC/Ogg/Opus IR support)."
