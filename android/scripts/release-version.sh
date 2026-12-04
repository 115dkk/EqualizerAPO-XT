#!/usr/bin/env bash
# Prints the Android version of the checked-out commit for a release channel,
# as two lines of shell assignments:
#   EAPO_ANDROID_VERSION_CODE=<code>
#   EAPO_ANDROID_VERSION_NAME=<name>
# Editor/android.pri reads both from the environment.
#
# The code counts the commits of the checked-out history (main is linear:
# pull requests are squash-merged), times ten, plus a digit for the channel.
# A later commit therefore always gets a larger code, and a stable build of a
# commit outranks a beta of the same commit, so a phone on the beta channel
# updates to stable when stable catches up. A local build is version 1
# (android.pri), below every release.
#   beta    <MAJOR>.<MINOR>.<REVISION>-beta.<count>   code <count>1
#   stable  <MAJOR>.<MINOR>.<REVISION>                code <count>5
# version.h holds the version of the last Windows release, so a beta named
# 2.97.0-beta.1449 is built from commit 1449, after 2.97.0 was released.
#
# The count needs the whole history: a shallow clone is refused.
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <beta|stable>" >&2
    exit 2
fi
channel=$1
root=$(git rev-parse --show-toplevel)

if [[ "$(git -C "$root" rev-parse --is-shallow-repository)" != false ]]; then
    echo "$0: the checkout is shallow; the commit count needs the whole history" >&2
    exit 1
fi
count=$(git -C "$root" rev-list --count HEAD)

read_part() {
    local value
    value=$(sed -n "s/^#define $1 \([0-9][0-9]*\)\$/\1/p" "$root/version.h")
    if [[ -z "$value" ]]; then
        echo "$0: version.h has no $1" >&2
        exit 1
    fi
    echo "$value"
}
version="$(read_part MAJOR).$(read_part MINOR).$(read_part REVISION)"

case "$channel" in
    beta)   digit=1; name="$version-beta.$count" ;;
    stable) digit=5; name="$version" ;;
    *)      echo "$0: unknown channel '$channel'" >&2; exit 2 ;;
esac
code=$((count * 10 + digit))
# Android's limit for versionCode.
if (( code > 2100000000 )); then
    echo "$0: version code $code is over Android's limit" >&2
    exit 1
fi

echo "EAPO_ANDROID_VERSION_CODE=$code"
echo "EAPO_ANDROID_VERSION_NAME=$name"
