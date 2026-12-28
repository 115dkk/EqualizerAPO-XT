// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Application
import android.content.Context
import android.system.Os
import java.io.File

/** Qt's Android AppDataLocation is Context.filesDir. C++ verifies both canonical
 * paths before constructing QApplication/FilterEngine. No activity is needed by a tile start.
 */
internal object ProcessingPaths {
    data class Directories(val config: String, val wisdom: String)
    @Volatile private var directories: Directories? = null
    @Volatile private var mismatch: String? = null

    /** One line the Wine host filters write: instances, delivered and missed blocks. */
    fun hostStatus(context: Context) = File(context.cacheDir, "vst-winehost-status.txt")

    @Synchronized
    fun prepare(context: Context): Directories {
        mismatch?.let { error(it) }
        directories?.let { return it }
        val config = File(context.filesDir, "config")
        val wisdom = File(context.filesDir, "fftw-wisdom")
        check(config.isDirectory || config.mkdirs()) { "Cannot create configuration directory" }
        check(wisdom.isDirectory || wisdom.mkdirs()) { "Cannot create FFTW wisdom directory" }
        val initial = File(config, "config.txt")
        if (!initial.exists()) initial.createNewFile() // Empty bypass config; never replace user edits.
        check(initial.isFile && initial.canRead()) { "config.txt is not a readable file" }
        val paths = Directories(config.canonicalPath, wisdom.canonicalPath)
        Os.setenv("EAPO_XT_FFTW_WISDOM_DIR", paths.wisdom, true)
        val plugins = File(context.filesDir, "plugins")
        check(plugins.isDirectory || plugins.mkdirs()) { "Cannot create plug-in directory" }
        val processing = Application.getProcessName() == "${context.packageName}:processing"
        // The cards write a library relative to this folder; the engine that plays the sound
        // reads it from there. The Editor resolves its cards' files itself.
        if (processing) Os.setenv("EAPO_XT_VST_PLUGIN_DIR", plugins.canonicalPath, true)
        val worker = File(context.applicationInfo.nativeLibraryDir, VstSelfTest.workerName)
        if (worker.isFile) Os.setenv("EAPO_XT_VST_WORKER", worker.absolutePath, true)
        // The runtime for Linux and Windows plug-ins, when the package carries one. The variables
        // name the folder of this package's runtime whether or not it is unpacked yet: the native
        // side treats a missing folder as 'no runtime' each time it starts a plug-in.
        val runtimeId = VstRuntime.packagedId(context)
        if (runtimeId != null) {
            val native = context.applicationInfo.nativeLibraryDir
            val runtime = VstRuntime.directory(context, runtimeId).absolutePath
            VstRuntime.prepare(context)
            Os.setenv("EAPO_XT_VST_GLIBC_LOADER", "$native/libvst_rtld.so", true)
            Os.setenv("EAPO_XT_VST_GLIBC_LIBRARY_DIR", "$runtime/runtime/files/lib", true)
            Os.setenv("EAPO_XT_VST_GLIBC_WORKER", "$runtime/runtime/files/worker", true)
            Os.setenv("EAPO_XT_WINE_HOST_NATIVE", native, true)
            Os.setenv("EAPO_XT_WINE_HOST_PAYLOAD", runtime, true)
            if (processing) {
                Os.setenv("EAPO_XT_WINE_HOST_STATUS", hostStatus(context).absolutePath, true)
                var wasReady = VstRuntime.current == VstRuntime.State.Ready
                VstRuntime.addListener {
                    val ready = VstRuntime.current == VstRuntime.State.Ready
                    if (ready && !wasReady) initial.setLastModified(System.currentTimeMillis())
                    wasReady = ready
                }
            }
        }
        NativeSession.ensureLoaded() // Observer registration must precede ANY FilterEngine.
        if (runtimeId != null && VstRuntime.current != VstRuntime.State.Ready && VstRuntime.hasOlderRuntime(context, runtimeId))
            VstRuntime.unpack(context)
        directories = paths
        return paths
    }

    @Synchronized
    fun verifyEditor(context: Context, config: String, wisdom: String): Boolean {
        val paths = prepare(context)
        if (File(config).canonicalPath != paths.config || File(wisdom).canonicalPath != paths.wisdom) {
            mismatch = "Editor/service paths differ: Editor=$config,$wisdom; service=${paths.config},${paths.wisdom}"
            return false
        }
        return true
    }

    fun error(): String? = mismatch
}
