// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Activity
import android.app.Application
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import java.io.File
import java.io.IOException
import java.util.concurrent.CopyOnWriteArraySet
import java.util.concurrent.Executors

/** UI-process updater. Checking never downloads or installs without a separate user action. */
internal object Updates {
    sealed class State {
        data object Idle : State()
        data object Checking : State()
        data object UpToDate : State()
        data class Available(val offer: UpdateOffer) : State()
        data class Downloading(val offer: UpdateOffer, val done: Long, val total: Long) : State()
        data class Ready(val offer: UpdateOffer, val file: File) : State()
        data class NeedsPermission(val offer: UpdateOffer, val file: File) : State()
        data class Installing(val offer: UpdateOffer) : State()
        data class Failed(val reason: UpdateReason, val offer: UpdateOffer? = null) : State()
        data class Unsupported(val reason: String) : State()
    }

    @Volatile var current: State = State.Idle
        private set
    @Volatile var installedName = ""
        private set
    @Volatile var lastCheck = 0L
        private set
    @Volatile var autoCheck = true
        private set
    private var installedCode = 0L
    private var channel = UpdateFeed.Channel.Beta
    private var initialized = false
    private var cancellation: UpdateCancellation? = null
    private var installSession = -1
    private val listeners = CopyOnWriteArraySet<() -> Unit>()
    private val executor = Executors.newSingleThreadExecutor { task -> Thread(task, "Updates") }

    fun addListener(listener: () -> Unit) { listeners.add(listener) }
    fun removeListener(listener: () -> Unit) { listeners.remove(listener) }
    private fun changed() { for (listener in listeners) runCatching { listener() } }
    @Synchronized private fun publish(state: State) {
        if (state == current) return
        current = state
        changed()
    }

