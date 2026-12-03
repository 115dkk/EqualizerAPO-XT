// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

/** One session per process. Start/stop on a control dispatcher, not the UI thread.
 * The producer must keep the shared file size fixed until nativeStop returns.
 * The descriptor is duplicated; the caller still owns the descriptor it passes.
 * Exclude the app UID from the capture policy before starting output.
 */
object NativeSession {
    init {
        System.loadLibrary("eapoxt_session")
    }

    fun ensureLoaded() = Unit

    /** A public NDK API duplicates SharedMemory without hidden Java fd access.
     * The caller owns the returned fd and must close it after nativeStart duplicates it.
     */
    external fun nativeDupRingFd(memory: android.os.SharedMemory): Int

    external fun nativeStart(
        ringFd: Int,
        configDir: String,
        wisdomDir: String,
        capturePeriodFrames: Int = 480,
    ): Long

    external fun nativeStop(handle: Long)
    external fun nativeSetBypass(handle: Long, bypass: Boolean)
    external fun nativeStats(handle: Long): String
    external fun nativeLastError(): String
    external fun nativeVstSelfTest(pluginPath: String, scratchDir: String): String
}
