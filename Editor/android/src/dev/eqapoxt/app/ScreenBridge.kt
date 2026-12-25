// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Activity
import android.content.Context
import android.content.pm.ActivityInfo
import android.view.WindowInsets
import android.view.WindowInsetsController

/** Called by the Editor (AndroidPhoneScreen.cpp) while a view wants the screen on its side. */
object ScreenBridge {
    // Main thread only. Null while nothing holds the screen.
    private var orientationBefore: Int? = null

    @JvmStatic fun holdLandscape(context: Context) = onActivity(context) { activity ->
        if (orientationBefore == null) orientationBefore = activity.requestedOrientation
        // Either side up, also while the user has locked rotation.
        activity.requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        activity.window.insetsController?.run {
            systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsets.Type.systemBars())
        }
    }

    @JvmStatic fun releaseLandscape(context: Context) = onActivity(context) { activity ->
        orientationBefore?.let { activity.requestedOrientation = it }
        orientationBefore = null
        activity.window.insetsController?.show(WindowInsets.Type.systemBars())
    }

    private fun onActivity(context: Context, action: (Activity) -> Unit) {
        val activity = context as? Activity ?: return
        activity.runOnUiThread { action(activity) }
    }
}
