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
# shellcheck source=../vst-audio.lock
. "$root/android/vst-audio.lock"
ndk=${ANDROID_NDK_ROOT:-/data/data/com.termux/files/home/qt-android/sdk/ndk/27.2.12479018}
tool_bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
api=${ANDROID_PLATFORM_LEVEL:-30}
prefix="$root/deps/android/$abi"
cache="$root/deps/downloads/android"
work="$root/deps/build/android/$abi"
jobs=${EAPO_BUILD_JOBS:-3}
# 1 to 8, the range every script that reads EAPO_BUILD_JOBS accepts
# (docs/EnvironmentVariables.md); the default suits a phone-sized machine.
if [[ ! "$jobs" =~ ^[1-8]$ ]]; then
    echo "EAPO_BUILD_JOBS must be 1 to 8" >&2
    exit 2
fi
for required in "$tool_bin/${target}${api}-clang" "$tool_bin/${target}${api}-clang++" \
    "$tool_bin/llvm-ar" "$tool_bin/llvm-readelf"; do
    [[ -e "$required" ]] || { echo "required NDK file is missing: $required" >&2; exit 1; }
done
source_dir=${EAPO_VST_AUDIO_SOURCE:-$work/vst-audio-$VST_AUDIO_COMMIT}
source_revision=
if [[ -n "${EAPO_VST_AUDIO_SOURCE:-}" ]]; then
    [[ -d "$source_dir" ]] || { echo "EAPO_VST_AUDIO_SOURCE is not a directory" >&2; exit 1; }
    source_dir=$(cd -- "$source_dir" && pwd)
    source_revision=$(git -C "$source_dir" rev-parse HEAD 2>/dev/null || true)
elif [[ "$VST_AUDIO_SHA256" == UNVERIFIED ]]; then
    echo "vst-audio archive checksum is UNVERIFIED; set EAPO_VST_AUDIO_SOURCE to a trusted checkout" >&2
    exit 1
fi
ndk_revision=$(sed -n 's/^Pkg\.Revision *= *//p' "$ndk/source.properties")
stamp="$prefix/.eapo-vst-audio-stamp"
stamp_value=$({ cat "$root/android/vst-audio.lock" "${BASH_SOURCE[0]}"
    echo "ndk=$ndk_revision api=$api abi=$abi"
    if [[ -n "${EAPO_VST_AUDIO_SOURCE:-}" ]]; then
        echo "source=$source_dir revision=$source_revision"
    fi
} | sha256sum | cut -d' ' -f1)
if [[ "${EAPO_DEPS_FORCE:-0}" != 1 && -f "$stamp" && "$(cat "$stamp")" == "$stamp_value" ]]; then
    echo "Android vst-audio in $prefix is up to date."
    exit 0
fi
mkdir -p "$cache" "$work" "$prefix"
# Only our own stamp is invalidated; the shared dependency stamp is untouched.
rm -f "$stamp"
if [[ -z "${EAPO_VST_AUDIO_SOURCE:-}" ]]; then
    archive="$cache/vst-audio-$VST_AUDIO_COMMIT.tar.gz"
    if [[ ! -f "$archive" ]]; then
        curl --fail --location --retry 3 --user-agent 'EqualizerAPO-XT-dependency-fetcher' \
            --output "$archive.part" "$VST_AUDIO_URL"
        mv "$archive.part" "$archive"
    fi
    actual=$(sha256sum "$archive" | cut -d' ' -f1)
    [[ "$actual" == "$VST_AUDIO_SHA256" ]] || { echo "SHA-256 mismatch for vst-audio archive" >&2; exit 1; }
    mkdir -p "$source_dir"
    tar -xzf "$archive" -C "$source_dir" --strip-components=1
