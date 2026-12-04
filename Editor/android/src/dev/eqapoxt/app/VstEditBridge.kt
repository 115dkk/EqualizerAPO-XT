// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.Context
import android.os.Bundle
import android.os.DeadObjectException
import android.os.Looper
import android.os.RemoteException

/** Blocking JNI-facing bridge. Editor calls these methods only from its edit worker. */
object VstEditBridge {
    @JvmStatic fun open(context: Context, library: String, body: String): ByteArray {
        if (onMainThread()) return mainThreadFailure()
        val extras = Bundle().apply { putString("library", library) }
        val bytes = body.toByteArray(Charsets.UTF_8)
        var requestFile: String? = null
        try {
            if (bytes.size > VstEditTransfer.threshold) {
                requestFile = VstEditFiles(context).writeRequest(bytes)
                extras.putString("bodyFile", requestFile)
            } else {
                extras.putString("body", body)
            }
            return call(context, "vstEditOpen", extras, VstEditTransfer.pluginFailed)
        } finally {
            requestFile?.let { VstEditFiles(context).deleteRequest(it) }
        }
    }

    @JvmStatic fun list(context: Context, handle: Long): ByteArray =
        call(context, "vstEditList", Bundle().apply { putLong("handle", handle) }, VstEditTransfer.notOpen)

    @JvmStatic fun set(context: Context, handle: Long, id: Int, value: Double): ByteArray =
        call(context, "vstEditSet", Bundle().apply {
            putLong("handle", handle)
            putInt("id", id)
            putDouble("value", value)
        }, VstEditTransfer.notOpen)

    @JvmStatic fun read(context: Context, handle: Long): ByteArray =
        call(context, "vstEditRead", Bundle().apply { putLong("handle", handle) }, VstEditTransfer.notOpen)

    @JvmStatic fun close(context: Context, handle: Long): ByteArray =
        call(context, "vstEditClose", Bundle().apply { putLong("handle", handle) }, VstEditTransfer.notOpen)

    private fun call(context: Context, method: String, extras: Bundle, unavailableStatus: Int): ByteArray {
        if (onMainThread()) return mainThreadFailure()
        return try {
            val reply = context.contentResolver.acquireUnstableContentProviderClient(ProcessingProvider.STATE_URI)
                ?.use { it.call(method, null, extras) }
                ?: return unavailable(unavailableStatus)
            val direct = reply.getByteArray("reply")
            val fileName = reply.getString("replyFile")
            when {
                direct != null && fileName == null -> direct
                direct == null && fileName != null -> VstEditFiles(context).readReply(fileName)
                else -> unavailable(unavailableStatus)
            }
        } catch (_: DeadObjectException) {
            unavailable(unavailableStatus)
        } catch (_: RemoteException) {
            unavailable(unavailableStatus)
        } catch (_: Throwable) {
            unavailable(unavailableStatus)
        }
    }

    private fun onMainThread(): Boolean = Looper.myLooper() == Looper.getMainLooper()
    private fun mainThreadFailure(): ByteArray =
        VstEditTransfer.failure(VstEditTransfer.badRequest, "Plug-in editing cannot run on the main thread")
    private fun unavailable(status: Int): ByteArray =
        VstEditTransfer.failure(status, "The processing service is unavailable")
}
