// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.Context

/** JNI names and signatures are shared with AndroidVstForeignRuntime.cpp. */
object VstRuntimeBridge {
    @JvmStatic private external fun nativeChanged()
    private val listener: () -> Unit = { runCatching { nativeChanged() }; Unit }

    @JvmStatic fun attach(context: Context): Boolean {
        if (!VstRuntime.prepare(context)) return false
        VstRuntime.addListener(listener)
        return true
    }
    @JvmStatic fun detach() { VstRuntime.removeListener(listener) }
    @JvmStatic fun state(): String = when (VstRuntime.current) {
        VstRuntime.State.Absent -> "absent"
        is VstRuntime.State.Unpacking -> "unpacking"
        VstRuntime.State.Ready -> "ready"
        is VstRuntime.State.Failed -> "failed"
    }
    @JvmStatic fun done(): Long = (VstRuntime.current as? VstRuntime.State.Unpacking)?.done ?: 0
    @JvmStatic fun total(): Long = VstRuntime.total
    @JvmStatic fun failure(): String = when ((VstRuntime.current as? VstRuntime.State.Failed)?.reason) {
        VstRuntime.Reason.Storage -> "storage"
        VstRuntime.Reason.Damaged -> "damaged"
        VstRuntime.Reason.Other -> "other"
        null -> ""
    }
    @JvmStatic fun unpack(context: Context) {
        if (VstRuntime.current != VstRuntime.State.Ready) VstRuntime.unpack(context)
    }
    @JvmStatic fun windowsPluginFolder(context: Context): String = VstRuntime.windowsPluginFolder(context)
}
