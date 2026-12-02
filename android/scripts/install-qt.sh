#!/usr/bin/env bash
# Installs the Qt that android/qt.lock pins, for building the Android Editor:
#   deps/qt/android/arm64-v8a   Qt for Android
#   deps/qt/host/<machine>      the host Qt whose tools (qmake, moc, uic, rcc,
#                               androiddeployqt) run on this machine
# lrelease and lupdate are unpacked too, but the x86_64 builds of both and the
# aarch64 lupdate load Qt's QML library, which is not among the pinned
# archives; the .qm files are committed, so the Android build does not need them.
# Every archive is checked against its SHA-256 before it is unpacked. Rerunning
# does nothing while the installation matches the pins and this script.
#
# Build with:
#   deps/qt/host/<machine>/bin/qmake6 \
#       -qtconf <absolute path>/deps/qt/android/arm64-v8a/bin/target_qt.conf ...
# with ANDROID_SDK_ROOT and ANDROID_NDK_ROOT set: the kit's own defaults for
# those two name the machine Qt was built on.
set -euo pipefail

if [[ $# -ne 0 ]]; then
    echo "usage: $0" >&2
    exit 2
fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/../.." && pwd)
# shellcheck source=../qt.lock
. "$root/android/qt.lock"

machine=$(uname -m)
case "$machine" in
    x86_64) host_package=$QT_HOST_X86_64_PACKAGE; host_archives=$QT_HOST_X86_64_ARCHIVES ;;
    aarch64) host_package=$QT_HOST_AARCH64_PACKAGE; host_archives=$QT_HOST_AARCH64_ARCHIVES ;;
    *) echo "unsupported host architecture: $machine" >&2; exit 2 ;;
esac
command -v 7z > /dev/null || { echo "7z is required to unpack the Qt archives (package p7zip-full)" >&2; exit 1; }

prefix="$root/deps/qt"
host="$prefix/host/$machine"
android="$prefix/android/arm64-v8a"
cache=${EAPO_QT_DOWNLOADS:-$root/deps/downloads/qt}
# Where the Android kit finds the host Qt, relative to its bin directory.
host_from_bin="../../../host/$machine"

stamp="$prefix/.eapo-qt-stamp-$machine"
stamp_value=$({ cat "$root/android/qt.lock" "${BASH_SOURCE[0]}"; echo "machine=$machine"; } | sha256sum | cut -d' ' -f1)
if [[ "${EAPO_DEPS_FORCE:-0}" != 1 && -f "$stamp" && "$(cat "$stamp")" == "$stamp_value" ]]; then
    echo "Qt $QT_VERSION in $prefix is up to date."
    exit 0
fi
rm -f "$stamp"
rm -rf "$host" "$android"
mkdir -p "$cache" "$host" "$android"

# install <repository package path> <destination> <'sha256  name' lines>
install() {
    local package=$1 destination=$2 archives=$3 expected name archive actual
    while read -r expected name; do
        [[ -n "$expected" ]] || continue
        archive="$cache/$name"
        if [[ ! -f "$archive" ]]; then
            curl --fail --location --retry 3 --user-agent 'EqualizerAPO-XT-dependency-fetcher' \
                --output "$archive.part" "$QT_REPOSITORY/$package/$QT_BUILD$name"
            mv "$archive.part" "$archive"
        fi
        actual=$(sha256sum "$archive" | cut -d' ' -f1)
        if [[ "$actual" != "$expected" ]]; then
            echo "SHA-256 mismatch for $name" >&2
            echo "expected: $expected" >&2
            echo "actual:   $actual" >&2
            exit 1
        fi
        7z x -y -bd -o"$destination" "$archive" > /dev/null
    done <<< "$archives"
}

install "$host_package" "$host" "$host_archives"
install "$QT_ANDROID_PACKAGE" "$android" "$QT_ANDROID_ARCHIVES"

# What the Qt online installer does after unpacking. The ICU archive unpacks
# beside lib/, where the host tools do not look for it.
mv "$host"/libicu* "$host/lib/"

# The Android kit was built on macOS: its configuration names that machine's
# host Qt and a macOS NDK. HostData is relative to HostPrefix.
sed -i -e "s|^HostPrefix=.*|HostPrefix=$host_from_bin|" \
       -e 's|^HostData=.*|HostData=../../android/arm64-v8a|' \
       -e 's|^HostSpec=.*|HostSpec=linux-g++|' "$android/bin/target_qt.conf"
for wrapper in qmake qmake6 qtpaths qtpaths6; do
    [[ -f "$android/bin/$wrapper" ]] || continue
    sed -i "s|/Users/qt/work/install/bin/|\"\$script_dir_path\"/$host_from_bin/bin/|" "$android/bin/$wrapper"
done
sed -i 's|^DEFAULT_ANDROID_NDK_HOST = .*|DEFAULT_ANDROID_NDK_HOST = linux-x86_64|' "$android/mkspecs/qdevice.pri"

# A respun archive could lay these files out differently and leave the edits
# above without effect; then the first build would fail far from the cause.
grep -Fxq "HostPrefix=$host_from_bin" "$android/bin/target_qt.conf" || {
    echo "target_qt.conf was not pointed at the host Qt" >&2; exit 1;
}
if grep -Fq '/Users/qt/' "$android/bin/qmake" "$android/bin/target_qt.conf"; then
    echo "the Android kit still names the machine Qt was built on" >&2
    exit 1
fi
query() { "$host/bin/qmake6" -qtconf "$android/bin/target_qt.conf" -query "$1"; }
[[ "$(query QT_VERSION)" == "$QT_VERSION" ]] || { echo "qmake does not report Qt $QT_VERSION" >&2; exit 1; }
[[ "$(query QMAKE_XSPEC)" == android-clang ]] || { echo "qmake does not target android-clang" >&2; exit 1; }
# Run the host tools the build calls, so a missing shared library shows here
# and not in the middle of a build. androiddeployqt has no option that only
# reports and succeeds; a program the loader cannot start exits with 126 or 127.
for tool in moc rcc uic; do
    "$host/libexec/$tool" --version > /dev/null || { echo "the host Qt's $tool does not run" >&2; exit 1; }
done
status=0
"$host/bin/androiddeployqt" --help > /dev/null 2>&1 || status=$?
if [[ $status -eq 126 || $status -eq 127 ]]; then
    echo "the host Qt's androiddeployqt does not run" >&2
    exit 1
fi

printf '%s\n' "$stamp_value" > "$stamp"
echo "Qt $QT_VERSION installed: host tools in $host, Qt for Android in $android."
