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
    private val processingChanged: () -> Unit = {
        runOnUiThread {
            if (resumed && ProcessingClient.current.state in setOf(ProcessingStatus.Starting, ProcessingStatus.On))
                requestNotificationPermissionOnce()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Updates.initialize(this)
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
        ProcessingClient.addListener(processingChanged)
        dispatch() // FGS starts only once Android regards this activity as foreground.
        ProcessingClient.refreshAvailability()
    }

    internal fun requestNotificationPermissionOnce() = runOnUiThread {
        if (!notificationRequested && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            notificationRequested = true
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 72)
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 72) ProcessingClient.notificationPermissionChanged()
    }

    override fun onPause() {
        resumed = false
        ProcessingClient.removeListener(processingChanged)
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
                ProcessingClient.start()
                requestNotificationPermissionOnce()
            }
            "stop" -> ProcessingClient.stop()
            "shizuku" -> ProcessingClient.requestShizukuPermission()
            "snapshot" -> ProcessingClient.writeSnapshot()
            "vsttest" -> ProcessingClient.vstSelfTest()
        }
    }
}
