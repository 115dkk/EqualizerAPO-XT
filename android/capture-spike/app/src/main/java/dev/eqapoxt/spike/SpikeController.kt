package dev.eqapoxt.spike

import android.content.ComponentName
import android.content.ContentUris
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.os.Binder
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.Process
import android.provider.MediaStore
import rikka.shizuku.Shizuku
import java.util.Locale
import java.util.concurrent.CompletableFuture
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong

class SpikeController private constructor(context: Context) {
    enum class Mode { HELPER_PLAYS, APP_PLAYS }
    private val context = context.applicationContext
    private val main = Handler(Looper.getMainLooper())
    private val work = Executors.newSingleThreadScheduledExecutor()
    private val generation = AtomicLong()
    private val clientToken = Binder()
    @Volatile private var listener: ((String) -> Unit)? = null
    @Volatile private var message = "Ready. Start Shizuku over adb, then grant permission."
    @Volatile private var helperText = "Helper not connected"
    @Volatile private var appText = "App playback inactive"
    @Volatile private var latencyText = "Latency not measured. Use the speaker in a quiet room; pause other media."
    @Volatile private var lastError = ""
    @Volatile private var mode = Mode.HELPER_PLAYS
    @Volatile private var active = false
    @Volatile private var effect = false
    @Volatile private var testing = false
    @Volatile private var serviceWanted = false
    @Volatile private var serviceReady: CompletableFuture<Unit>? = null
    @Volatile private var serviceStopped = CompletableFuture.completedFuture(Unit)
    @Volatile private var remote: CaptureBinder.Remote? = null
    @Volatile private var binding: CompletableFuture<CaptureBinder.Remote>? = null
    private var player: AppPlayer? = null
    private val args = Shizuku.UserServiceArgs(ComponentName(this.context, CaptureHelper::class.java))
        .daemon(false).processNameSuffix("capture").tag("capture-spike").version(1).debuggable(true)

