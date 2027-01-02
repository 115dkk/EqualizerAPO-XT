#!/usr/bin/env bash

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
