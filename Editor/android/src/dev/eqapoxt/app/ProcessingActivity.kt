// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import org.qtproject.qt.android.bindings.QtActivity

/** Only dispatches control intents. Qt retains all its startup, metadata and screen ownership. */
class ProcessingActivity : QtActivity() {
    private var resumed = false
    private var actionConsumed = false
    private var pendingAction: String? = null
    private var notificationRequested = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        actionConsumed = savedInstanceState?.getBoolean("eqapoxt_action_consumed") ?: false
        if (!actionConsumed) pendingAction = intent?.getStringExtra("eqapoxt_action")
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        pendingAction = intent.getStringExtra("eqapoxt_action")
        actionConsumed = false
        if (resumed) dispatch()
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        dispatch() // FGS starts only once Android regards this activity as foreground.
        Processing.refreshAvailability()
        if (ProcessingState.state == ProcessingStatus.Starting || ProcessingState.state == ProcessingStatus.On)
            requestNotificationPermissionOnce()
    }

    internal fun requestNotificationPermissionOnce() = runOnUiThread {
        if (!notificationRequested && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            notificationRequested = true
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 72)
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 72) Processing.service?.updateNotification()
    }

    override fun onPause() {
        resumed = false
        super.onPause()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        outState.putBoolean("eqapoxt_action_consumed", actionConsumed)
        super.onSaveInstanceState(outState)
    }

    private fun dispatch() {
        val action = pendingAction ?: return
        pendingAction = null
        actionConsumed = true
        when (action) {
            "start" -> {
                Processing.start(this)
                requestNotificationPermissionOnce()
            }
            "stop" -> Processing.stop(this)
            "shizuku" -> Processing.requestShizukuPermission()
            "snapshot" -> Processing.writeSnapshot(applicationContext)
            "vsttest" -> Processing.writeVstSelfTest(applicationContext)
        }
    }
}
