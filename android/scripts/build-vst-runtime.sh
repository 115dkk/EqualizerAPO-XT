#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/../.." && pwd)
# Builds the runtime for Linux and Windows VST plug-ins on Ubuntu 24.04 ARM64
# from the inputs android/runtime/runtime.lock.json pins. See --help.
exec python3 -I "$root/android/runtime/build.py" "$@"