fi
# The pinned source names its own toolchain (rust-toolchain.toml). Unless told
# to stay offline, give that toolchain the Android target and put the crates
# of the two lock files into Cargo's cache. The builds below never touch the
# network, so what they compile is what the lock files name. The fetch names
# the build machine as well as Android: build scripts run on the build
# machine, and a crate only they need (cc, under a Linux-only condition) is
# not fetched for the Android target alone.
if [[ "${EAPO_VST_AUDIO_OFFLINE:-0}" != 1 ]]; then
    (
        cd -- "$source_dir"
        if command -v rustup > /dev/null; then
            channel=$(sed -n 's/^channel *= *"\(.*\)" *$/\1/p' rust-toolchain.toml 2>/dev/null | head -1)
            if [[ -n "$channel" ]]; then
                rustup toolchain install "$channel" --profile minimal --target "$target" --no-self-update
            else
                rustup target add "$target"
            fi
        fi
        host=$(rustc -vV | sed -n 's/^host: //p')
        [[ -n "$host" ]] || { echo "rustc did not report its host" >&2; exit 1; }
        cargo fetch --locked --target "$target" --target "$host"
        cargo fetch --locked --target "$target" --target "$host" --manifest-path bindings/ffi/Cargo.toml
    )
fi
export CC_aarch64_linux_android="$tool_bin/${target}${api}-clang"
export CXX_aarch64_linux_android="$tool_bin/${target}${api}-clang++"
export AR_aarch64_linux_android="$tool_bin/llvm-ar"
export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$tool_bin/${target}${api}-clang"
export CARGO_TARGET_DIR="$work/vst-audio-target"
# Running from the source root picks up its 16 KiB page linker configuration.
# --offline also prevents a local build from fetching unpinned build inputs.
(
    cd -- "$source_dir"
    cargo build --offline --locked --release --target "$target" -j"$jobs" \
        -p vst-audio-worker -p vst-audio-testplugin -p vst-audio-test-advanced
    cargo build --offline --locked --release --target "$target" -j"$jobs" \
        --manifest-path bindings/ffi/Cargo.toml
)
built="$CARGO_TARGET_DIR/$target/release"
fixtures="$prefix/share/vst-audio/fixtures"
mkdir -p "$prefix/include" "$prefix/lib" "$prefix/libexec" \
    "$fixtures/Matrix.vst3/Contents/aarch64-android" \
    "$fixtures/Advanced.vst3/Contents/aarch64-android" "$prefix/share/licenses/vst-audio"
install -m644 "$source_dir/bindings/ffi/include/vst_audio.h" "$prefix/include/vst_audio.h"
install -m755 "$built/libvst_audio_ffi.so" "$prefix/lib/libvst_audio_ffi.so"
install -m755 "$built/vst-audio-worker" "$prefix/libexec/vst-audio-worker"
install -m755 "$built/libvst_audio_testplugin.so" "$fixtures/libvst_audio_testplugin.so"
install -m755 "$built/libvst_audio_testplugin.so" "$fixtures/Matrix.vst3/Contents/aarch64-android/Matrix.so"
install -m755 "$built/libvst_audio_test_advanced.so" "$fixtures/Advanced.vst3/Contents/aarch64-android/Advanced.so"
for license in LICENSE-MIT LICENSE-APACHE LICENSE-ISC-DPF; do
    install -m644 "$source_dir/$license" "$prefix/share/licenses/vst-audio/$license"
done
for binary in "$prefix/lib/libvst_audio_ffi.so" "$prefix/libexec/vst-audio-worker" \
    "$fixtures/libvst_audio_testplugin.so" "$fixtures/Matrix.vst3/Contents/aarch64-android/Matrix.so" \
    "$fixtures/Advanced.vst3/Contents/aarch64-android/Advanced.so"; do
    "$tool_bin/llvm-readelf" -h "$binary" | grep -q 'Machine:.*AArch64' || {
        echo "not an AArch64 binary: $binary" >&2; exit 1;
    }
    "$tool_bin/llvm-readelf" -lW "$binary" | awk '
        $1 == "LOAD" { count++; if ($NF != "0x4000") bad = 1 }
        END { exit (count == 0 || bad) }' || {
        echo "LOAD segments must all have 0x4000 alignment: $binary" >&2; exit 1;
    }
done
printf '%s\n' "$stamp_value" > "$stamp"
echo "Android vst-audio installed in $prefix (AArch64, 16 KiB LOAD alignment)."
