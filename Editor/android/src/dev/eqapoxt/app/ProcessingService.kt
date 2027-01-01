// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Binder
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.os.Process
import android.os.SharedMemory
import android.util.Log
import org.json.JSONObject
import rikka.shizuku.Shizuku
import java.util.concurrent.CompletableFuture
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

internal fun shouldRestoreProcessingNotification(foreground: Boolean, destroyed: Boolean): Boolean =
    foreground && !destroyed

/** One serialized control executor owns native handle, helper binding and ring lifetime. */
class ProcessingService : Service() {
    private val main = Handler(Looper.getMainLooper())
    private var polling: ScheduledFuture<*>? = null
    private val client = Binder()
    private val args by lazy {
        Shizuku.UserServiceArgs(ComponentName(this, CaptureHelper::class.java))
            .daemon(false).processNameSuffix("capture").tag("eqapoxt-capture").version(1)
    }
    @Volatile private var pending: CompletableFuture<CaptureBinder.Remote>? = null
    @Volatile private var foreground = false
    @Volatile private var destroyed = false
    @Volatile private var requestedToken = 0L
    @Volatile private var lastStartId = 0
    private var connection: ServiceConnection? = null
    private var helper: CaptureBinder.Remote? = null
    private var shared: SharedMemory? = null
    private var handle = 0L
    private var token = 0L
    private var dismissReceiverRegistered = false
    private val dismissReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == DISMISSED && shouldRestoreProcessingNotification(foreground, destroyed)) {
                runCatching { updateNotification() }
                    .onFailure { Log.w("EqapoProcessing", "Notification restore failed", it) }
            }
        }
    }

    override fun onCreate() {
        super.onCreate()
        Processing.service = this
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(CHANNEL, getString(R.string.processing_title), NotificationManager.IMPORTANCE_LOW)
        )
        registerReceiver(dismissReceiver, IntentFilter(DISMISSED), Context.RECEIVER_NOT_EXPORTED)
        dismissReceiverRegistered = true
        polling = work.scheduleWithFixedDelay({
            if (handle != 0L) {
                if (!ProcessingState.isActive(token)) {
                    teardown()
                    finishIfIdle()
                } else {
                    try { poll() } catch (error: Throwable) { fail(token, error) }
                }
            }
        }, 1, 1, TimeUnit.SECONDS)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        lastStartId = startId
        if (intent?.action == STOP) {
            Processing.stop(applicationContext)
            return START_NOT_STICKY
        }
        val requested = intent?.getLongExtra(TOKEN, -1) ?: -1
        if (intent?.action != START || !ProcessingState.isActive(requested)) {
            stopSelfResult(startId)
            return START_NOT_STICKY
        }
        requestedToken = requested
        try {
            startForeground(NOTIFICATION, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK)
            foreground = true
            work.execute { startSession(requested) }
        } catch (error: Throwable) {
            ProcessingState.fail(requested, error.stackTraceToString())
            stopSelfResult(startId)
        }
        return START_NOT_STICKY
    }

    private fun startSession(requested: Long) {
        if (destroyed || !ProcessingState.isActive(requested)) { finishIfIdle(); return }
        if (handle != 0L && token == requested) return
        teardown()
        token = requested
        try {
            val paths = ProcessingPaths.prepare(applicationContext)
            val remote = bind(requested)
            helper = remote
            requireCurrent(requested)
            val result = remote.start(Process.myUid(), client)
            shared = requireNotNull(result.getParcelable("ring", SharedMemory::class.java)) { "Capture helper returned no ring" }
            val period = result.getInt("capturePeriodFrames")
            check(result.getInt("helperUid") in ShellIdentity.PRIVILEGED_UIDS && period > 0) { "Invalid capture helper response" }
            requireCurrent(requested)
            val fd = NativeSession.nativeDupRingFd(requireNotNull(shared))
            check(fd >= 0) { NativeSession.nativeLastError() }
            ParcelFileDescriptor.adoptFd(fd).use {
                handle = NativeSession.nativeStart(it.fd, paths.config, paths.wisdom, period)
            }
            check(handle != 0L) { NativeSession.nativeLastError() }
            requireCurrent(requested)
            poll()
            check(ProcessingState.on(requested)) { "Start cancelled" }
        } catch (error: Throwable) { fail(requested, error) }
    }

    private fun bind(requested: Long): CaptureBinder.Remote {
        val ready = CompletableFuture<CaptureBinder.Remote>()
        pending = ready
        val connected = object : ServiceConnection {
            override fun onServiceConnected(name: ComponentName, binder: IBinder) {
                if (destroyed || !ProcessingState.isActive(requested)) { ready.cancel(false); return }
                try {
                    binder.linkToDeath({
                        ready.completeExceptionally(IllegalStateException("Capture helper died"))
                        enqueueFailure(requested, IllegalStateException("Capture helper died"))
                    }, 0)
                    ready.complete(CaptureBinder.Remote(binder))
                } catch (error: Throwable) { ready.completeExceptionally(error) }
            }
            override fun onServiceDisconnected(name: ComponentName) {
                val error = IllegalStateException("Capture helper disconnected")
                ready.completeExceptionally(error)
                enqueueFailure(requested, error)
            }
        }
        connection = connected
        main.post {
            try {
                if (destroyed || !ProcessingState.isActive(requested)) ready.cancel(false)
                else Shizuku.bindUserService(args, connected)
            } catch (error: Throwable) { ready.completeExceptionally(error) }
        }
        try { return ready.get(15, TimeUnit.SECONDS) }
        finally { pending = null }
    }

    private fun requireCurrent(requested: Long) {
        check(!destroyed && ProcessingState.isActive(requested)) { "Processing request cancelled" }
    }

    private fun poll() {
        val captured = requireNotNull(helper).status()
        check(captured.getBoolean("running")) { "Capture failed: ${captured.getString("error")}" }
        val stats = JSONObject(NativeSession.nativeStats(handle))
        check(stats.optBoolean("running")) { "AAudio stopped: ${NativeSession.nativeLastError()}" }
        val capture = JSONObject()
        captured.keySet().forEach { key ->
            @Suppress("DEPRECATION")
            capture.put(key, captured.get(key))
        }
        val paths = ProcessingPaths.prepare(applicationContext)
        stats.put("capture", capture).put("configDir", paths.config).put("wisdomDir", paths.wisdom)
        // With configGeneration: a file newer than the last reload was not picked up.
        stats.put("configFileModifiedMs", java.io.File(paths.config, "config.txt").lastModified())
        // Blocks a Windows plug-in answered too late passed through dry; the output does not underrun.
        val host = ProcessingPaths.hostStatus(applicationContext)
        if (host.isFile) stats.put("windowsVstHost", runCatching { host.readText().trim() }.getOrDefault(""))
        ProcessingState.stats(token, stats.toString())
    }

    private fun enqueueFailure(requested: Long, error: Throwable) {
        work.execute { if (!destroyed && ProcessingState.isActive(requested)) fail(requested, error) }
    }

    private fun fail(requested: Long, error: Throwable) {
        if (ProcessingState.isActive(requested)) {
            Log.e("EqapoProcessing", "Processing failed", error)
            ProcessingState.fail(requested, error.stackTraceToString())
        }
        teardown()
        finishIfIdle()
    }

    internal fun requestStop() {
        pending?.cancel(false)
        work.execute { teardown(); finishIfIdle() }
    }

    private fun teardown() {
        // Native callbacks/config watcher must finish before the producer is stopped or unmapped.
        if (handle != 0L) {
            val active = handle
            handle = 0
            runCatching { NativeSession.nativeStop(active) }.onFailure { Log.e("EqapoProcessing", "Native stop failed", it) }
        }
        runCatching { helper?.stop() }.onFailure { Log.e("EqapoProcessing", "Helper stop failed", it) }
        helper = null
        shared?.close()
        shared = null
        val bound = connection
        connection = null
        if (bound != null) {
            val removed = CompletableFuture<Unit>()
            main.post {
                try {
                    try { Shizuku.unbindUserService(args, bound, true) }
                    finally {
                        // remove=true kills the helper but leaves API 13.1.5's cached
                        // connection until asynchronous death delivery. Detach it now,
                        // before a rapid restart can reuse that dying connection.
                        Shizuku.unbindUserService(args, bound, false)
                    }
                    removed.complete(Unit)
                } catch (error: Throwable) { removed.completeExceptionally(error) }
            }
            runCatching { removed.get(5, TimeUnit.SECONDS) }.onFailure { Log.w("EqapoProcessing", "Helper unbind failed", it) }
        }
    }

    private fun finishIfIdle() {
        val started = lastStartId
        main.post {
            if (ProcessingState.state != ProcessingStatus.Starting && ProcessingState.state != ProcessingStatus.On) {
                stopForeground(STOP_FOREGROUND_REMOVE)
                foreground = false
                stopSelfResult(started)
            }
        }
    }

    override fun onDestroy() {
        destroyed = true
        if (dismissReceiverRegistered) {
            unregisterReceiver(dismissReceiver)
            dismissReceiverRegistered = false
        }
        if (Processing.service === this) Processing.service = null
        ProcessingState.fail(requestedToken, "Processing service destroyed")
        pending?.cancel(false)
        polling?.cancel(false)
        polling = null
        work.execute { teardown() }
        super.onDestroy()
    }

    private fun notification(): Notification {
        val stop = PendingIntent.getService(this, 1, Intent(this, ProcessingService::class.java).setAction(STOP), PendingIntent.FLAG_IMMUTABLE)
        val open = PendingIntent.getActivity(this, 2, Intent(this, ProcessingActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val dismissed = PendingIntent.getBroadcast(this, 3, Intent(DISMISSED).setPackage(packageName), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.ic_stat_processing)
            .setContentTitle(getString(R.string.processing_title)).setContentText(Processing.stateText(this))
            .setContentIntent(open).setOngoing(true).setDeleteIntent(dismissed)
            .setCategory(Notification.CATEGORY_SERVICE).setOnlyAlertOnce(true)
            .setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE)
            .addAction(Notification.Action.Builder(null, getString(R.string.processing_stop), stop).build()).build()
    }

    internal fun updateNotification() {
        if (shouldRestoreProcessingNotification(foreground, destroyed) &&
            checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED)
            getSystemService(NotificationManager::class.java).notify(NOTIFICATION, notification())
    }

    override fun onBind(intent: Intent?): IBinder? = null

    companion object {
        // Android may create a replacement Service before the old asynchronous
        // onDestroy cleanup finishes. Serialize BOTH instances so old cleanup
        // cannot kill the replacement's helper or overlap the native singleton.
        private val work = Executors.newSingleThreadScheduledExecutor()
        const val START = "dev.eqapoxt.app.START_PROCESSING"
        const val STOP = "dev.eqapoxt.app.STOP_PROCESSING"
        const val TOKEN = "generation"
        private const val DISMISSED = "dev.eqapoxt.app.PROCESSING_DISMISSED"
        private const val CHANNEL = "processing"
        private const val NOTIFICATION = 71
    }
}
