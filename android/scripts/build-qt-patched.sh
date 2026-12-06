#!/usr/bin/env bash
# Rebuilds QtGui for Android from the Qt source android/qt.lock pins, with the
# patches in android/qt-patches applied, and puts it in place of the
# libQt6Gui_arm64-v8a.so that install-qt.sh unpacked into
# deps/qt/android/arm64-v8a. Each patch says what it changes and what it
# measured. Only QtGui is rebuilt; every other library of the kit stays as Qt
# built it.
#
# The build repeats the configuration the kit records in config_qtbase.opt,
# less what does not reach QtGui (debug info, OpenSSL for QtNetwork, SBOMs,
# the compiler launcher). waylandscanner is turned off because the machine
# that built the kit had no wayland-scanner, and a build machine that has one
# would otherwise record the host tool in qtgui-config.h; it does nothing in
# an Android library. Two checks hold the new library to the kit's before
# it is installed:
#   - the feature headers of QtCore and QtGui, public and private, are the
#     kit's, so the private classes the kit's QtWidgets uses lay out alike;
#   - the library exports exactly the symbols the kit's library exports.
#
# Needs install-qt.sh to have run, ANDROID_NDK_ROOT naming the NDK the kit was
# built with (QT_ANDROID_NDK_REVISION), ANDROID_SDK_ROOT, cmake, ninja and
# patch. Rerunning does nothing while the installed library matches the pins,
# the patches and this script; install-qt.sh unpacking the kit again removes
# the stamp, and this script then rebuilds.
set -euo pipefail

