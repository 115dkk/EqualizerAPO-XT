// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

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
        val worker = File(context.applicationInfo.nativeLibraryDir, VstSelfTest.workerName)
        if (worker.isFile) Os.setenv("EAPO_XT_VST_WORKER", worker.absolutePath, true)
        NativeSession.ensureLoaded() // Observer registration must precede ANY FilterEngine.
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
