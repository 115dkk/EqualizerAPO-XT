#!/usr/bin/env bash
set -euo pipefail

failures=()
run_suite() {
    local log="$TMPDIR/${1##*/}.log" line
    if ! "$@" 2>&1 | tee "$log"; then
        failures+=("$1: suite and tee exit codes: ${PIPESTATUS[*]}")
    fi
    while IFS= read -r line; do
        case "$line" in
            "EngineOrchestrationTests skipped: set EAPO_XT_BRIR_DIR to a folder containing the external BRIR captures" | \
            "EngineOrchestrationTests skipped: the machine has no more than eight logical processors") ;;
            *" skipped: "*) failures+=("$1: unexpected skip: $line") ;;
        esac
    done < "$log"
}

run_suite ./build-host-engine/HybridConvTests
run_suite ./build-host-engine/EngineOrchestrationTests
run_suite ./build-host-engine/WineHostTests
run_suite ./build-host-engine/EditWireTests
run_suite ./build-host-engine/PluginFolderTests
run_suite ./build-host-engine/QuantumAdapterTests
run_suite ./build-host-session/session_core_tests
run_suite ./build-host-session/session_stats_json_test
run_suite ./build-host-session/vst_edit_core_tests
run_suite ./build-host-PortableStateTests/PortableStateTests
run_suite ./build-host-AndroidResourceTests/AndroidResourceTests Editor/Editor.qrc

if ((${#failures[@]})); then
    printf '::error::%s\n' "${failures[@]}"
    exit 1
fi
