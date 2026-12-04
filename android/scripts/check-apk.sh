#!/usr/bin/env bash
# Checks an Editor APK the way installing it would otherwise find out late:
# the wrong package or API levels, a library missing from the package, a
# library a device with 16 KiB pages refuses to load, or a VST runtime that is
# not the one the runtime job built.
#   android/scripts/check-apk.sh <apk>
# Run from the repository root after the APK build, with ANDROID_HOME,
# ANDROID_BUILD_TOOLS_REVISION, ANDROID_NDK_ROOT and ANDROID_ABI set and the
# runtime in build-vst-runtime/run (android.yml's editor job).
#
# A release APK is checked further when these are set:
#   EAPO_EXPECT_VERSION_CODE, EAPO_EXPECT_VERSION_NAME  what it must declare
#   EAPO_EXPECT_SIGNER_SHA256  the SHA-256 of the one certificate it must be
#                              signed with (lowercase hex, no colons)
# and it must not be debuggable.
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <apk>" >&2
    exit 2
fi
apk=$1
tools="$ANDROID_HOME/build-tools/$ANDROID_BUILD_TOOLS_REVISION"
llvm="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64"
readelf="$llvm/bin/llvm-readelf"
# What the platform itself provides at the APK's minimum API level: the
# libraries the NDK has stubs for (arm64-v8a is the one ABI here).
min_sdk=33
platform="$llvm/sysroot/usr/lib/aarch64-linux-android/$min_sdk"
test -f "$apk"
test -f "$platform/libc.so"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"$tools/aapt2" dump badging "$apk" > "$work/badging.txt"
status=0
expected=("package: name='dev.eqapoxt.app'" "minSdkVersion:'$min_sdk'" "targetSdkVersion:'36'" "native-code: 'arm64-v8a'")
if [[ -n "${EAPO_EXPECT_VERSION_CODE:-}" ]]; then
    expected+=("versionCode='$EAPO_EXPECT_VERSION_CODE'" "versionName='$EAPO_EXPECT_VERSION_NAME'")
fi
for line in "${expected[@]}"; do
    if ! grep -Fq "$line" "$work/badging.txt"; then
        echo "::error::the APK does not declare $line"; status=1
    fi
done
if [[ -n "${EAPO_EXPECT_SIGNER_SHA256:-}" ]]; then
    if grep -q '^application-debuggable' "$work/badging.txt"; then
        echo "::error::the release APK is debuggable"; status=1
    fi
    "$tools/apksigner" verify --print-certs "$apk" > "$work/certs.txt"
    signers=$(grep -c '^Signer #[0-9]* certificate SHA-256 digest:' "$work/certs.txt" || true)
    digest=$(sed -n 's/^Signer #1 certificate SHA-256 digest: //p' "$work/certs.txt")
    if [[ "$signers" != 1 || "$digest" != "$EAPO_EXPECT_SIGNER_SHA256" ]]; then
        echo "::error::the release APK is not signed with the release key alone"; status=1
    fi
fi
# Libraries stored uncompressed must sit on 16 KiB boundaries.
if ! "$tools/zipalign" -c -P 16 4 "$apk"; then
    echo "::error::the APK is not aligned for 16 KiB pages"; status=1
fi
unpacked="$work/apk"
mkdir "$unpacked"
unzip -q "$apk" 'lib/*' -d "$unpacked"
# libvst_audio_worker.so is the worker executable under a library's name, the
# only form in which the installer extracts it to where the app may execute
# it. The same holds for the VST runtime's GNU loader (libvst_rtld.so) and its
# two launchers.
for name in "libEditor_$ANDROID_ABI.so" libeapoxt_engine.so libeapoxt_session.so libc++_shared.so \
    libvst_audio_ffi.so libvst_audio_worker.so libvst_audio_testplugin.so \
    libvst_rtld.so libvst_wine.so libvst_wineserver.so; do
    if [[ ! -f "$unpacked/lib/$ANDROID_ABI/$name" ]]; then
        echo "::error::$name is not in the APK"; status=1
    fi
done
# The loader must be the runtime job's file byte for byte: packaging that
# stripped or rewrote it would break every Linux and Windows plug-in and
# nothing before a device run would say so.
if ! cmp -s "$unpacked/lib/$ANDROID_ABI/libvst_rtld.so" build-vst-runtime/run/native/libvst_rtld.so; then
    echo "::error::libvst_rtld.so in the APK differs from the built loader"; status=1
fi
# The runtime archive is stored as it is (it is compressed inside) and is the
# one its name file says.
unzip -q "$apk" 'assets/vst-runtime.*' -d "$unpacked"
if [[ "$(sha256sum "$unpacked/assets/vst-runtime.zip" | cut -d' ' -f1)" != "$(cat "$unpacked/assets/vst-runtime.sha256")" ]] \
    || ! cmp -s "$unpacked/assets/vst-runtime.zip" build-vst-runtime/run/runtime.zip \
    || ! cmp -s "$unpacked/assets/vst-runtime.size" build-vst-runtime/run/runtime.size; then
    echo "::error::the VST runtime in the APK is not the built one"; status=1
fi
if ! unzip -v "$apk" assets/vst-runtime.zip | grep -q ' Stored '; then
    echo "::error::the VST runtime is compressed a second time in the APK"; status=1
fi
ls -l "$apk"
for file in "$unpacked/lib/$ANDROID_ABI"/*.so; do
    if ! "$readelf" -hW "$file" | grep -Eq 'Machine: +AArch64'; then
        echo "::error::${file##*/} is not an AArch64 object"; status=1
    fi
    # glibc links its loader for 64 KiB pages, which a device with 16 KiB
    # pages maps as well; everything else is linked for 16 KiB.
    align=0x4000
    if [[ "${file##*/}" == libvst_rtld.so ]]; then align=0x10000; fi
    if ! "$readelf" -lW "$file" | awk -v align="$align" '$1 == "LOAD" { seen = 1; if ($NF != align) bad = 1 } END { exit (seen && !bad) ? 0 : 1 }'; then
        echo "::error::${file##*/} has a LOAD segment that is not aligned to $align"; status=1
    fi
    if "$readelf" -dW "$file" | grep -q 'TEXTREL'; then
        echo "::error::${file##*/} has text relocations"; status=1
    fi
    # A library that needs one the package leaves out fails at the first
    # System.loadLibrary on a device and nowhere before it.
    while read -r needed; do
        if [[ ! -f "$unpacked/lib/$ANDROID_ABI/$needed" && ! -f "$platform/$needed" ]]; then
            echo "::error::${file##*/} needs $needed, which is neither in the APK nor a platform library"; status=1
        fi
    done < <("$readelf" -dW "$file" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
done
exit "$status"
