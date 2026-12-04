#!/usr/bin/env bash
# Publishes a staged beta (stage-beta.sh) as a GitHub prerelease under the tag
# android-v<versionName>, then deletes the releases of the older Android betas.
#   android/scripts/publish-beta.sh <staged dir>
# with GH_TOKEN (contents: write), GH_REPO, GITHUB_SHA, GITHUB_SERVER_URL and
# GITHUB_RUN_ID set (android.yml's beta-release job).
#
# Why only the newest beta keeps a release: Velopack 1.1.1 reads the ten
# newest releases of the repository and nothing further, both in the Windows
# app's update check and in `vpk download github` when CI builds the Windows
# delta packages (GithubSource, per_page=10&page=1). Betas piling up between
# two Windows releases would push the Windows releases out of that window.
# The older betas' tags stay, so every published beta can still be found.
#
# The prerelease is never marked latest: the Windows installer and its gate
# read /releases/latest. The tag does not match v[0-9]*, which
# Bump-Version.ps1 and the release notes take for Windows releases.
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <staged dir>" >&2
    exit 2
fi
dir=$1
apk="$dir/EqualizerAPO-XT-android-arm64-v8a.apk"
manifest="$dir/android-update.json"
test -f "$apk"
test -f "$manifest"
name=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["versionName"])' "$manifest")
sha=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["apk"]["sha256"])' "$manifest")
tag="android-v$name"
if [[ ! "$tag" =~ ^android-v[0-9]+\.[0-9]+\.[0-9]+-beta\.[0-9]+$ ]]; then
    echo "$0: refusing the tag '$tag'" >&2
    exit 1
fi
if gh release view "$tag" > /dev/null 2>&1; then
    echo "$0: a release $tag already exists" >&2
    exit 1
fi

notes=$(mktemp)
trap 'rm -f "$notes"' EXIT
cat > "$notes" <<EOF
A beta of EqualizerAPO-XT for Android (arm64-v8a, Android 13 or newer). It is
published apart from the Windows releases while the Android version is tested.

**First install:** download \`EqualizerAPO-XT-android-arm64-v8a.apk\` on the
phone and open it. Android asks once whether the browser or file manager may
install apps. Capturing what other apps play needs
[Shizuku](https://shizuku.rikka.app/) running.

**Updates:** after the first install the app finds and installs newer betas
itself; there is nothing more to download here.

SHA-256 of the APK: \`$sha\`

Built from $GITHUB_SERVER_URL/$GH_REPO/commit/$GITHUB_SHA by
$GITHUB_SERVER_URL/$GH_REPO/actions/runs/$GITHUB_RUN_ID.
EOF

gh release create "$tag" "$apk" "$manifest" \
    --target "$GITHUB_SHA" --prerelease --latest=false \
    --title "EqualizerAPO-XT for Android $name (beta)" --notes-file "$notes"

# Only prereleases under android-v are touched, and only their releases.
gh release list --limit 100 --json tagName,isPrerelease \
    --jq '.[] | select(.isPrerelease and (.tagName | startswith("android-v"))) | .tagName' |
while read -r old; do
    if [[ "$old" != "$tag" ]]; then
        echo "Deleting the release of the older beta $old (the tag stays)"
        gh release delete "$old" --yes
    fi
done
