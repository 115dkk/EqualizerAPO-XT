// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class VstSelfTestTest {
    @Test fun packagedNamesAndPrivateDirectoryAreStable() {
        assertEquals("libvst_audio_worker.so", VstSelfTest.workerName)
        assertEquals("libvst_audio_testplugin.so", VstSelfTest.pluginName)
        assertEquals("eqapoxt-vsttest.json", VstSelfTest.reportName)
        assertEquals("plugins/selftest", VstSelfTest.privateDirectory)
    }

    @Test fun refusesBothStartingAndRunningSessions() {
        for (state in ProcessingStatus.entries)
            assertEquals(state in setOf(ProcessingStatus.Starting, ProcessingStatus.On), VstSelfTest.refuses(state))
    }

    @Test fun wrapperPreservesBothResultsIncludingPrivateLoadFailure() {
        val native = "{\"loaded\":true,\"latencyFrames\":1024,\"impulseAtLatency\":true,\"error\":\"\"}"
        val privateResult = VstSelfTest.failure("Private plug-in was refused")
        val windows = "{\"opened\":true,\"parameters\":3}"
        assertEquals("{\"worker\":\"/native/libvst_audio_worker.so\",\"workerIsFile\":true," +
            "\"nativeDir\":$native,\"privateDir\":$privateResult,\"windowsEdit\":$windows," +
            "\"expected\":{\"latencyFrames\":1024}}",
            VstSelfTest.report("/native/libvst_audio_worker.so", true, native, privateResult, windows))
    }

    @Test fun wrapperRecordsMissingWorkerAndEscapesItsPath() {
        val failure = VstSelfTest.failure("No worker")
        assertEquals("{\"worker\":\"/a\\\"b\\\\c\\u000a\",\"workerIsFile\":false," +
            "\"nativeDir\":$failure,\"privateDir\":$failure,\"windowsEdit\":${VstSelfTest.windowsSkipped}," +
            "\"expected\":{\"latencyFrames\":1024}}",
            VstSelfTest.report("/a\"b\\c\n", false, failure, failure, VstSelfTest.windowsSkipped))
    }

    @Test fun windowsResultHasStableSkippedAndFailureObjects() {
        assertEquals("{\"skipped\":\"no Windows plug-in\"}", VstSelfTest.windowsSkipped)
        assertEquals("{\"error\":{\"status\":3,\"message\":\"timed out\"}}",
            VstSelfTest.windowsFailure("timed out"))
    }

    @Test fun jsonStringsEscapeEveryControlCharacterAndKeepUnicode() {
        for (code in 0..31)
            assertEquals("\"\\u${code.toString(16).padStart(4, '0')}\"", VstSelfTest.quote(code.toChar().toString()))
        assertEquals("\"\\\"\\\\한글\"", VstSelfTest.quote("\"\\한글"))
        assertEquals("{\"loaded\":false,\"error\":\"a\\u000db\\u0009c\"}", VstSelfTest.failure("a\rb\tc"))
    }
}