    @Synchronized fun initialize(context: Context, startAutoCheck: Boolean = true) {
        if (initialized || Application.getProcessName() != context.packageName) return
        initialized = true
        val app = context.applicationContext
        autoCheck = UpdateSettings.autoCheck(app.filesDir)
        lastCheck = UpdateSettings.lastCheck(app.filesDir)
        channel = UpdateSettings.channel(app.filesDir)
        try {
            val info = app.packageManager.getPackageInfo(app.packageName,
                PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES.toLong()))
            installedName = info.versionName ?: ""
            installedCode = info.longVersionCode
            val digests = info.signingInfo?.apkContentsSigners?.map { UpdateFeed.sha256(it.toByteArray()) }.orEmpty()
            // A debug build also has a different certificate; identify the local build first.
            when {
                installedCode == 1L -> publish(State.Unsupported("localBuild"))
                !UpdateFeed.hasReleaseSignature(digests) -> publish(State.Unsupported("signature"))
            }
        } catch (_: Exception) { publish(State.Unsupported("signature")) }
        if (startAutoCheck && UpdateSettings.due(autoCheck, lastCheck, System.currentTimeMillis())) check(app)
    }

    @Synchronized fun setAutoCheck(context: Context, on: Boolean) {
        initialize(context, false)
        if (!initialized) return
        try {
            UpdateSettings.setAutoCheck(context.filesDir, on)
            autoCheck = on
            changed()
        } catch (_: IOException) {
            // Do not interrupt an in-flight operation for a setting write failure.
            if (!busy() && current !is State.Unsupported) publish(State.Failed(UpdateReason.Storage, offer()))
        }
    }

    /** Kept for the stable channel when the UI offers it; JNI intentionally has no selector yet. */
    @Synchronized fun setChannel(context: Context, value: UpdateFeed.Channel) {
        initialize(context, false)
        if (!initialized || busy() || current is State.Unsupported) return
        try {
            UpdateSettings.setChannel(context.filesDir, value)
            channel = value
            publish(State.Idle)
        } catch (_: IOException) { publish(State.Failed(UpdateReason.Storage, offer())) }
    }

    private fun busy(): Boolean = current is State.Checking || cancellation != null || current is State.Installing

    @Synchronized fun check(context: Context) {
        initialize(context, false)
        if (!initialized || busy() || current is State.Unsupported) return
        val app = context.applicationContext
        val chosenChannel = channel
        publish(State.Checking)
        executor.execute {
            var result: State = try {
                val offer = UpdateFeed.check(UpdateHttp(installedName), chosenChannel, installedCode, Build.VERSION.SDK_INT)
                if (offer == null) State.UpToDate else State.Available(offer)
            } catch (error: UpdateFailure) { State.Failed(error.reason) }
              catch (_: Exception) { State.Failed(UpdateReason.Network) }
            synchronized(this) {
                lastCheck = System.currentTimeMillis()
                try { UpdateSettings.setLastCheck(app.filesDir, lastCheck) }
                catch (_: IOException) { result = State.Failed(UpdateReason.Storage, (result as? State.Available)?.offer) }
                // A restored installer callback can arrive while a startup check is running.
                if (current == State.Checking) publish(result) else changed()
            }
        }
    }

    @Synchronized fun download(context: Context) {
        initialize(context, false)
        if (!initialized || busy()) return
        val offer = when (val state = current) {
            is State.Available -> state.offer
            is State.Failed -> state.offer
            else -> null
        } ?: return
        val app = context.applicationContext
        val token = UpdateCancellation()
        cancellation = token
        publish(State.Downloading(offer, 0, offer.size))
        executor.execute {
            var file: File? = null
            var result: State = try {
                token.check()
                val target = UpdateFiles.prepare(app.cacheDir, offer)
                file = target
                UpdateHttp(installedName).stream(offer.url, token) { input ->
                    UpdateFiles.download(input, target, offer, token) { done ->
                        publish(State.Downloading(offer, done, offer.size))
                    }
                }
                token.check()
                State.Ready(offer, target)
            } catch (_: UpdateCancelled) { State.Available(offer) }
              catch (error: UpdateFailure) { State.Failed(error.reason, offer) }
              catch (_: Exception) { State.Failed(UpdateReason.Network, offer) }
            synchronized(this) {
                // A cancel arriving after the final hash still wins until Ready is published.
                try { token.check() } catch (_: UpdateCancelled) { result = State.Available(offer) }
                if (result !is State.Ready) file?.delete()
                cancellation = null
                publish(result)
            }
        }
    }

    fun cancel() {
        val token = synchronized(this) { cancellation }
        token?.cancel()
    }

    fun install(activity: Activity) {
        // JNI can originate on Qt's thread; Android permission UI belongs on the main thread.
        activity.runOnUiThread { beginInstall(activity) }
    }

    @Synchronized private fun beginInstall(activity: Activity) {
        if (busy()) return
        val ready = when (val state = current) {
            is State.Ready -> state
            is State.NeedsPermission -> State.Ready(state.offer, state.file)
            else -> return
        }
        if (!activity.packageManager.canRequestPackageInstalls()) {
            publish(State.NeedsPermission(ready.offer, ready.file))
            try {
                activity.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:${activity.packageName}")))
            } catch (_: Exception) { publish(State.Failed(UpdateReason.InstallFailed, ready.offer)) }
            return
        }
        val app = activity.applicationContext
        publish(State.Installing(ready.offer))
        executor.execute { stageInstall(app, ready) }
    }

    private fun stageInstall(context: Context, ready: State.Ready) {
        val installer = context.packageManager.packageInstaller
        var sessionId = -1
        try {
            // Cache eviction or modification while permission settings were open must not install a different file.
            if (!UpdateFiles.verify(ready.file, ready.offer)) {
                ready.file.delete()
                throw UpdateFailure(UpdateReason.Damaged)
            }
            val parameters = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
                setAppPackageName(context.packageName)
                setInstallReason(PackageManager.INSTALL_REASON_USER)
                setSize(ready.offer.size)
                setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED)
            }
            sessionId = installer.createSession(parameters)
            synchronized(this) { installSession = sessionId }
            installer.openSession(sessionId).use { session ->
                // openWrite may reclaim cache space. Hold the input descriptor before it can unlink our APK.
                ready.file.inputStream().use { input ->
                    session.openWrite("base.apk", 0, ready.offer.size).use { output ->
                        input.copyTo(output)
                        session.fsync(output)
                    }
                }
                val callback = UpdateInstallReceiver.callback(context, sessionId, ready.offer)
                val pending = PendingIntent.getBroadcast(context, sessionId, callback,
                    PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE)
                session.commit(pending.intentSender)
            }
        } catch (error: Exception) {
            if (sessionId >= 0) runCatching { installer.abandonSession(sessionId) }
            synchronized(this) {
                installSession = -2
                publish(State.Failed((error as? UpdateFailure)?.reason ?: UpdateReason.InstallFailed, ready.offer))
            }
        }
    }

    @Synchronized fun refresh(context: Context) {
        initialize(context)
        val state = current as? State.NeedsPermission ?: return
        if (context.packageManager.canRequestPackageInstalls()) publish(State.Ready(state.offer, state.file))
    }

    /** The callback carries the offer so user cancellation also recovers after process recreation. */
    @Synchronized fun installResult(context: Context, session: Int, offer: UpdateOffer, status: Int, action: Intent?) {
        initialize(context, false)
        if (!initialized || current is State.Unsupported || (installSession != -1 && installSession != session)) return
        val file = File(context.cacheDir, "updates/${offer.versionCode}.apk")
        when (status) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                installSession = session
                publish(State.Installing(offer))
                try {
                    if (action == null) throw IOException("Missing installer action")
                    context.startActivity(action.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                } catch (_: Exception) {
                    installSession = -2
                    runCatching { context.packageManager.packageInstaller.abandonSession(session) }
                    publish(State.Failed(UpdateReason.InstallFailed, offer))
                }
            }
            PackageInstaller.STATUS_SUCCESS -> Unit // Android replaces this process with the new package.
            PackageInstaller.STATUS_FAILURE_ABORTED -> {
                installSession = -2
                publish(if (file.isFile && file.length() == offer.size) State.Ready(offer, file)
                    else State.Failed(UpdateReason.Damaged, offer))
            }
            else -> {
                installSession = -2
                val reason = if (status == PackageInstaller.STATUS_FAILURE_CONFLICT ||
                    status == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE) UpdateReason.Incompatible else UpdateReason.InstallFailed
                publish(State.Failed(reason, offer))
            }
        }
    }

    fun offer(): UpdateOffer? = when (val state = current) {
        is State.Available -> state.offer
        is State.Downloading -> state.offer
        is State.Ready -> state.offer
        is State.NeedsPermission -> state.offer
        is State.Installing -> state.offer
        is State.Failed -> state.offer
        else -> null
    }
}
