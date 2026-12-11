"""Fetch the library sources the ASTRA reviewer may read (.github/astra-review/README.md).

The review job runs this from main before Codex starts. Each archive in
reference-sources.json is taken from the job's cache or downloaded from its
publisher, checked against the pinned SHA-256, and only the listed folders
are unpacked. manifest.json then names what is there; codex_review.py puts
it in the prompt, and Codex reads the files with its commands, which have no
network. Any failure leaves the entry out with a warning and never stops the
review.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import sys
import tarfile
import tempfile
import urllib.request

DOWNLOAD_TIMEOUT_SECONDS = 120
CHUNK = 1 << 20


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as source:
        for block in iter(lambda: source.read(CHUNK), b""):
            digest.update(block)
    return digest.hexdigest()


def archive(entry, cache):
    """The archive of entry, from the cache or downloaded, with its pinned hash."""
    cache.mkdir(parents=True, exist_ok=True)
    path = cache / (entry["sha256"] + ".tar.xz")
    if path.is_file() and sha256_of(path) == entry["sha256"]:
        return path
    descriptor, temporary = tempfile.mkstemp(dir=cache, suffix=".part")
    os.close(descriptor)
    try:
        with urllib.request.urlopen(entry["url"], timeout=DOWNLOAD_TIMEOUT_SECONDS) as response, \
                open(temporary, "wb") as target:
            shutil.copyfileobj(response, target, CHUNK)
        actual = sha256_of(temporary)
        if actual != entry["sha256"]:
            raise ValueError(f"SHA-256 {actual} does not match the pinned {entry['sha256']}")
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)
    return path


def unpack(path, keep, target):
    """Unpacks the members under the archive's top folder whose path starts
    with one of keep, without that top folder. tarfile's data filter refuses
    absolute paths, links out of the target and special files."""
    prefixes = [PurePosixPath(prefix) for prefix in keep]
    target.mkdir(parents=True, exist_ok=True)
    with tarfile.open(path, "r:xz") as source:
        members = []
        for member in source.getmembers():
            parts = PurePosixPath(member.name).parts
            if len(parts) < 2:
                continue
            inner = PurePosixPath(*parts[1:])
            if not any(inner == prefix or prefix in inner.parents for prefix in prefixes):
                continue
            member.name = str(inner)
            members.append(member)
        source.extractall(target, members=members, filter="data")


def fetch(pins, cache, into):
    entries = json.loads(pins.read_text(encoding="utf-8"))
    manifest = []
    for name, entry in entries.items():
        try:
            target = into / name
            if target.exists():
                shutil.rmtree(target)
            unpack(archive(entry, cache), entry["keep"], target)
            manifest.append({"name": name, "version": entry["version"], "path": str(target.resolve()),
                             "folders": entry["keep"], "source": entry["url"], "sha256": entry["sha256"]})
            print(f"{name} {entry['version']}: unpacked into {target}")
        except Exception as error:  # A missing reference never stops the review.
            print(f"::warning::{name} was not fetched: {type(error).__name__}: {str(error)[:300]}")
    into.mkdir(parents=True, exist_ok=True)
    (into / "manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    return manifest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pins", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--into", type=Path, required=True)
    args = parser.parse_args()
    fetch(args.pins, args.cache, args.into)
    return 0


if __name__ == "__main__":
    sys.exit(main())
