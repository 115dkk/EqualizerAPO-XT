#!/usr/bin/env bash
# Runs publish-beta.sh against a stand-in for gh and checks what it asked gh
# to do: create the prerelease under the tag the manifest names, never as
# latest, and delete the releases of the older Android betas only. Also
# checks that every script in this folder parses. No network, no token.
#   android/scripts/test-publish-beta.sh
# The stand-in answers `release list` with tag names, so the --jq filter that
# selects the Android prereleases is not exercised here.
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
for script in "$script_dir"/*.sh; do
    bash -n "$script"
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin" "$work/staged"
cat > "$work/bin/gh" <<'GH'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$GH_CALLS"
case "$1 $2" in
    "release view") [[ "$3" == "${GH_EXISTING:-}" ]] ;;
    "release list") printf '%s\n' android-v2.0.0-beta.7 android-v2.0.0-beta.9 android-v2.1.0-beta.12 ;;
    "release create"|"release delete") ;;
    *) echo "unexpected gh call: $*" >&2; exit 64 ;;
esac
GH
chmod +x "$work/bin/gh"
: > "$work/staged/EqualizerAPO-XT-android-arm64-v8a.apk"

run() {
    : > "$work/calls"
    PATH="$work/bin:$PATH" GH_CALLS="$work/calls" GH_TOKEN=unused GH_REPO=owner/repo GITHUB_SHA=0123abc \
        GITHUB_SERVER_URL=https://example.invalid GITHUB_RUN_ID=1 "$script_dir/publish-beta.sh" "$work/staged"
}
manifest() {
    printf '{"versionName": "%s", "apk": {"sha256": "00"}}\n' "$1" > "$work/staged/android-update.json"
}
fail() { echo "test-publish-beta: $*" >&2; cat "$work/calls" >&2; exit 1; }

manifest 2.1.0-beta.12
run > "$work/out"
grep -q '^release create android-v2.1.0-beta.12 .* --target 0123abc --prerelease --latest=false ' "$work/calls" \
    || fail "the prerelease was not created as expected"
[[ "$(grep -c '^release delete ' "$work/calls")" == 2 ]] || fail "expected the two older betas to be deleted"
grep -q '^release delete android-v2.0.0-beta.7 --yes$' "$work/calls" || fail "beta.7 was not deleted"
grep -q '^release delete android-v2.0.0-beta.9 --yes$' "$work/calls" || fail "beta.9 was not deleted"
if grep -q '^release delete android-v2.1.0-beta.12' "$work/calls"; then fail "the new beta deleted itself"; fi

# A release that already exists is refused before anything is created.
if GH_EXISTING=android-v2.1.0-beta.12 run > "$work/out" 2>&1; then fail "an existing release was not refused"; fi
if grep -q '^release create ' "$work/calls"; then fail "a release was created over an existing one"; fi

# A version name that is not a beta's never becomes a tag.
manifest '2.1.0'
if run > "$work/out" 2>&1; then fail "a tag without -beta.N was not refused"; fi
[[ ! -s "$work/calls" ]] || fail "gh was called for a refused tag"

echo "publish-beta.sh: 3 cases passed; every script in android/scripts parses"
