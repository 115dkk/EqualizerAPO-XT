// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class ProcessingBridgeTest {
    @Test fun statusNamesMustMatchAndroidProcessingControl() {
        // Update the C++ name mapping whenever this contract changes.
        assertEquals(listOf("Off", "ShizukuMissing", "ShizukuNotRunning", "ShizukuPermissionNeeded", "Starting", "On", "Failed"),
            ProcessingStatus.entries.map { it.name })
    }

    @Test fun onlyFailuresExposeDetails() {
        for (state in ProcessingStatus.entries.filter { it != ProcessingStatus.Failed })
            assertEquals("", processingBridgeDetail(state, "internal diagnostics\nstack trace"))
    }

    @Test fun failureShowsOnlyTheTrimmedFirstLine() {
        for (newline in listOf("\n", "\r\n", "\r"))
            assertEquals("Capture failed", processingBridgeDetail(ProcessingStatus.Failed, "  Capture failed \t${newline}at service"))
        assertEquals("", processingBridgeDetail(ProcessingStatus.Failed, ""))
        assertEquals("", processingBridgeDetail(ProcessingStatus.Failed, " \nsecond line"))
    }

    @Test fun failureIsLimitedToTwoHundredCharactersAfterTrimming() {
        for (length in listOf(199, 200, 201, 1000)) {
            val reason = "x".repeat(length)
            assertEquals(reason.take(200), processingBridgeDetail(ProcessingStatus.Failed, "  $reason  \nat service"))
        }
    }
}
