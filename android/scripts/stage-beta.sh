#!/usr/bin/env bash
# Puts a signed beta APK and the update manifest the app reads into a folder,
# under the names the prerelease carries:
#   EqualizerAPO-XT-android-arm64-v8a.apk
#   android-update.json
#   android/scripts/stage-beta.sh <signed apk> <out dir>
# with EAPO_ANDROID_VERSION_CODE, EAPO_ANDROID_VERSION_NAME (release-version.sh)
# and GITHUB_SHA set.
#
# android-update.json, schema 1:
#   { "schema": 1, "channel": "beta", "versionCode": 14491,
#     "versionName": "2.97.0-beta.1449", "commit": "<sha>", "minSdk": 33,
#     "apk": { "name": "...apk", "size": <bytes>, "sha256": "<hex>" } }
# The app compares versionCode with its own, downloads the APK the manifest
# names from the same release and checks its size and SHA-256 before it hands
# it to the installer. A stable release would carry the same file with
# "channel": "stable".
# None of the names may look like a Windows release asset (releases.*.json,
# *-Setup.exe, *.nupkg): the Velopack feed and the installer match those.
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "usage: $0 <signed apk> <out dir>" >&2
    exit 2
fi
apk=$1
out=$2
name=EqualizerAPO-XT-android-arm64-v8a.apk
mkdir -p "$out"
cp "$apk" "$out/$name"
size=$(stat -c %s "$out/$name")
sha=$(sha256sum "$out/$name" | cut -d' ' -f1)
python3 - "$out/android-update.json" "$name" "$size" "$sha" <<'EOF'
import json, os, sys
path, name, size, sha = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
manifest = {
    "schema": 1,
    "channel": "beta",
    "versionCode": int(os.environ["EAPO_ANDROID_VERSION_CODE"]),
    "versionName": os.environ["EAPO_ANDROID_VERSION_NAME"],
    "commit": os.environ["GITHUB_SHA"],
    "minSdk": 33,
    "apk": {"name": name, "size": size, "sha256": sha},
}
with open(path, "w") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
EOF
cat "$out/android-update.json"
