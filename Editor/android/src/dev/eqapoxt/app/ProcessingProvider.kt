// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SharedMemory
import java.util.concurrent.FutureTask

/** Plain wire fields: keep the codec usable without Android's Bundle in JVM tests. */
internal data class ProcessingSnapshotFields(
    val state: String,
    val detail: String,
    val stats: String,
    val lastError: String,
    val generation: Long,
) {
    fun decode(): ProcessingSnapshot = ProcessingSnapshot(
        ProcessingStatus.entries.firstOrNull { it.name == state } ?: ProcessingStatus.Off,
        detail, stats, lastError, generation,
    )

    companion object {
        fun encode(value: ProcessingSnapshot): ProcessingSnapshotFields = ProcessingSnapshotFields(
            value.state.name, value.detail, value.stats, value.lastError, value.generation,
        )
    }
}

internal fun ProcessingSnapshot.toBundle(): Bundle {
    val fields = ProcessingSnapshotFields.encode(this)
    return Bundle().apply {
        putString("state", fields.state)
        putString("detail", fields.detail)
        putString("stats", fields.stats)
        putString("lastError", fields.lastError)
        putLong("generation", fields.generation)
    }
}

internal fun Bundle.processingSnapshot(): ProcessingSnapshot = ProcessingSnapshotFields(
    getString("state") ?: "Off", getString("detail") ?: "", getString("stats") ?: "{}",
    getString("lastError") ?: "", getLong("generation"),
).decode()

/** Private IPC surface. All commands finish their main-thread dispatch before replying. */
class ProcessingProvider : ContentProvider() {
    private val main = Handler(Looper.getMainLooper())

    override fun onCreate(): Boolean = true

    override fun call(method: String, arg: String?, extras: Bundle?): Bundle? {
        if (method in editMethods) return edit(method, extras)
        if (method == "snapshot") return ProcessingState.current.toBundle()
        if (Looper.myLooper() == Looper.getMainLooper()) return dispatch(method, arg)
        val command = FutureTask { dispatch(method, arg) }
        check(main.post(command)) { "Processing thread is unavailable" }
        return command.get()
    }

    private fun edit(method: String, extras: Bundle?): Bundle {
        val context = requireNotNull(context)
        return try {
            VstEditSessions.call(context, method) { transferReply(context, dispatchEdit(context, method, extras)) }
        } catch (_: Throwable) {
            Bundle().apply { putByteArray("reply", VstEditTransfer.failure(
                VstEditTransfer.pluginFailed, "The plug-in edit request failed",
            )) }
        }
    }

    private fun transferReply(context: android.content.Context, reply: ByteArray): Bundle {
        if (reply.size <= VstEditTransfer.threshold) return Bundle().apply { putByteArray("reply", reply) }
        return try {
            Bundle().apply { putString("replyFile", VstEditFiles(context).writeReply(reply)) }
        } catch (_: Throwable) {
            Bundle().apply { putByteArray("reply", VstEditTransfer.failure(
                VstEditTransfer.pluginFailed, "The plug-in edit reply could not be transferred",
            )) }
        }
    }

    private fun dispatchEdit(context: android.content.Context, method: String, extras: Bundle?): ByteArray = try {
        when (method) {
            "vstEditOpen" -> {
                val library = extra<String>(extras, "library").takeIf { it.isNotEmpty() } ?: throw BadEditRequest()
                val hasBody = extras?.containsKey("body") == true
                val hasFile = extras?.containsKey("bodyFile") == true
                if (hasBody == hasFile) throw BadEditRequest()
                val body = if (hasBody) extra<String>(extras, "body")
                    else VstEditFiles(context).readRequest(extra(extras, "bodyFile"))
                // State chunks are independent of the stream format. Match the current phone session for now.
                NativeVstEdit.nativeOpen(library, body, 48000.0, 2)
            }
            "vstEditList" -> NativeVstEdit.nativeList(extra(extras, "handle"))
            "vstEditSet" -> {
                val value = extra<Double>(extras, "value")
                if (!value.isFinite() || value !in 0.0..1.0) throw BadEditRequest()
                NativeVstEdit.nativeSet(extra(extras, "handle"), extra(extras, "id"), value)
            }
            "vstEditRead" -> NativeVstEdit.nativeRead(extra(extras, "handle"))
            "vstEditClose" -> NativeVstEdit.nativeClose(extra(extras, "handle"))
            "vstPanelOpen" -> {
                val handle = extra<Long>(extras, "handle")
                val scale = extra<Double>(extras, "scale")
                // The mapping stays valid after this closes the descriptor.
                extra<SharedMemory>(extras, "picture").use { picture ->
                    if (!VstEditTransfer.isPanelScale(scale) || picture.size != VstEditTransfer.panelPictureBytes)
                        throw BadEditRequest()
                    VstEditSessions.openPanel(handle, scale, picture.mapReadWrite())
                }
            }
            "vstPanelExchange" -> VstEditSessions.exchangePanel(extra(extras, "handle"), extra(extras, "request"))
            "vstPanelClose" -> NativeVstEdit.nativePanelClose(extra(extras, "handle"))
            else -> throw BadEditRequest()
        }
    } catch (_: BadEditRequest) {
        VstEditTransfer.failure(VstEditTransfer.badRequest, "The plug-in edit request is malformed")
    } catch (_: java.io.IOException) {
        VstEditTransfer.failure(VstEditTransfer.badRequest, "The plug-in edit request is malformed")
    } catch (_: IllegalArgumentException) {
        VstEditTransfer.failure(VstEditTransfer.badRequest, "The plug-in edit request is malformed")
    }

    @Suppress("DEPRECATION")
    private inline fun <reified T> extra(extras: Bundle?, name: String): T {
        if (extras?.containsKey(name) != true) throw BadEditRequest()
        return extras.get(name) as? T ?: throw BadEditRequest()
    }

    private class BadEditRequest : Exception()

    private fun dispatch(method: String, arg: String?): Bundle? {
        val context = requireNotNull(context)
        when (method) {
            "start" -> Processing.start(context)
            "stop" -> Processing.stop(context)
            "requestShizukuPermission" -> Processing.requestShizukuPermission()
            "refreshAvailability" -> Processing.refreshAvailability()
            "editorPathsFailed" -> Processing.editorPathsFailed(requireNotNull(arg))
            "notificationPermissionChanged" -> { Processing.service?.updateNotification(); return null }
            "writeSnapshot" -> { Processing.writeSnapshot(context); return null }
            "vstSelfTest" -> { Processing.writeVstSelfTest(context); return null }
            else -> throw IllegalArgumentException("Unknown processing method: $method")
        }
        return ProcessingState.current.toBundle()
    }

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?): Cursor? = throw UnsupportedOperationException()
    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = throw UnsupportedOperationException()
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?): Int = throw UnsupportedOperationException()
    override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<out String>?): Int = throw UnsupportedOperationException()

    companion object {
        val STATE_URI: Uri = Uri.parse("content://dev.eqapoxt.app.processing/state")
        private val editMethods = setOf(
            "vstEditOpen", "vstEditList", "vstEditSet", "vstEditRead", "vstEditClose",
            "vstPanelOpen", "vstPanelExchange", "vstPanelClose",
        )
    }
}
