// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.annotation.SuppressLint
import android.content.ComponentName
import android.content.ContentUris
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import android.service.quicksettings.TileService
import android.util.Log
import android.system.Os
import java.io.File
import org.json.JSONObject
import rikka.shizuku.Shizuku
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.TimeoutException

/** Stable JNI entry points. Starts originate in a visible activity, a tile click, or Shizuku's binder delivery. */
@SuppressLint("StaticFieldLeak") // App context only; the active service clears itself in onDestroy.
object Processing {
    @Volatile private var app: Context? = null
    @Volatile private var initializationError: String? = null
    @Volatile internal var service: ProcessingService? = null
    private val main by lazy { Handler(Looper.getMainLooper()) }
    private val io by lazy { Executors.newSingleThreadExecutor() }
    @Volatile private var notifiedState: ProcessingStatus? = null
    private var vstTestRunning = false // Main thread only; refuse starts until the test finishes.

    @Synchronized internal fun initialize(context: Context) {
        if (app != null) return
        app = context.applicationContext
        try { ProcessingPaths.prepare(context.applicationContext) }
        catch (error: Throwable) {
            initializationError = error.stackTraceToString()
            Log.e("EqapoProcessing", "Native initialization failed", error)
            ProcessingState.reset(ProcessingStatus.Failed, requireNotNull(initializationError))
        }
        ProcessingState.addListener {
            runCatching { requireNotNull(app).contentResolver.notifyChange(ProcessingProvider.STATE_URI, null) }
                .onFailure { Log.w("EqapoProcessing", "State notification failed", it) }
            val state = ProcessingState.state
            if (state != notifiedState) {
                notifiedState = state
                main.post {
                    service?.updateNotification()
                    runCatching { TileService.requestListeningState(requireNotNull(app), ComponentName(requireNotNull(app), ProcessingTile::class.java)) }
                }
            }
        }
        Shizuku.addBinderReceivedListenerSticky {
            refreshAvailability()
            resumeIfWanted()
        }
        Shizuku.addBinderDeadListener {
            main.post {
                ProcessingState.reset(ProcessingStatus.ShizukuNotRunning, "Shizuku disconnected")
                service?.requestStop()
            }
        }
        Shizuku.addRequestPermissionResultListener { _, _ -> refreshAvailability() }
        refreshAvailability()
    }

