// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.Context
import java.io.File
import java.io.IOException
import java.util.concurrent.Executors
import java.util.concurrent.Future
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/** Owns native edit clients in :processing and serializes every call into the Wine runtime. */
internal object VstEditSessions {
    private val work: ScheduledExecutorService = Executors.newSingleThreadScheduledExecutor { task ->
        Thread(task, "vst-edit")
    }
    private var prepared = false // Executor thread only.
    private var sweep: ScheduledFuture<*>? = null // Executor thread only.

    fun <T> call(context: Context, action: () -> T): T = work.submit<T> {
        prepare(context)
        try { action() } finally { scheduleSweep() }
    }.get()

    fun submitSelfTest(context: Context, library: String): Future<String> = work.submit<String> {
        prepare(context)
        try { NativeVstEdit.nativeSelfTest(library) } finally { scheduleSweep() }
    }

    private fun prepare(context: Context) {
        if (prepared) return
        VstEditFiles(context).deleteOld()
        prepared = true
    }

    private fun scheduleSweep() {
        val open = try { NativeVstEdit.nativeSweep() } catch (_: Throwable) { 0 }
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
