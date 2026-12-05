// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.security.MessageDigest

internal class UpdateCancelled : IOException()
internal class UpdateCancellation {
    @Volatile private var cancelled = false
    @Volatile var connection: HttpURLConnection? = null
    fun cancel() { cancelled = true; connection?.disconnect() }
    fun check() { if (cancelled) throw UpdateCancelled() }
}

/** Only the UI process writes these small, atomically replaced settings files. */
internal object UpdateSettings {
    fun channel(files: File): UpdateFeed.Channel =
        if (read(files, "channel") == "stable") UpdateFeed.Channel.Stable else UpdateFeed.Channel.Beta
    fun setChannel(files: File, channel: UpdateFeed.Channel) = write(files, "channel", channel.id)
    fun autoCheck(files: File): Boolean = read(files, "auto-check") != "0"
    fun setAutoCheck(files: File, on: Boolean) = write(files, "auto-check", if (on) "1" else "0")
    fun lastCheck(files: File): Long = read(files, "last-check")?.toLongOrNull()?.coerceAtLeast(0) ?: 0
    fun setLastCheck(files: File, time: Long) = write(files, "last-check", time.toString())
    fun due(on: Boolean, last: Long, now: Long): Boolean = on && (last == 0L || now - last >= 86_400_000L)

    private fun read(files: File, name: String): String? = try {
        val file = File(File(files, "updates"), name)
        if (file.isFile && file.length() <= 32) file.readText().trim() else null
    } catch (_: IOException) { null }

    private fun write(files: File, name: String, value: String) {
        val folder = File(files, "updates")
        if (!folder.isDirectory && !folder.mkdirs()) throw IOException("Cannot create updates folder")
        val temporary = File(folder, "$name.tmp")
        temporary.writeText(value)
        if (!temporary.renameTo(File(folder, name))) {
            temporary.delete()
            throw IOException("Cannot replace update setting")
        }
    }
}

internal object UpdateFiles {
    const val RESERVE = 16L * 1024 * 1024
    const val JSON_LIMIT = 2 * 1024 * 1024

    fun readJson(input: InputStream): String {
        val output = ByteArrayOutputStream()
        val buffer = ByteArray(8192)
        while (true) {
            // Read at most one extra byte, solely to detect an oversized response.
            val count = input.read(buffer, 0, minOf(buffer.size, JSON_LIMIT + 1 - output.size()))
            if (count < 0) break
            if (output.size() + count > JSON_LIMIT) UpdateFeed.badManifest()
            output.write(buffer, 0, count)
        }
        return output.toString(Charsets.UTF_8.name())
    }

    // This is a disposable cache download, not a request to evict other apps' caches.
    // Require currently free space plus the reserve rather than potentially allocatable space.
    @Suppress("UsableSpace")
    fun prepare(cache: File, offer: UpdateOffer): File = storage {
        val folder = File(cache, "updates")
        if (!folder.isDirectory && !folder.mkdirs()) throw IOException("Cannot create update cache")
        val files = folder.listFiles() ?: throw IOException("Cannot list update cache")
        for (file in files) if (!file.delete()) throw IOException("Cannot clear update cache")
        if (offer.size > folder.usableSpace - RESERVE) throw UpdateFailure(UpdateReason.Storage)
        File(folder, "${offer.versionCode}.apk")
    }

    /** Hash the same bytes that are written; never announce Ready for a partial file. */
    fun download(input: InputStream, file: File, offer: UpdateOffer, cancellation: UpdateCancellation,
                 progress: (Long) -> Unit) {
        var complete = false
        try {
            val digest = MessageDigest.getInstance("SHA-256")
            var done = 0L
            var reported = 0L
            var reportedAt = System.nanoTime()
            val output = storage { file.outputStream() }
            try {
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    cancellation.check()
                    val count = input.read(buffer)
                    if (count < 0) break
                    cancellation.check()
                    if (count > offer.size - done) throw UpdateFailure(UpdateReason.Damaged)
                    storage { output.write(buffer, 0, count) }
                    digest.update(buffer, 0, count)
                    done += count
                    val now = System.nanoTime()
                    if (done - reported >= maxOf(1L, offer.size / 100) || now - reportedAt >= 250_000_000L) {
                        progress(done)
                        reported = done
                        reportedAt = now
                    }
                }
            } finally { storage { output.close() } }
            cancellation.check()
            if (done != offer.size || UpdateFeed.hex(digest.digest()) != offer.sha256)
                throw UpdateFailure(UpdateReason.Damaged)
            progress(done)
            complete = true
        } finally { if (!complete) file.delete() }
    }

    fun verify(file: File, offer: UpdateOffer): Boolean = try {
        if (!file.isFile || file.length() != offer.size) false else {
            val digest = MessageDigest.getInstance("SHA-256")
            file.inputStream().use { input ->
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    val count = input.read(buffer)
                    if (count < 0) break
                    digest.update(buffer, 0, count)
                }
            }
            UpdateFeed.hex(digest.digest()) == offer.sha256
        }
    } catch (_: IOException) { false }

    private fun <T> storage(block: () -> T): T = try { block() }
        catch (error: UpdateFailure) { throw error }
        catch (_: IOException) { throw UpdateFailure(UpdateReason.Storage) }
        catch (_: SecurityException) { throw UpdateFailure(UpdateReason.Storage) }
}
