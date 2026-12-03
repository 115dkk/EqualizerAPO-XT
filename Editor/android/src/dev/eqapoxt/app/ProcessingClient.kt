// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.annotation.SuppressLint
import android.content.Context
import android.database.ContentObserver
import java.util.concurrent.Executors

/** UI-process cache. Only this worker performs IPC; Qt and Android UI reads never wait for it. */
@SuppressLint("StaticFieldLeak") // Application context only.
object ProcessingClient {
    @Volatile private var app: Context? = null
    @Volatile var current = ProcessingSnapshot()
        private set
    private val work = Executors.newSingleThreadExecutor { Thread(it, "processing-client") }
    private val listeners = linkedSetOf<() -> Unit>() // Worker thread only.
    private var observing = false
    private val observer = object : ContentObserver(null) {
        override fun onChange(selfChange: Boolean) { refresh() }
    }

    internal fun initialize(context: Context) { app = context.applicationContext }
    internal fun context(): Context = requireNotNull(app)
    fun state(): String = current.state.name
    fun detail(): String = current.detail

    fun addListener(listener: () -> Unit) = work.execute {
        listeners.add(listener)
        try {
            if (!observing) {
                context().contentResolver.registerContentObserver(ProcessingProvider.STATE_URI, false, observer)
                observing = true
            }
            call("snapshot") // Register first so a change during the initial read cannot be lost.
        } catch (error: Exception) { failed(error) }
        runCatching { listener() }
    }

    fun removeListener(listener: () -> Unit) = work.execute {
        listeners.remove(listener)
        if (listeners.isEmpty() && observing) {
            try {
                context().contentResolver.unregisterContentObserver(observer)
                observing = false
            } catch (error: Exception) { failed(error) }
        }
    }

    private fun publish(value: ProcessingSnapshot) {
        if (value == current) return
        current = value
        listeners.toList().forEach { runCatching { it() } }
    }

    private fun failed(error: Exception) { publish(ProcessingSnapshot(detail = error.stackTraceToString())) }

    private fun call(method: String, arg: String? = null, snapshot: Boolean = true) {
        try {
            // A stable provider dependency lets Android kill the Editor when the owner dies.
            // Acquire an unstable client per call so failure becomes a cached Off snapshot instead.
            val reply = requireNotNull(context().contentResolver.acquireUnstableContentProviderClient(ProcessingProvider.STATE_URI)) {
                "Processing provider is unavailable"
            }.use { it.call(method, arg, null) }
            if (snapshot) publish(requireNotNull(reply) { "Processing provider returned no snapshot" }.processingSnapshot())
        } catch (error: Exception) { failed(error) }
    }

    private fun command(method: String, arg: String? = null, snapshot: Boolean = true) =
        work.execute { call(method, arg, snapshot) }

    fun refresh() { command("snapshot") }
    fun start() { command("start") }
    fun stop() { command("stop") }
    fun requestShizukuPermission() { command("requestShizukuPermission") }
    fun refreshAvailability() { command("refreshAvailability") }
    internal fun editorPathsFailed(reason: String) {
        // The native entry point exits on failure. Deliver the stop before it returns;
        // the provider call itself still runs only on our worker, never on the Qt thread.
        try { work.submit { call("editorPathsFailed", reason) }.get() }
        catch (error: InterruptedException) { Thread.currentThread().interrupt() }
    }
    fun notificationPermissionChanged() { command("notificationPermissionChanged", snapshot = false) }
    fun writeSnapshot() { command("writeSnapshot", snapshot = false) }
    fun vstSelfTest() { command("vstSelfTest", snapshot = false) }
}
