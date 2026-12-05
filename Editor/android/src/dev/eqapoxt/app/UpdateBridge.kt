// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Activity
import android.content.Context

/** JNI names and signatures are shared with the Editor's Android update screen. */
object UpdateBridge {
    @JvmStatic private external fun nativeChanged()
    private val listener: () -> Unit = { runCatching { nativeChanged() }; Unit }

    @JvmStatic fun attach(context: Context) {
        Updates.addListener(listener)
        Updates.initialize(context)
    }
    @JvmStatic fun detach() { Updates.removeListener(listener) }
    @JvmStatic fun state(): String = when (Updates.current) {
        Updates.State.Idle -> "idle"
        Updates.State.Checking -> "checking"
        Updates.State.UpToDate -> "upToDate"
        is Updates.State.Available -> "available"
        is Updates.State.Downloading -> "downloading"
        is Updates.State.Ready -> "ready"
        is Updates.State.NeedsPermission -> "needsPermission"
        is Updates.State.Installing -> "installing"
        is Updates.State.Failed -> "failed"
        is Updates.State.Unsupported -> "unsupported"
    }
    @JvmStatic fun reason(): String = when (val state = Updates.current) {
        is Updates.State.Failed -> state.reason.id
        is Updates.State.Unsupported -> state.reason
        else -> ""
    }
    @JvmStatic fun installedName(): String = Updates.installedName
    @JvmStatic fun offerName(): String = Updates.offer()?.versionName ?: ""
    @JvmStatic fun offerChannel(): String = Updates.offer()?.channel ?: ""
    @JvmStatic fun offerSize(): Long = Updates.offer()?.size ?: 0
    @JvmStatic fun done(): Long = (Updates.current as? Updates.State.Downloading)?.done ?: 0
    @JvmStatic fun lastCheck(): Long = Updates.lastCheck
    @JvmStatic fun autoCheck(): Boolean = Updates.autoCheck
    @JvmStatic fun setAutoCheck(context: Context, on: Boolean) { Updates.setAutoCheck(context, on) }
    @JvmStatic fun check(context: Context) { Updates.check(context) }
    @JvmStatic fun download(context: Context) { Updates.download(context) }
    @JvmStatic fun cancel() { Updates.cancel() }
    @JvmStatic fun install(activity: Activity) { Updates.install(activity) }
    @JvmStatic fun refresh(context: Context) { Updates.refresh(context) }
}
