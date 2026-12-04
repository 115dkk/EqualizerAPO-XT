// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

/** Wire format and packaged names, independent of Android/JNI for JVM tests. */
internal object VstSelfTest {
    const val workerName = "libvst_audio_worker.so"
    const val pluginName = "libvst_audio_testplugin.so"
    const val reportName = "eqapoxt-vsttest.json"
    const val privateDirectory = "plugins/selftest"

    fun refuses(state: ProcessingStatus): Boolean =
        state == ProcessingStatus.Starting || state == ProcessingStatus.On

    fun quote(value: String): String = buildString {
        append('"')
        for (character in value) {
            when {
                character == '"' || character == '\\' -> { append('\\'); append(character) }
                character.code < 0x20 -> { append("\\u"); append(character.code.toString(16).padStart(4, '0')) }
                else -> append(character)
            }
        }
        append('"')
    }

    fun failure(reason: String): String = "{\"loaded\":false,\"error\":${quote(reason)}}"
    fun windowsFailure(reason: String): String =
        "{\"error\":{\"status\":${VstEditTransfer.pluginFailed},\"message\":${quote(reason)}}}"
    const val windowsSkipped = "{\"skipped\":\"no Windows plug-in\"}"

    // The result arguments are JSON objects returned by the two native self-tests.
    fun report(worker: String, workerIsFile: Boolean, nativeResult: String, privateResult: String,
               windowsResult: String): String =
        "{\"worker\":${quote(worker)},\"workerIsFile\":$workerIsFile," +
            "\"nativeDir\":$nativeResult,\"privateDir\":$privateResult,\"windowsEdit\":$windowsResult," +
            "\"expected\":{\"latencyFrames\":1024}}"
}
