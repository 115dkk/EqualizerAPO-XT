// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log

internal fun processingBridgeDetail(state: ProcessingStatus, detail: String): String =
    if (state == ProcessingStatus.Failed) detail.lineSequence().first().trim().take(200) else ""

/** The only class the Qt side calls. Keep the names and signatures: C++ refers to them by string. */
object ProcessingBridge {
    @JvmStatic private external fun nativeChanged()
    private val listener: () -> Unit = { runCatching { nativeChanged() }; Unit }

    @JvmStatic fun attach() { ProcessingClient.addListener(listener) }
    @JvmStatic fun detach() { ProcessingClient.removeListener(listener) }
    @JvmStatic fun state(): String = ProcessingClient.state()
    @JvmStatic fun detail(): String {
        val current = ProcessingClient.current
        return processingBridgeDetail(current.state, current.detail)
    }

    @JvmStatic fun start(context: Context) {
        ProcessingClient.start()
        if (context is ProcessingActivity) context.requestNotificationPermissionOnce()
    }

    @Suppress("UNUSED_PARAMETER") // JNI signature includes Context; the client retains only the Application.
    @JvmStatic fun stop(context: Context) { ProcessingClient.stop() }
    @JvmStatic fun requestPermission() { ProcessingClient.requestShizukuPermission() }
    // The setting is a file the Editor writes and :processing reads when Shizuku comes back.
    @JvmStatic fun resumeAfterRestart(context: Context): Boolean = ProcessingResume.enabled(context.filesDir)
    @JvmStatic fun setResumeAfterRestart(context: Context, on: Boolean) {
        try { ProcessingResume.setEnabled(context.filesDir, on) }
        catch (error: Exception) { Log.w("EqapoProcessing", "Cannot store the restart setting", error) }
    }

    private fun onMain(action: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) action()
        else Handler(Looper.getMainLooper()).post(action)
    }

    @JvmStatic fun setUpShizuku(context: Context) = onMain {
        try {
            context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://shizuku.rikka.app/guide/setup/"))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        } catch (error: ActivityNotFoundException) {
            Log.w("EqapoProcessing", "No activity can open the Shizuku setup guide", error)
        }
    }

    @JvmStatic fun openShizuku(context: Context) = onMain {
        try {
            val intent = context.packageManager.getLaunchIntentForPackage("moe.shizuku.privileged.api")
            if (intent == null) setUpShizuku(context)
            else context.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        } catch (error: Exception) {
            Log.w("EqapoProcessing", "Could not open Shizuku", error)
            setUpShizuku(context)
        }
    }
}