    private val connection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName, service: IBinder) {
            try {
                service.linkToDeath({ helperDied(service) }, 0)
                val helper = CaptureBinder.Remote(service)
                remote = helper
                binding?.complete(helper)
                publish()
            } catch (error: Throwable) {
                binding?.completeExceptionally(error)
            }
        }
        override fun onServiceDisconnected(name: ComponentName) { remote?.let { helperDied(it.binder) } }
    }

    init {
        Shizuku.addBinderReceivedListenerSticky { publish() }
        Shizuku.addBinderDeadListener {
            message = "Shizuku disconnected"
            generation.incrementAndGet()
            work.execute { shutdownAfterError(IllegalStateException("Shizuku disconnected")) }
        }
        Shizuku.addRequestPermissionResultListener { _, result ->
            message = if (result == PackageManager.PERMISSION_GRANTED) "Shizuku permission granted" else "Shizuku permission denied"
            publish()
        }
        work.scheduleWithFixedDelay({
            if (active && !testing) {
                try { refreshHelper(); checkSession() } catch (error: Throwable) { shutdownAfterError(error) }
                publish()
            }
        }, 1, 1, TimeUnit.SECONDS)
    }

    fun setListener(listener: ((String) -> Unit)?) {
        this.listener = listener
        if (listener == null && testing) generation.incrementAndGet()
        listener?.invoke(reportText())
    }

    fun requestShizuku() {
        main.post {
            try {
                check(Shizuku.pingBinder()) { "Start Shizuku over adb first" }
                check(!Shizuku.isPreV11()) { "Update Shizuku" }
                if (Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED) message = "Shizuku permission already granted"
                else Shizuku.requestPermission(10)
            } catch (error: Throwable) { lastError = error.stackTraceToString() }
            publish()
        }
    }

    fun start(mode: Mode) {
        val request = generation.incrementAndGet()
        work.execute {
            if (request != generation.get()) return@execute
            try {
                this.mode = mode
                lastError = ""
                ensureService()
                ensureHelper()
                checkCurrent(request)
                stopSession()
                startSession(mode)
                checkCurrent(request)
                message = "Processing in $mode"
            } catch (error: Throwable) { shutdownAfterError(error) }
            publish()
        }
    }

    fun stop() {
        generation.incrementAndGet()
        work.execute {
            try {
                stopSession()
                message = "Stopped; policy unregistered"
            } catch (error: Throwable) { lastError = error.stackTraceToString() }
            finally { stopService() }
            publish()
        }
    }

    fun toggleEffect() {
        work.execute {
            try {
                effect = !effect
                remote?.setEffect(effect)
                player?.effect = effect
                message = if (effect) "800 Hz low-pass enabled" else "Low-pass bypassed"
            } catch (error: Throwable) { shutdownAfterError(error) }
            publish()
        }
    }

    private fun ensureHelper(): CaptureBinder.Remote {
        remote?.takeIf { it.binder.isBinderAlive }?.let { return it }
        check(Shizuku.pingBinder()) { "Start Shizuku over adb first" }
        check(Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED) { "Grant Shizuku permission first" }
        val pending = CompletableFuture<CaptureBinder.Remote>()
        binding = pending
        main.post {
            try { Shizuku.bindUserService(args, connection) }
            catch (error: Throwable) { pending.completeExceptionally(error) }
        }
        return pending.get(15, TimeUnit.SECONDS)
    }

    private fun ensureService() {
        if (serviceWanted && serviceReady?.isDone == true) return
        serviceWanted = true
        val ready = CompletableFuture<Unit>()
        serviceReady = ready
        serviceStopped = CompletableFuture()
        main.post {
            try { context.startForegroundService(Intent(context, PlaybackService::class.java)) }
            catch (error: Throwable) { ready.completeExceptionally(error) }
        }
        ready.get(8, TimeUnit.SECONDS)
    }

    internal fun onServiceReady() { serviceReady?.complete(Unit) }
    internal fun onServiceDestroyed() {
        serviceReady = null
        serviceStopped.complete(Unit)
        if (serviceWanted) stop()
    }
    private fun stopService() {
        serviceWanted = false
        serviceReady = null
        val stopped = serviceStopped
        main.post {
            try {
                if (!context.stopService(Intent(context, PlaybackService::class.java))) stopped.complete(Unit)
            } catch (error: Throwable) { stopped.completeExceptionally(error) }
        }
        // Wait for destruction before allowing a queued start to reuse the service lifecycle.
        runCatching { stopped.get(8, TimeUnit.SECONDS) }.onFailure { lastError += "\nForeground service stop: $it" }
    }

    private fun startSession(mode: Mode, applyEffect: Boolean = effect) {
        val helper = ensureHelper()
        helper.setEffect(applyEffect)
        val shared = helper.start(mode.ordinal, Process.myUid(), clientToken)
        if (mode == Mode.APP_PLAYS) {
            val app = AppPlayer(context, requireNotNull(shared) { "Helper returned no shared memory" })
            player = app
            app.effect = applyEffect
            app.start()
        } else {
            shared?.close()
            player = null
            appText = "Playback is in the helper"
        }
        active = true
        refreshHelper()
        checkSession()
    }

    private fun stopSession() {
        active = false
        var failure: Throwable? = null
        try {
            remote?.let { helper ->
                // Preserve the final counters before the producer unmaps the ring.
                runCatching { refreshHelper() }
                helper.stop()
                runCatching { refreshHelper() }
            }
        } catch (error: Throwable) { failure = error }
        try {
            player?.let { appText = it.status; it.close() }
        } catch (error: Throwable) {
            if (failure == null) failure = error else failure.addSuppressed(error)
        } finally { player = null }
        failure?.let { throw it }
    }

    private fun refreshHelper(): Bundle {
        val snapshot = requireNotNull(remote).status()
        helperText = "helper UID=${snapshot.getInt("uid")}; running=${snapshot.getBoolean("running")}\n" +
            "${snapshot.getString("registration")}\n${snapshot.getString("record")}\n${snapshot.getString("track")}\n" +
            "captured frames=${snapshot.getLong("frames")}; ${snapshot.getString("level")}\n${snapshot.getString("ring")}\n${snapshot.getString("error") ?: ""}"
        player?.let { appText = it.status }
        return snapshot
    }

    private fun checkSession() {
        val snapshot = refreshHelper()
        check(snapshot.getBoolean("running")) { "Helper stopped: ${snapshot.getString("error")}" }
        player?.let { check(it.running) { "App playback failed: ${it.error}" } }
    }

    private fun helperDied(binder: IBinder) {
        if (remote?.binder != binder) return
        remote = null
        generation.incrementAndGet()
        work.execute { shutdownAfterError(IllegalStateException("Helper process died; Android should remove its policy. Players may pause.")) }
    }

    private fun shutdownAfterError(error: Throwable) {
        lastError = error.stackTraceToString()
        runCatching { stopSession() }.onFailure { lastError += "\nCleanup: ${it.stackTraceToString()}" }
        stopService()
        message = "Session stopped after failure"
        publish()
    }

    private fun checkCurrent(request: Long) {
        check(generation.get() == request) { "Operation cancelled" }
    }

    fun runLatencyTest() {
        val request = generation.incrementAndGet()
        work.execute {
            if (request != generation.get()) return@execute
            val selectedMode = mode
            val wasActive = active
            testing = true
            val baseline = mutableListOf<Double>()
            val rerouted = mutableListOf<Double>()
            val details = StringBuilder()
            try {
                check(context.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
                    "Grant microphone permission first"
                }
                ensureService()
                val helper = ensureHelper()
                checkCurrent(request)
                stopSession()
                latencyText = "$selectedMode: measuring policy-off baseline. Keep the activity visible.\n" +
                    "Use the speaker, pause other audio, and keep media volume unchanged. Low-pass is disabled for this test."
                publish()
                for (phase in 0..1) {
                    if (phase == 1) {
                        startSession(selectedMode, false)
                        // Allow output buffer negotiation before timing clicks.
                        Thread.sleep(500)
                    }
                    repeat(5) { index ->
                        checkCurrent(request)
                        if (phase == 1) checkSession()
                        val trial = MicLatency.trial(context, { generation.get() != request || listener == null }) {
                            if (selectedMode == Mode.HELPER_PLAYS) PcmAudio.click(context) else helper.playClick()
                        }
                        val target = if (phase == 0) baseline else rerouted
                        trial.milliseconds?.let { target += it }
                        details.append("${if (phase == 0) "off" else "on"} ${index + 1}: ${trial.milliseconds ?: "invalid"} ms; ${trial.note}\n")
                        latencyText = "$selectedMode, low-pass off\n$details"
                        publish()
                    }
                    if (phase == 0) {
                        latencyText += "Policy-off baseline complete. Registering reroute."
                        publish()
                    }
                }
                fun summary(name: String, values: List<Double>): String {
                    if (values.isEmpty()) return "$name: 0/5 valid clicks"
                    val s = ClickDetector.summarize(values)
                    return String.format(Locale.US, "%s: %d/5 valid; median %.2f ms; min %.2f; max %.2f; spread %.2f ms",
                        name, values.size, s.median, s.minimum, s.maximum, s.spread)
                }
                val difference = if (baseline.size == 5 && rerouted.size == 5) String.format(Locale.US,
                    "Added reroute latency: %.2f ms", ClickDetector.summarize(rerouted).median - ClickDetector.summarize(baseline).median)
                else "Added latency not reported: all ten clicks must be valid."
                latencyText = "$selectedMode, low-pass off\n${summary("Policy off", baseline)}\n${summary("Policy on", rerouted)}\n" +
                    "$difference\nAcoustic measurement includes microphone/device delay; subtraction assumes an unchanged route.\n$details"
                stopSession()
                checkCurrent(request)
                if (wasActive) startSession(selectedMode) else stopService()
                message = "Latency test finished"
            } catch (error: Throwable) {
                latencyText += "\nLatency test aborted: ${error.message}"
                shutdownAfterError(error)
            } finally {
                testing = false
                publish()
            }
        }
    }

    fun writeReport() {
        work.execute {
            try {
                if (active) refreshHelper()
                val resolver = context.contentResolver
                val collection = MediaStore.Downloads.EXTERNAL_CONTENT_URI
                val name = "eqapoxt-capture-spike-report.txt"
                val selection = "${MediaStore.MediaColumns.DISPLAY_NAME}=? AND ${MediaStore.MediaColumns.RELATIVE_PATH}=? AND " +
                    "${MediaStore.MediaColumns.OWNER_PACKAGE_NAME}=?"
                val existing = resolver.query(collection, arrayOf(MediaStore.MediaColumns._ID), selection,
                    arrayOf(name, "Download/", context.packageName), null)?.use { cursor ->
                    if (cursor.moveToFirst()) ContentUris.withAppendedId(collection, cursor.getLong(0)) else null
                }
                val uri = existing ?: requireNotNull(resolver.insert(collection, ContentValues().apply {
                    put(MediaStore.MediaColumns.DISPLAY_NAME, name)
                    put(MediaStore.MediaColumns.MIME_TYPE, "text/plain")
                    put(MediaStore.MediaColumns.RELATIVE_PATH, "Download/")
                    put(MediaStore.MediaColumns.IS_PENDING, 1)
                })) { "Cannot create Download report" }
                try {
                    requireNotNull(resolver.openOutputStream(uri, "rwt")).bufferedWriter().use { it.write(reportText()) }
                    resolver.update(uri, ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING, 0) }, null, null)
                } catch (error: Throwable) {
                    if (existing == null) resolver.delete(uri, null, null)
                    throw error
                }
                message = "Wrote Download/$name\n$uri"
            } catch (error: Throwable) { lastError = error.stackTraceToString() }
            publish()
        }
    }

    private fun reportText(): String {
        val shizuku = runCatching {
            "Shizuku alive=${Shizuku.pingBinder()}; permission=" +
                if (Shizuku.pingBinder()) "${Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED}; server UID=${Shizuku.getUid()}"
                else "unavailable"
        }.getOrElse { "Shizuku: $it" }
        return "EQ APO XT capture spike 0.1\nAndroid ${Build.VERSION.RELEASE} / SDK ${Build.VERSION.SDK_INT}\n" +
            "${Build.MANUFACTURER} ${Build.MODEL}\nBuild ${Build.FINGERPRINT}\nApp UID=${Process.myUid()}\n" +
            "$shizuku\nMode=$mode; active=$active; low-pass=$effect; testing=$testing\n$message\n\n" +
            "$helperText\n$appText\n\n$latencyText\n\n$lastError\n" +
            "Scope: MEDIA/GAME/UNKNOWN player mixes; 48 kHz stereo PCM16; no MediaProjection.\n" +
            "Calls, alarms, protected/offloaded or vendor-specific routes are not proven by this spike.\n"
    }

    private fun publish() { listener?.invoke(reportText()) }

    companion object {
        @Volatile private var instance: SpikeController? = null
        fun get(context: Context): SpikeController = instance ?: synchronized(this) {
            instance ?: SpikeController(context).also { instance = it }
        }
    }
}
