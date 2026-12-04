// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.File
import java.io.IOException

/**
 * Whether processing turns itself back on after the phone or Shizuku restarts.
 *
 * Two one-line files under the app's files folder, each written by one process only, so the
 * Editor and :processing never write the same file: the setting (the Editor's switch writes it;
 * absent means on, the expected behaviour) and the user's last wish (:processing writes it when
 * the user turns processing on or off). Processing that stopped for any other reason (Shizuku
 * went away, the phone restarted, the process died) keeps the wish, and comes back when Shizuku
 * hands its binder over again. Shizuku does that to every client when its server starts, after
 * putting the client on the temporary power allowlist, which is what lets a background process
 * start the media-playback foreground service; a BOOT_COMPLETED receiver may not (Android 15).
 */
internal object ProcessingResume {
    private const val FOLDER = "processing"
    private const val SETTING = "resume-after-restart"
    private const val WISH = "wanted-on"

    fun enabled(files: File): Boolean = read(File(File(files, FOLDER), SETTING)) != "0"
    fun setEnabled(files: File, on: Boolean) = write(File(File(files, FOLDER), SETTING), if (on) "1" else "0")
    fun wanted(files: File): Boolean = read(File(File(files, FOLDER), WISH)) == "1"
    fun setWanted(files: File, on: Boolean) = write(File(File(files, FOLDER), WISH), if (on) "1" else "0")

    /** Only from Off: a failure stays visible until the user acts, and a running session is left alone. */
    fun shouldResume(enabled: Boolean, wanted: Boolean, state: ProcessingStatus): Boolean =
        enabled && wanted && state == ProcessingStatus.Off

    private fun read(file: File): String? = try {
        if (file.isFile && file.length() <= 16) file.readText().trim() else null
    } catch (_: IOException) { null }

    private fun write(file: File, value: String) {
        val folder = requireNotNull(file.parentFile)
        if (!folder.isDirectory && !folder.mkdirs()) throw IOException("Cannot create $FOLDER folder")
        val temporary = File(folder, "${file.name}.tmp")
        temporary.writeText(value)
        if (!temporary.renameTo(file)) {
            temporary.delete()
            throw IOException("Cannot replace ${file.name}")
        }
    }
}
