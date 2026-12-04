// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.File
import java.nio.file.Files
import org.junit.Assert.*
import org.junit.Test

class ProcessingResumeTest {
    private fun folder(): File = Files.createTempDirectory("resume").toFile()

    @Test fun theSettingIsOnUntilTurnedOff() {
        val files = folder()
        assertTrue(ProcessingResume.enabled(files))
        ProcessingResume.setEnabled(files, false)
        assertFalse(ProcessingResume.enabled(files))
        ProcessingResume.setEnabled(files, true)
        assertTrue(ProcessingResume.enabled(files))
    }

    @Test fun theWishIsOffUntilTheUserTurnsProcessingOn() {
        val files = folder()
        assertFalse(ProcessingResume.wanted(files))
        ProcessingResume.setWanted(files, true)
        assertTrue(ProcessingResume.wanted(files))
        ProcessingResume.setWanted(files, false)
        assertFalse(ProcessingResume.wanted(files))
    }

    @Test fun aDamagedFileReadsAsTheDefault() {
        val files = folder()
        val processing = File(files, "processing").apply { mkdirs() }
        File(processing, "resume-after-restart").writeText("x".repeat(64))
        File(processing, "wanted-on").writeText("yes")
        assertTrue(ProcessingResume.enabled(files))
        assertFalse(ProcessingResume.wanted(files))
    }

    @Test fun theTwoValuesLiveInSeparateFiles() {
        // The Editor writes one and :processing the other; neither may overwrite the other's.
        val files = folder()
        ProcessingResume.setEnabled(files, false)
        ProcessingResume.setWanted(files, true)
        assertFalse(ProcessingResume.enabled(files))
        assertTrue(ProcessingResume.wanted(files))
        assertEquals(setOf("resume-after-restart", "wanted-on"), File(files, "processing").list()!!.toSet())
    }

    @Test fun resumesOnlyFromOffWhenWantedAndAllowed() {
        for (state in ProcessingStatus.entries) {
            assertEquals(state == ProcessingStatus.Off, ProcessingResume.shouldResume(true, true, state))
            assertFalse(ProcessingResume.shouldResume(false, true, state))
            assertFalse(ProcessingResume.shouldResume(true, false, state))
        }
    }
}