    private fun onMain(action: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) action() else main.post(action)
    }

    private fun availability(context: Context): Pair<ProcessingStatus, String>? {
        if (!Shizuku.pingBinder()) {
            val installed = try {
                context.packageManager.getPackageInfo("moe.shizuku.privileged.api", PackageManager.PackageInfoFlags.of(0))
                true
            } catch (_: PackageManager.NameNotFoundException) { false }
            return if (installed) ProcessingStatus.ShizukuNotRunning to "Shizuku is not running"
                else ProcessingStatus.ShizukuMissing to "Shizuku is not installed"
        }
        if (Shizuku.isPreV11()) return ProcessingStatus.Failed to "Update Shizuku"
        if (Shizuku.checkSelfPermission() != PackageManager.PERMISSION_GRANTED)
            return ProcessingStatus.ShizukuPermissionNeeded to "Shizuku permission needed; request again if its dialog did not appear"
        if (Shizuku.getUid() !in ShellIdentity.PRIVILEGED_UIDS) return ProcessingStatus.Failed to
            "Run Shizuku as shell UID 2000 (over adb) or as root UID 0"
        return null
    }

    internal fun refreshAvailability() = onMain {
        if (ProcessingState.state !in setOf(ProcessingStatus.Off, ProcessingStatus.ShizukuMissing,
                ProcessingStatus.ShizukuNotRunning, ProcessingStatus.ShizukuPermissionNeeded)) return@onMain
        val context = app ?: return@onMain
        try {
            val missing = availability(context)
            ProcessingState.reset(missing?.first ?: ProcessingStatus.Off, missing?.second ?: "")
        } catch (error: Throwable) { ProcessingState.reset(ProcessingStatus.Failed, error.stackTraceToString()) }
    }

    /** The user turns processing on (the Editor's switch, the tile). */
    @JvmStatic fun start(context: Context) = onMain {
        rememberWish(context, true)
        startSession(context, automatic = false)
    }

    /**
     * Shizuku has just handed over its binder (its server started, or this process did). If the user
     * left processing on and the setting allows it, turn it back on. Shizuku put this app on the
     * temporary power allowlist before calling, so the foreground service may start from here.
     */
    private fun resumeIfWanted() = onMain {
        val context = app ?: return@onMain
        val files = context.filesDir
        if (!ProcessingResume.shouldResume(ProcessingResume.enabled(files), ProcessingResume.wanted(files), ProcessingState.state))
            return@onMain
        Log.i("EqapoProcessing", "Turning processing back on after a restart")
        startSession(context, automatic = true)
    }

    private fun rememberWish(context: Context, on: Boolean) {
        try { ProcessingResume.setWanted(context.applicationContext.filesDir, on) }
        catch (error: Throwable) { Log.w("EqapoProcessing", "Cannot remember whether processing is wanted", error) }
    }

    private fun startSession(context: Context, automatic: Boolean) {
        initialize(context)
        if (vstTestRunning || ProcessingState.state == ProcessingStatus.On || ProcessingState.state == ProcessingStatus.Starting) return
        try {
            initializationError?.let { error(it) }
            ProcessingPaths.error()?.let { error(it) }
            val missing = availability(context)
            if (missing != null) { ProcessingState.reset(missing.first, missing.second); return }
            val token = ProcessingState.begin()
            try {
                // Do this in the tile click / visible activity callback, or in Shizuku's binder
                // delivery while its temporary allowlist lasts; never after an asynchronous bind.
                context.startForegroundService(Intent(context, ProcessingService::class.java)
                    .setAction(ProcessingService.START).putExtra(ProcessingService.TOKEN, token))
            } catch (error: Throwable) {
                // A refused automatic start is not the user's failure: stay Off and keep the wish.
                if (automatic) {
                    Log.w("EqapoProcessing", "Processing could not be turned back on", error)
                    ProcessingState.reset(ProcessingStatus.Off, "")
                } else ProcessingState.fail(token, error.stackTraceToString())
            }
        } catch (error: Throwable) { ProcessingState.reset(ProcessingStatus.Failed, error.stackTraceToString()) }
    }

    /** The user turns processing off (the Editor's switch, the tile, the notification). */
    @JvmStatic fun stop(context: Context) = onMain {
        rememberWish(context, false)
        ProcessingState.reset(ProcessingStatus.Off, "Stopped")
        val current = service
        if (current != null) current.requestStop()
        else context.stopService(Intent(context, ProcessingService::class.java))
    }

    @JvmStatic fun requestShizukuPermission() = onMain {
        if (app == null) return@onMain
        try {
            if (!Shizuku.pingBinder()) { refreshAvailability(); return@onMain }
            if (Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED) { refreshAvailability(); return@onMain }
            ProcessingState.reset(ProcessingStatus.ShizukuPermissionNeeded, "Waiting for Shizuku permission")
            // No sticky 'request in flight' flag: Android 17/Shizuku may drop the first dialog.
            Shizuku.requestPermission(71)
        } catch (error: Throwable) {
            Log.e("EqapoProcessing", "Permission request failed", error)
            val state = if (Shizuku.pingBinder()) ProcessingStatus.ShizukuPermissionNeeded else ProcessingStatus.ShizukuNotRunning
            ProcessingState.reset(state, error.toString())
        }
    }

    /** Called in the UI process before QApplication; never initialize the session owner here. */
    @JvmStatic fun prepareEditorPaths(config: String, wisdom: String): Boolean {
        return try {
            check(ProcessingPaths.verifyEditor(ProcessingClient.context(), config, wisdom)) { ProcessingPaths.error() ?: "Path verification failed" }
            true
        } catch (error: Throwable) {
            Log.e("EqapoProcessing", "Editor/service path verification failed", error)
            ProcessingClient.editorPathsFailed(error.stackTraceToString())
            false
        }
    }

    internal fun editorPathsFailed(reason: String) = onMain {
        initializationError = reason
        ProcessingState.reset(ProcessingStatus.Failed, reason)
        service?.requestStop()
    }

    @JvmStatic fun snapshot(): String {
        val value = ProcessingState.current
        return JSONObject().put("state", value.state.name).put("detail", value.detail)
            .put("stats", JSONObject(value.stats)).put("lastError", value.lastError).toString()
    }

    internal fun writeSnapshot(context: Context) {
        io.execute {
            try { writeDownload(context, "eqapoxt-processing.json", snapshot()) }
            catch (error: Throwable) { Log.e("EqapoProcessing", "Snapshot export failed", error) }
        }
    }

    internal fun writeVstSelfTest(context: Context) = onMain {
        if (vstTestRunning) return@onMain
        val refused = VstSelfTest.refuses(ProcessingState.state)
        vstTestRunning = true
        io.execute {
            try {
                val worker = File(context.applicationInfo.nativeLibraryDir, VstSelfTest.workerName)
                val fixture = File(context.applicationInfo.nativeLibraryDir, VstSelfTest.pluginName)
                val blocked = refused || VstSelfTest.refuses(ProcessingState.state)
                val refusal = VstSelfTest.failure("An audio session is starting or running")
                fun test(plugin: File): String = try {
                    NativeSession.nativeVstSelfTest(plugin.absolutePath, context.cacheDir.absolutePath)
                } catch (_: Throwable) { VstSelfTest.failure("Cannot run native VST self-test") }
                val nativeResult = if (blocked) refusal else test(fixture)
                val privateResult = if (blocked) refusal else try {
                    val directory = File(context.filesDir, VstSelfTest.privateDirectory)
                    check(directory.isDirectory || directory.mkdirs())
                    Os.chmod(directory.absolutePath, 448) // 0700
                    val plugin = File(directory, VstSelfTest.pluginName)
                    val temporary = File(directory, "${VstSelfTest.pluginName}.tmp")
                    try {
                        check(!temporary.exists() || temporary.delete())
                        check(temporary.createNewFile())
                        Os.chmod(temporary.absolutePath, 384) // 0600 while copying; never executable.
                        fixture.inputStream().use { input -> temporary.outputStream().use { input.copyTo(it) } }
                        // The form an imported plug-in has: read-only. Android 17 requires that of
                        // native libraries loaded with System.load() by apps targeting SDK 37.
                        Os.chmod(temporary.absolutePath, 256) // 0400
                        Os.rename(temporary.absolutePath, plugin.absolutePath)
                    } catch (error: Throwable) {
                        runCatching { temporary.delete() }
                        throw error
                    }
                    test(plugin)
                } catch (_: Throwable) { VstSelfTest.failure("Cannot copy the private self-test plug-in") }
                val windowsResult = firstWindowsPlugin(context)?.let { plugin ->
                    val future = VstEditSessions.submitSelfTest(context, plugin.absolutePath)
                    try {
                        future.get(150, TimeUnit.SECONDS)
                    } catch (_: TimeoutException) {
                        future.cancel(true)
                        VstSelfTest.windowsFailure("Windows plug-in edit self-test timed out")
                    } catch (_: InterruptedException) {
                        future.cancel(true)
                        Thread.currentThread().interrupt()
                        VstSelfTest.windowsFailure("Windows plug-in edit self-test was interrupted")
                    } catch (_: Throwable) {
                        VstSelfTest.windowsFailure("Cannot run the Windows plug-in edit self-test")
                    }
                } ?: VstSelfTest.windowsSkipped
                val report = VstSelfTest.report(worker.absolutePath, worker.isFile, nativeResult, privateResult,
                    windowsResult)
                Log.i("EqapoProcessing", "VSTTEST $report")
                writeDownload(context, VstSelfTest.reportName, report)
            } catch (error: Throwable) { Log.e("EqapoProcessing", "VST self-test export failed", error) }
            finally { main.post { vstTestRunning = false } }
        }
    }

    private fun firstWindowsPlugin(context: Context): File? {
        val folder = VstRuntime.windowsPluginFolder(context)
        if (folder.isEmpty()) return null
        return File(folder).listFiles()?.filter { file ->
            (file.isFile && file.extension.equals("dll", ignoreCase = true)) ||
                ((file.isFile || file.isDirectory) && file.extension.equals("vst3", ignoreCase = true))
        }?.sortedBy { it.name }?.firstOrNull()
    }

    private fun writeDownload(context: Context, name: String, contents: String) {
        val resolver = context.applicationContext.contentResolver
        val collection = MediaStore.Downloads.EXTERNAL_CONTENT_URI
        val existing = resolver.query(collection, arrayOf(MediaStore.MediaColumns._ID),
            "${MediaStore.MediaColumns.DISPLAY_NAME}=? AND ${MediaStore.MediaColumns.RELATIVE_PATH}=? AND ${MediaStore.MediaColumns.OWNER_PACKAGE_NAME}=?",
            arrayOf(name, "Download/", context.packageName), null)?.use {
            if (it.moveToFirst()) ContentUris.withAppendedId(collection, it.getLong(0)) else null
        }
        val uri = existing ?: requireNotNull(resolver.insert(collection, ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, name)
            put(MediaStore.MediaColumns.RELATIVE_PATH, "Download/")
            put(MediaStore.MediaColumns.MIME_TYPE, "application/json")
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        }))
        try {
            requireNotNull(resolver.openOutputStream(uri, "rwt")).bufferedWriter().use { it.write(contents) }
            resolver.update(uri, ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING, 0) }, null, null)
            Log.i("EqapoProcessing", "Snapshot written to $uri")
        } catch (error: Throwable) {
            if (existing == null) resolver.delete(uri, null, null)
            throw error
        }
    }

    internal fun stateText(context: Context): String = context.getString(when (ProcessingState.state) {
        ProcessingStatus.On -> R.string.processing_on
        ProcessingStatus.ShizukuMissing, ProcessingStatus.ShizukuNotRunning -> R.string.processing_shizuku_not_running
        ProcessingStatus.ShizukuPermissionNeeded -> R.string.processing_shizuku_permission_needed
        else -> R.string.processing_off
    })
}
