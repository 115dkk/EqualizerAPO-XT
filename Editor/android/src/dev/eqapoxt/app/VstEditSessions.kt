// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.Context
import android.os.SharedMemory
import java.io.File
import java.io.IOException
import java.nio.ByteBuffer
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.Future
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/** Open has no handle until it returns. Calls naming a handle always share the same FIFO. */
internal class VstEditQueue(private val opens: ExecutorService, private val edits: ExecutorService) {
    fun <T> submit(method: String, action: () -> T): Future<T> =
        (if (method == "vstEditOpen") opens else edits).submit<T> { action() }
}

/** Owns native edit clients in :processing. */
internal object VstEditSessions {
    private val work: ScheduledExecutorService = Executors.newSingleThreadScheduledExecutor { task ->
        Thread(task, "vst-edit")
    }
    private val queue = VstEditQueue(Executors.newSingleThreadExecutor { Thread(it, "vst-open") }, work)
    private var prepared = false
    private var sweep: ScheduledFuture<*>? = null // Edit thread only.
    // Edit thread only, so nothing unmaps a picture while the native side copies into it.
    private val pictures = VstPanelPictures<ByteBuffer> { SharedMemory.unmap(it) }

    fun <T> call(context: Context, method: String, action: () -> T): T = submit(context, method, action).get()

    private fun <T> submit(context: Context, method: String, action: () -> T) = queue.submit(method) {
        prepare(context)
        try { action() } finally { work.execute { scheduleSweep() } }
    }

    /** For use inside [call]. Takes over [picture], a mapping of the Editor's shared memory. */
    fun openPanel(handle: Long, scale: Double, picture: ByteBuffer): ByteArray {
        var kept = false
        try {
            val reply = NativeVstEdit.nativePanelOpen(handle, scale)
            if (VstEditTransfer.status(reply) == VstEditTransfer.ok) {
                pictures.put(handle, picture)
                kept = true
            }
            return reply
        } finally { if (!kept) SharedMemory.unmap(picture) }
    }

    /**
     * For use inside [call]. An open panel exchanges without a pause, on the thread every other card's calls
     * need too. It has one exchange under way at a time and the queue is first in, first out, so another call
     * waits for one exchange at most: the Editor asks for a wait of up to 100 ms, and the host adds up to
     * 20 ms for the paint after an input (500 ms once, for the first picture).
     */
    fun exchangePanel(handle: Long, request: ByteArray): ByteArray {
        val picture = pictures[handle]
            ?: return VstEditTransfer.failure(VstEditTransfer.notOpen, "No plug-in editor is open")
        return NativeVstEdit.nativePanelExchange(handle, request, picture)
    }

    fun submitSelfTest(context: Context, library: String): Future<String> =
        submit(context, "vstEditOpen") { NativeVstEdit.nativeSelfTest(library) }

    @Synchronized
    private fun prepare(context: Context) {
        if (prepared) return
        VstEditFiles(context).deleteOld()
        prepared = true
    }

    private fun scheduleSweep() {
        val open = try { NativeVstEdit.nativeSweep() } catch (_: Throwable) { 0 }
        // A panel ends by its own close, with its session, by the sweep, by a new session that pushed its own
        // out, or by another panel. No later call names such a handle, so ask about each after every call.
        try { pictures.retain { NativeVstEdit.nativePanelIsOpen(it) } } catch (_: Throwable) {}
        if (open == 0) {
            sweep?.cancel(false)
            sweep = null
        } else if (sweep == null) {
            sweep = work.schedule({
                sweep = null
                scheduleSweep()
            }, 30, TimeUnit.SECONDS)
        }
    }
}

/** Transfer files are private to the app UID; names still must never select a path. */
internal class VstEditFiles(context: Context) {
    private val directory = File(context.applicationContext.cacheDir, "vst-edit")

    fun writeRequest(body: ByteArray): String = write(VstEditTransfer.newRequestName(), body)
    fun writeReply(reply: ByteArray): String = write(VstEditTransfer.newReplyName(), reply)

    fun readRequest(name: String): String {
        require(VstEditTransfer.isRequestName(name))
        return read(name).toString(Charsets.UTF_8)
    }

    fun readReply(name: String): ByteArray {
        require(VstEditTransfer.isReplyName(name))
        return read(name)
    }

    fun deleteRequest(name: String) {
        if (VstEditTransfer.isRequestName(name)) File(directory, name).delete()
    }

    fun deleteOld(nowMs: Long = System.currentTimeMillis()) {
        val oldest = nowMs - TimeUnit.MINUTES.toMillis(10)
        for (file in directory.listFiles() ?: return)
            if (file.isFile && file.lastModified() < oldest) file.delete()
    }

    private fun write(name: String, bytes: ByteArray): String {
        check(directory.isDirectory || directory.mkdirs()) { "Cannot create the VST edit transfer directory" }
        val file = File(directory, name)
        if (!file.createNewFile()) throw IOException("Cannot create a VST edit transfer file")
        try { file.outputStream().use { it.write(bytes) } }
        catch (error: Throwable) { file.delete(); throw error }
        return name
    }

    private fun read(name: String): ByteArray {
        val file = File(directory, name)
        try {
            if (!file.isFile) throw IOException("The VST edit transfer file is missing")
            return file.readBytes()
        } finally { file.delete() }
    }
}
