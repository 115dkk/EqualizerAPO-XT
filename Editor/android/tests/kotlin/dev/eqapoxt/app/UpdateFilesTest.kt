// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.ByteArrayInputStream
import java.io.File
import java.nio.file.Files
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class UpdateFilesTest {
    @get:Rule val temporary = TemporaryFolder()
    private val content = ByteArray(200_000) { (it % 251).toByte() }
    private fun offer() = UpdateOffer(42, "2.97.0-beta.4", "beta", content.size.toLong(),
        UpdateFeed.sha256(content), "https://example.org/app.apk")
    private fun failure(reason: UpdateReason, block: () -> Unit) {
        try { block(); fail("Expected ${reason.id}") }
        catch (error: UpdateFailure) { assertEquals(reason, error.reason) }
    }

    @Test fun settingsDefaultToBetaAndAutomaticChecks() {
        val files = temporary.newFolder()
        assertEquals(UpdateFeed.Channel.Beta, UpdateSettings.channel(files))
        assertTrue(UpdateSettings.autoCheck(files))
        assertEquals(0L, UpdateSettings.lastCheck(files))
        UpdateSettings.setChannel(files, UpdateFeed.Channel.Stable)
        UpdateSettings.setAutoCheck(files, false)
        UpdateSettings.setLastCheck(files, 123456789)
        assertEquals(UpdateFeed.Channel.Stable, UpdateSettings.channel(files))
        assertFalse(UpdateSettings.autoCheck(files))
        assertEquals(123456789L, UpdateSettings.lastCheck(files))
        assertEquals(setOf("channel", "auto-check", "last-check"), File(files, "updates").list()!!.toSet())
    }

    @Test fun malformedSettingsUseDefaults() {
        val files = temporary.newFolder()
        val folder = File(files, "updates").apply { mkdirs() }
        File(folder, "channel").writeText("unknown")
        File(folder, "auto-check").writeText("x".repeat(64))
        File(folder, "last-check").writeText("-100")
        assertEquals(UpdateFeed.Channel.Beta, UpdateSettings.channel(files))
        assertTrue(UpdateSettings.autoCheck(files))
        assertEquals(0L, UpdateSettings.lastCheck(files))
    }

    @Test fun autoCheckWaitsTwentyFourHoursAndHonoursOff() {
        assertTrue(UpdateSettings.due(true, 0, 1))
        assertFalse(UpdateSettings.due(false, 0, 100000000))
        assertFalse(UpdateSettings.due(true, 1000, 86400999))
        assertTrue(UpdateSettings.due(true, 1000, 86401000))
        assertFalse(UpdateSettings.due(true, 2000, 1000))
    }

    @Test fun jsonResponsesHaveATwoMiBLimit() {
        assertEquals("{}", UpdateFiles.readJson(ByteArrayInputStream("{}".toByteArray())))
        assertEquals(UpdateFiles.JSON_LIMIT, UpdateFiles.readJson(ByteArrayInputStream(ByteArray(UpdateFiles.JSON_LIMIT) { 32 })).length)
        failure(UpdateReason.BadManifest) {
            UpdateFiles.readJson(ByteArrayInputStream(ByteArray(UpdateFiles.JSON_LIMIT + 1)))
        }
    }

    @Test fun prepareClearsOldApksAndUsesTheVersionCode() {
        val cache = temporary.newFolder()
        val folder = File(cache, "updates").apply { mkdirs() }
        File(folder, "41.apk").writeText("old")
        File(folder, "42.apk").writeText("partial")
        assertEquals(File(folder, "42.apk"), UpdateFiles.prepare(cache, offer()))
        assertTrue(folder.list()!!.isEmpty())
    }

    @Test fun insufficientSpaceIsStorageFailure() {
        failure(UpdateReason.Storage) { UpdateFiles.prepare(temporary.newFolder(), offer().copy(size = Long.MAX_VALUE - UpdateFiles.RESERVE)) }
    }

    @Test fun validDownloadIsVerifiedAndReportsProgress() {
        val file = File(temporary.newFolder(), "42.apk")
        val progress = mutableListOf<Long>()
        UpdateFiles.download(ByteArrayInputStream(content), file, offer(), UpdateCancellation(), progress::add)
        assertArrayEquals(content, Files.readAllBytes(file.toPath()))
        assertTrue(UpdateFiles.verify(file, offer()))
        assertEquals(content.size.toLong(), progress.last())
        assertTrue(progress.zipWithNext().all { (a, b) -> a <= b })
        assertTrue(progress.size < 110)
    }

    @Test fun shortOversizedAndWrongHashDownloadsAreDeleted() {
        val cases = listOf(content.copyOf(content.size - 1), content + byteArrayOf(1), content.copyOf().apply { this[0] = 99 })
        for (bytes in cases) {
            val file = File(temporary.newFolder(), "42.apk")
            failure(UpdateReason.Damaged) {
                UpdateFiles.download(ByteArrayInputStream(bytes), file, offer(), UpdateCancellation()) { }
            }
            assertFalse(file.exists())
        }
    }

    @Test fun cancellationDeletesThePartialDownload() {
        val file = File(temporary.newFolder(), "42.apk")
        val cancellation = UpdateCancellation()
        try {
            UpdateFiles.download(ByteArrayInputStream(content), file, offer(), cancellation) { cancellation.cancel() }
            fail("Expected cancellation")
        } catch (_: UpdateCancelled) { }
        assertFalse(file.exists())
    }

    @Test fun cachedFileMustStillMatchBeforeInstalling() {
        val file = File(temporary.newFolder(), "42.apk")
        assertFalse(UpdateFiles.verify(file, offer()))
        file.writeBytes(content)
        assertTrue(UpdateFiles.verify(file, offer()))
        file.writeBytes(content.copyOf().apply { this[0] = 99 })
        assertFalse(UpdateFiles.verify(file, offer()))
        file.writeText("partial")
        assertFalse(UpdateFiles.verify(file, offer()))
    }

    @Test fun unwritableDestinationIsStorageFailure() {
        val folder = temporary.newFolder()
        failure(UpdateReason.Storage) {
            UpdateFiles.download(ByteArrayInputStream(content), folder, offer(), UpdateCancellation()) { }
        }
    }
}