if [[ $# -ne 0 ]]; then
    echo "usage: $0" >&2
    exit 2
fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/../.." && pwd)
# shellcheck source=../qt.lock
. "$root/android/qt.lock"

: "${ANDROID_NDK_ROOT:?set ANDROID_NDK_ROOT to the NDK the kit was built with}"
: "${ANDROID_SDK_ROOT:?set ANDROID_SDK_ROOT}"
for tool in cmake ninja patch; do
    command -v "$tool" > /dev/null || { echo "$tool is required" >&2; exit 1; }
done

kit="$root/deps/qt/android/arm64-v8a"
host="$root/deps/qt/host/$(uname -m)"
lib_name=libQt6Gui_arm64-v8a.so
lib="$kit/lib/$lib_name"
stamp="$kit/.eapo-qtgui-stamp"
# The library Qt built, kept for the checks and for the next rebuild.
original="$kit/.eapo-qtgui-original/$lib_name"
patches=("$root"/android/qt-patches/*.patch)
cache=${EAPO_QT_DOWNLOADS:-$root/deps/downloads/qt}
work=${EAPO_QTGUI_WORK:-${RUNNER_TEMP:-/tmp}/eapo-qtgui}
nm="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm"

[[ -f "$lib" && -x "$host/bin/qmake6" ]] || { echo "run android/scripts/install-qt.sh first" >&2; exit 1; }
ndk_revision=$(sed -n 's/^Pkg.Revision = //p' "$ANDROID_NDK_ROOT/source.properties")
if [[ "$ndk_revision" != "$QT_ANDROID_NDK_REVISION" ]]; then
    echo "the kit was built with NDK $QT_ANDROID_NDK_REVISION; ANDROID_NDK_ROOT is $ndk_revision" >&2
    exit 1
fi

stamp_value=$({ cat "$root/android/qt.lock" "${BASH_SOURCE[0]}" "${patches[@]}"; echo "ndk=$ndk_revision"; } \
    | sha256sum | cut -d' ' -f1)
lib_sha=$(sha256sum "$lib" | cut -d' ' -f1)
if [[ "${EAPO_DEPS_FORCE:-0}" != 1 && -f "$stamp" && "$(cat "$stamp")" == "$stamp_value $lib_sha" ]]; then
    echo "The patched $lib_name in $kit is up to date."
    exit 0
fi
if [[ ! -f "$original" ]]; then
    if [[ "$lib_sha" != "$QT_ANDROID_GUI_SHA256" ]]; then
        echo "$lib is not the library Qt built; rerun install-qt.sh with EAPO_DEPS_FORCE=1" >&2
        exit 1
    fi
    mkdir -p "${original%/*}"
    cp "$lib" "$original"
fi
if [[ "$(sha256sum "$original" | cut -d' ' -f1)" != "$QT_ANDROID_GUI_SHA256" ]]; then
    echo "$original is not the library Qt built; rerun install-qt.sh with EAPO_DEPS_FORCE=1" >&2
    exit 1
fi
rm -f "$stamp"

source_archive="$cache/${QT_SOURCE_URL##*/}"
mkdir -p "$cache"
if [[ ! -f "$source_archive" ]]; then
    curl --fail --location --retry 3 --user-agent 'EqualizerAPO-XT-dependency-fetcher' \
        --output "$source_archive.part" "$QT_SOURCE_URL"
    mv "$source_archive.part" "$source_archive"
fi
actual=$(sha256sum "$source_archive" | cut -d' ' -f1)
if [[ "$actual" != "$QT_SOURCE_SHA256" ]]; then
    echo "SHA-256 mismatch for ${source_archive##*/}" >&2
    echo "expected: $QT_SOURCE_SHA256" >&2
    echo "actual:   $actual" >&2
    exit 1
fi

rm -rf "$work"
mkdir -p "$work/build"
tar -xf "$source_archive" -C "$work"
src="$work/qtbase-everywhere-src-$QT_VERSION"
for patch_file in "${patches[@]}"; do
    echo "Applying ${patch_file##*/}"
    patch -d "$src" -p1 --forward --fuzz=0 --no-backup-if-mismatch < "$patch_file"
done
# QtGui needs none of Qt's jars, yet configuring each jar runs Gradle and
# checks its offline cache. A jar without its Gradle settings falls back to
# javac, which only that jar's own target runs, so configure then needs no
# more than a JDK and an SDK platform, and the Gui target builds no jar.
find "$src/src" -path '*/android/jar/settings.gradle' -delete

(
    cd "$work/build"
    "$src/configure" -prefix "$work/install" -release -nomake examples -nomake tests \
        -qpa 'android;offscreen' -android-ndk "$ANDROID_NDK_ROOT" -android-sdk "$ANDROID_SDK_ROOT" \
        -android-abis arm64-v8a -qt-host-path "$host" -- -G Ninja -DQT_BUILD_TESTS=OFF \
        -DFEATURE_waylandscanner=OFF \
        > "$work/configure.log" 2>&1 || { tail -n 60 "$work/configure.log" >&2; exit 1; }
    cmake --build . --parallel --target Gui
)

# The kit's library carries no static symbol table; neither does this one
# (about 6 MB less in the APK). The exported symbols stay.
built="$work/$lib_name"
"$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-all \
    -o "$built" "$work/build/lib/$lib_name"
status=0
# same_file <kit file> <built file>
same_file() {
    if ! cmp -s "$1" "$2"; then
        echo "::error::${2#"$work/build/"} differs from the kit's ${1#"$kit/"}" >&2
        diff "$1" "$2" >&2 || true
        status=1
    fi
}
same_file "$kit/include/QtCore/qtcore-config.h" "$work/build/src/corelib/qtcore-config.h"
same_file "$kit/include/QtCore/$QT_VERSION/QtCore/private/qtcore-config_p.h" "$work/build/src/corelib/qtcore-config_p.h"
same_file "$kit/include/QtGui/qtgui-config.h" "$work/build/src/gui/qtgui-config.h"
same_file "$kit/include/QtGui/$QT_VERSION/QtGui/private/qtgui-config_p.h" "$work/build/src/gui/qtgui-config_p.h"
exports() { "$nm" -D --defined-only --format=just-symbols "$1" | LC_ALL=C sort; }
if ! diff <(exports "$original") <(exports "$built") > "$work/exports.diff"; then
    echo "::error::the rebuilt $lib_name does not export what the kit's exports" >&2
    head -n 40 "$work/exports.diff" >&2
    status=1
fi
if cmp -s "$original" "$built"; then
    echo "::error::the rebuilt $lib_name is the kit's: the patches changed nothing" >&2
    status=1
fi
[[ $status -eq 0 ]] || exit 1

cp "$built" "$lib"
printf '%s %s\n' "$stamp_value" "$(sha256sum "$lib" | cut -d' ' -f1)" > "$stamp"
rm -rf "$work"
echo "Installed $lib_name built from Qt $QT_VERSION with ${#patches[@]} patches."
