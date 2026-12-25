// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.annotation.SuppressLint
import android.content.Context
import android.os.FileObserver
import java.io.EOFException
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.RandomAccessFile
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.SimpleFileVisitor
import java.nio.file.FileVisitResult
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.nio.file.attribute.BasicFileAttributes
import java.nio.file.attribute.PosixFilePermissions
import java.security.DigestInputStream
import java.security.MessageDigest
import java.util.concurrent.CopyOnWriteArraySet
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.zip.ZipException
import java.util.zip.ZipInputStream

internal object VstRuntime {
    enum class Reason { Storage, Damaged, Other }
    sealed class State {
        data object Absent : State()
        data class Unpacking(val done: Long, val total: Long) : State()
        data object Ready : State()
        data class Failed(val reason: Reason) : State()
    }

    @Volatile var current: State = State.Absent
        private set
    @Volatile var total: Long = 0
        private set
    private val listeners = CopyOnWriteArraySet<() -> Unit>()
    private val executor = Executors.newSingleThreadExecutor { task -> Thread(task, "VstRuntime") }
    private val running = AtomicBoolean()
    private var initialized = false
    private var observer: FileObserver? = null

    fun addListener(listener: () -> Unit) { listeners.add(listener) }
    fun removeListener(listener: () -> Unit) { listeners.remove(listener) }
    private fun publish(state: State) {
        if (current == state) return
        current = state
        for (listener in listeners) runCatching { listener() }
    }

    fun packagedId(context: Context): String? = try {
        val text = context.assets.open("vst-runtime.sha256").use { readSmall(it, 65) }
        val native = File(context.applicationInfo.nativeLibraryDir)
        if (listOf("libvst_rtld.so", "libvst_wine.so", "libvst_wineserver.so").all { File(native, it).isFile })
            parseId(text) else null
    } catch (_: IOException) { null }

    fun packagedSize(context: Context): Long = try {
        context.assets.open("vst-runtime.size").use { readSmall(it, 32) }.removeSuffix("\n")
            .takeIf { it.matches(Regex("[0-9]+")) }?.toLongOrNull()?.takeIf { it >= 0 } ?: 0
    } catch (_: IOException) { 0 }

    /** Reads the state at process start. It takes no lock and changes no runtime file, so it
     * cannot wait for an unpack the other process is doing. That is safe because the engine is
     * given the directory named after the packaged id ([directory]), which exists only when it is
     * complete: a link an older version of the app left behind cannot lead it to an older runtime.
     */
    @Synchronized fun prepare(context: Context): Boolean {
        val id = packagedId(context) ?: return false
        if (initialized) return true
        val app = context.applicationContext
        val root = File(app.filesDir, "vst-runtime")
        total = packagedSize(app)
        root.mkdirs() // The observer needs the folder; a failure only leaves it unwatched.
        publish(if (VstRuntimeFiles.isReady(root, id)) State.Ready else State.Absent)
        val refresh = Runnable {
            try {
                VstRuntimeFiles.locked(root) {
                    if (VstRuntimeFiles.isReady(root, id)) publish(State.Ready)
                    else if (current == State.Ready) publish(State.Absent)
                }
            } catch (error: IOException) { publish(State.Failed(VstRuntimeFiles.reason(error))) }
        }
        // The other process can finish an unpack while this one remains alive.
        observer = object : FileObserver(root, MOVED_TO or DELETE or CREATE) {
            override fun onEvent(event: Int, path: String?) { if (path == "current") executor.execute(refresh) }
        }.also { it.startWatching() }
        // Close the gap between the check above and starting the observer.
        executor.execute(refresh)
        initialized = true
        return true
    }

    /** Where the runtime of the installed package lies once it is unpacked; the engine's payload. */
    fun directory(context: Context, id: String): File = File(context.filesDir, "vst-runtime/$id")

    fun hasOlderRuntime(context: Context, id: String): Boolean =
        File(context.filesDir, "vst-runtime").listFiles()?.any {
            it.name != id && parseId(it.name) != null && Files.isDirectory(it.toPath(), NOFOLLOW_LINKS)
        } == true

    fun unpack(context: Context) {
        val app = context.applicationContext
        if (!running.compareAndSet(false, true)) return
        executor.execute {
            try {
                val id = packagedId(app)
                if (id == null) { publish(State.Absent); return@execute }
                total = packagedSize(app)
                publish(State.Unpacking(0, total))
                publish(VstRuntimeFiles.install(app.filesDir, id, total,
                    archive = { app.assets.open("vst-runtime.zip") },
                    registry = { cpuRegistry(File(app.applicationInfo.nativeLibraryDir, "libvst_wine.so")) },
                    progress = { done -> publish(State.Unpacking(done, total)) }))
            } finally { running.set(false) }
        }
    }

    fun windowsPluginFolder(context: Context): String = if (current == State.Ready)
        File(context.filesDir, "vst-runtime/current/wine-prefix/drive_c/plugins").absolutePath else ""

    private fun cpuRegistry(launcher: File): String {
        val builder = ProcessBuilder(launcher.absolutePath, "--cpu-registry")
        builder.environment().clear()
        builder.redirectError(File("/dev/null"))
        val process = builder.start()
        try {
            val text = process.inputStream.use { readSmall(it, 4096) }
            if (process.waitFor() != 0) throw IOException("CPU registry program failed")
            return text
        } finally { process.destroy() }
    }

    internal fun parseId(text: String): String? =
        if (text.matches(Regex("[0-9a-f]{64}\\n?"))) text.removeSuffix("\n") else null
}

/** Filesystem transaction shared by the two Android processes and exercised on the JVM. */
internal object VstRuntimeFiles {
    private class Invalid : IOException()
    private class NoSpace : IOException()
    private data class Entry(val size: Long, val sha256: String)
    private val processLock = Any() // FileChannel locks overlap rather than wait within one JVM.
    private val directoryMode = PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------"))
    private val fileMode = PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rw-------"))
    private const val reserve = 64L * 1024 * 1024
    private const val plugins = "wine-prefix/drive_c/plugins"

    fun <T> locked(root: File, action: () -> T): T = synchronized(processLock) {
        directory(root)
        RandomAccessFile(File(root, "lock"), "rw").use { file -> file.channel.lock().use { action() } }
    }

    fun isReady(root: File, id: String): Boolean {
        val current = File(root, "current").toPath()
        return Files.isSymbolicLink(current) && Files.readSymbolicLink(current).toString() == id &&
            Files.isDirectory(File(root, id).toPath(), NOFOLLOW_LINKS) &&
            Files.isRegularFile(File(root, "$id/manifest.json").toPath(), NOFOLLOW_LINKS)
    }

    @SuppressLint("UsableSpace") // The package contract reserves actual free bytes, not other apps' reclaimable cache.
    fun install(files: File, id: String, size: Long, archive: () -> InputStream, registry: () -> String,
                progress: (Long) -> Unit = {}, usableSpace: () -> Long = { files.usableSpace }): VstRuntime.State {
        val root = File(files, "vst-runtime")
        return try {
            locked(root) {
                if (VstRuntime.parseId(id) != id) throw Invalid()
                if (isReady(root, id)) return@locked VstRuntime.State.Ready
                val incoming = File(root, "incoming")
                var carriedFrom: File? = null
                var carriedTo: File? = null
                var promoted = false
                try {
                    remove(File(root, "current"))
                    remove(File(root, "current.new"))
                    recoverPlugins(root, incoming)
                    remove(incoming)
                    if (size < 0 || size > Long.MAX_VALUE - reserve || usableSpace() <= size + reserve) throw NoSpace()
                    directory(incoming)
                    extract(incoming, id, size, archive, progress)
                    createLinks(incoming)
                    linkPhoneFonts(incoming)
                    directory(File(incoming, "home"))
                    directory(File(incoming, "tmp"))
                    val prefix = File(incoming, "wine-prefix")
                    val registryText = registryText(registry()) + File(prefix, "machine-registry.txt").readText()
                    val registryFile = File(incoming, "wine-prefix/system.reg")
                    // These are generated locally, never supplied by the archive or its links.
                    if (Files.exists(registryFile.toPath(), NOFOLLOW_LINKS)) throw Invalid()
                    write(registryFile, registryText.toByteArray(Charsets.UTF_8))
                    val userRegistry = File(prefix, "user.reg")
                    if (Files.exists(userRegistry.toPath(), NOFOLLOW_LINKS)) throw Invalid()
                    write(userRegistry, File(prefix, "user-registry.txt").readBytes())
                    val destination = File(incoming, plugins)
                    if (Files.exists(destination.toPath(), NOFOLLOW_LINKS)) throw Invalid()
                    val old = runtimeDirectories(root).map { File(it, plugins) }
                        .filter { Files.isDirectory(it.toPath(), NOFOLLOW_LINKS) }.maxByOrNull { it.lastModified() }
                    directory(destination.parentFile!!)
                    if (old == null) directory(destination)
                    else {
                        Files.move(old.toPath(), destination.toPath(), ATOMIC_MOVE)
                        carriedFrom = old
                        carriedTo = destination
                    }
                    val installed = File(root, id)
                    remove(installed)
                    Files.move(incoming.toPath(), installed.toPath(), ATOMIC_MOVE)
                    promoted = true
                    if (carriedTo != null) carriedTo = File(installed, plugins)
                    Files.createSymbolicLink(File(root, "current.new").toPath(), File(id).toPath())
                    Files.move(File(root, "current.new").toPath(), File(root, "current").toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
                    for (oldDirectory in root.listFiles() ?: throw IOException("Cannot list runtimes")) {
                        if (oldDirectory.name != id && Files.isDirectory(oldDirectory.toPath(), NOFOLLOW_LINKS)) remove(oldDirectory)
                    }
                    VstRuntime.State.Ready
                } catch (error: Exception) {
                    // Preserve imported plug-ins if publication fails after their rename.
                    try {
                        if (!promoted && carriedFrom != null && carriedTo != null) {
                            directory(carriedFrom.parentFile!!)
                            Files.move(carriedTo.toPath(), carriedFrom.toPath(), ATOMIC_MOVE)
                        }
                    } catch (restoreError: IOException) { error.addSuppressed(restoreError) }
                    try { remove(File(root, "current")); remove(File(root, "current.new")) }
                    catch (cleanupError: IOException) { error.addSuppressed(cleanupError) }
                    // On a failed rollback, leave the only copy for recoverPlugins on the next attempt.
                    if (carriedTo == null || promoted || !carriedTo.exists()) {
                        try { remove(incoming) } catch (cleanupError: IOException) { error.addSuppressed(cleanupError) }
                    }
                    VstRuntime.State.Failed(reason(error))
                }
            }
        } catch (error: Exception) { VstRuntime.State.Failed(reason(error)) }
    }

    private fun runtimeDirectories(root: File): List<File> = root.listFiles()?.filter {
        VstRuntime.parseId(it.name) == it.name && Files.isDirectory(it.toPath(), NOFOLLOW_LINKS)
    } ?: emptyList()

    private fun recoverPlugins(root: File, incoming: File) {
        val stranded = File(incoming, plugins)
        if (!Files.isDirectory(stranded.toPath(), NOFOLLOW_LINKS)) return
        val previous = runtimeDirectories(root).filter {
            !Files.exists(File(it, plugins).toPath(), NOFOLLOW_LINKS)
        }.maxByOrNull { it.lastModified() } ?: return
        val destination = File(previous, plugins)
        directory(destination.parentFile!!)
        Files.move(stranded.toPath(), destination.toPath(), ATOMIC_MOVE)
    }

    private fun extract(root: File, id: String, size: Long, archive: () -> InputStream, progress: (Long) -> Unit) {
        val files = linkedMapOf<String, Entry>()
        val directories = linkedSetOf<String>()
        val seen = hashSetOf<String>()
        val digest = MessageDigest.getInstance("SHA-256")
        var done = 0L
        var lastProgress = System.nanoTime()
        archive().use { raw ->
            DigestInputStream(raw, digest).use { hashed ->
                val zip = ZipInputStream(hashed)
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    val entry = zip.nextEntry ?: break
                    val name = if (entry.isDirectory) entry.name.dropLast(1) else entry.name
                    safeName(name)
                    if (!seen.add(name)) throw Invalid()
                    val target = File(root, name)
                    var parent = target.parentFile
                    while (parent != root && parent != null) {
                        val relative = parent.relativeTo(root).invariantSeparatorsPath
                        if (files.containsKey(relative)) throw Invalid()
                        directories.add(relative)
                        parent = parent.parentFile
                    }
                    if (entry.isDirectory) {
                        if (files.containsKey(name)) throw Invalid()
                        directories.add(name)
                        directory(target)
                        if (zip.read() != -1) throw Invalid()
                    } else {
                        if (directories.contains(name)) throw Invalid()
                        directory(target.parentFile!!)
                        Files.createFile(target.toPath(), fileMode)
                        val fileDigest = MessageDigest.getInstance("SHA-256")
                        var count = 0L
                        target.outputStream().use { output ->
                            while (true) {
                                val read = zip.read(buffer)
                                if (read < 0) break
                                count += read
                                done += read
                                if (size > 0 && done > size) throw Invalid()
                                output.write(buffer, 0, read)
                                fileDigest.update(buffer, 0, read)
                                val now = System.nanoTime()
                                if (now - lastProgress >= 250_000_000) { progress(done); lastProgress = now }
                            }
                        }
                        files[name] = Entry(count, hex(fileDigest.digest()))
                    }
                    zip.closeEntry()
                }
                // ZipInputStream stops at the central directory, not at EOF. Its read-ahead
                // is already hashed; drain the underlying stream to include the remaining bytes.
                while (hashed.read(buffer) != -1) { /* hash the rest of the asset */ }
            }
        }
        if (hex(digest.digest()) != id) throw Invalid()
        if (!files.containsKey("manifest.json")) throw Invalid()
        val manifest = File(root, "manifest.json").inputStream().use { ManifestJson(readSmall(it, 8 * 1024 * 1024)).read() }
        val listedFiles = manifest["files"] as? Map<*, *> ?: throw Invalid()
        val listedDirectories = manifest["directories"] as? List<*> ?: throw Invalid()
        files.remove("manifest.json")
        if (listedFiles.keys != files.keys || listedDirectories.size != directories.size || listedDirectories.toSet() != directories)
            throw Invalid()
        for ((name, actual) in files) {
            val record = listedFiles[name] as? Map<*, *> ?: throw Invalid()
            if (record["size"] != actual.size || record["sha256"] != actual.sha256) throw Invalid()
        }
        progress(done)
    }

    private fun createLinks(root: File) {
        val table = File(root, "links.tsv")
        if (!table.isFile) throw Invalid()
        val text = table.inputStream().use { readSmall(it, 8 * 1024 * 1024) }
        val links = linkedMapOf<String, String>()
        for (line in text.removeSuffix("\n").split('\n')) {
            val parts = line.split('\t')
            if (parts.size != 2) throw Invalid()
            val (name, target) = parts
            safeName(name)
            if (links.put(name, target) != null) throw Invalid()
        }
        if (links.filterKeys { it.startsWith("wine-prefix/dosdevices/") } != mapOf("wine-prefix/dosdevices/c:" to "../drive_c"))
            throw Invalid()
        val tree = root.toPath().toAbsolutePath().normalize()
        for ((name, target) in links) {
            if (target.isEmpty() || target.startsWith('/') || target.contains('\\') || target.any { it.isISOControl() }) throw Invalid()
            val path = tree.resolve(name)
            val resolved = path.parent.resolve(target).normalize()
            if (!resolved.startsWith(tree) || resolved == tree || !Files.exists(resolved) ||
                !resolved.toRealPath().startsWith(tree.toRealPath()) || Files.exists(path, NOFOLLOW_LINKS)) throw Invalid()
            var parent = File(name).parentFile
            while (parent != null) {
                if (links.containsKey(parent.invariantSeparatorsPath)) throw Invalid()
                parent = parent.parentFile
            }
        }
        // Validate the entire table before introducing any symlinks.
        for ((name, target) in links) {
            val path = File(root, name)
            directory(path.parentFile!!)
            Files.createSymbolicLink(path.toPath(), File(target).toPath())
        }
        val drives = File(root, "wine-prefix/dosdevices").list() ?: throw Invalid()
        if (drives.toSet() != setOf("c:")) throw Invalid()
    }

    /** Plug-in editors draw text with these; a phone that lacks one goes without it. */
    private fun linkPhoneFonts(root: File) {
        val folder = File(root, "wine-prefix/drive_c/windows/fonts")
        for (name in File(root, "wine-prefix/phone-fonts.txt").readLines()) {
            if (!name.matches(Regex("[A-Za-z0-9-]+\\.tt[cf]"))) throw Invalid()
            val font = File("/system/fonts", name)
            if (font.isFile) Files.createSymbolicLink(File(folder, name).toPath(), font.toPath())
        }
    }

    fun registryText(registers: String): String {
        val expected = setOf("4020", "4021", "4024", "4030", "4031", "4032", "4038", "4039", "403A", "5801")
        val pattern = Regex("\"CP ([0-9A-F]{4})\"=hex\\(b\\):[0-9a-f]{2}(?:,[0-9a-f]{2}){7}")
        val names = hashSetOf<String>()
        for (line in registers.removeSuffix("\n").split('\n')) {
            val match = pattern.matchEntire(line) ?: throw IOException("Invalid CPU registry output")
            if (!names.add(match.groupValues[1])) throw IOException("Duplicate CPU registry output")
        }
        if (names != expected) throw IOException("Incomplete CPU registry output")
        return "WINE REGISTRY Version 2\n;; All keys relative to REGISTRY\\Machine\n\n#arch=win64\n\n" +
            "[Hardware\\\\Description\\\\System\\\\CentralProcessor\\\\0]\n" +
            "\"ProcessorNameString\"=\"ARM64\"\n" + registers
    }

    private fun safeName(name: String) {
        if (name.isEmpty() || name.startsWith('/') || name.contains('\\') || name.any { it.isISOControl() } ||
            name.split('/').any { it.isEmpty() || it == "." || it == ".." }) throw Invalid()
    }

    private fun directory(file: File) {
        Files.createDirectories(file.toPath(), directoryMode)
        if (!Files.isDirectory(file.toPath(), NOFOLLOW_LINKS)) throw Invalid()
    }

    private fun write(file: File, bytes: ByteArray) {
        directory(file.parentFile!!)
        Files.createFile(file.toPath(), fileMode)
        file.outputStream().use { it.write(bytes) }
    }

    fun remove(file: File) {
        if (!Files.exists(file.toPath(), NOFOLLOW_LINKS)) return
        Files.walkFileTree(file.toPath(), object : SimpleFileVisitor<java.nio.file.Path>() {
            override fun visitFile(path: java.nio.file.Path, attrs: BasicFileAttributes): FileVisitResult {
                Files.delete(path)
                return FileVisitResult.CONTINUE
            }
            override fun postVisitDirectory(path: java.nio.file.Path, error: IOException?): FileVisitResult {
                if (error != null) throw error
                Files.delete(path)
                return FileVisitResult.CONTINUE
            }
        })
    }

    fun reason(error: Throwable): VstRuntime.Reason {
        var cause: Throwable? = error
        while (cause != null) {
            if (cause is NoSpace || (cause is IOException &&
                (cause.message?.contains("ENOSPC") == true || cause.message?.contains("No space left", ignoreCase = true) == true)))
                return VstRuntime.Reason.Storage
            cause = cause.cause
        }
        return if (error is Invalid || error is ZipException || error is EOFException || error is IllegalArgumentException)
            VstRuntime.Reason.Damaged else VstRuntime.Reason.Other
    }

    private fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it.toInt() and 255) }

    // Android's JSON classes are stubs in local JVM tests. This strict reader keeps
    // archive validation identical there without adding a second JSON dependency.
    private class ManifestJson(private val text: String) {
        private var offset = 0
        fun read(): Map<*, *> {
            val value = value(0) as? Map<*, *> ?: throw Invalid()
            whitespace()
            if (offset != text.length) throw Invalid()
            return value
        }
        private fun whitespace() { while (offset < text.length && text[offset] in " \t\r\n") offset++ }
        private fun take(character: Char): Boolean {
            whitespace()
            if (offset >= text.length || text[offset] != character) return false
            offset++
            return true
        }
        private fun value(depth: Int): Any? {
            if (depth > 32) throw Invalid()
            whitespace()
            if (offset >= text.length) throw Invalid()
            when (text[offset]) {
                '{' -> {
                    offset++
                    val result = linkedMapOf<String, Any?>()
                    if (take('}')) return result
                    do {
                        whitespace()
                        val key = string()
                        if (result.containsKey(key) || !take(':')) throw Invalid()
                        result[key] = value(depth + 1)
                        if (take('}')) return result
                    } while (take(','))
                    throw Invalid()
                }
                '[' -> {
                    offset++
                    val result = arrayListOf<Any?>()
                    if (take(']')) return result
                    do {
                        result.add(value(depth + 1))
                        if (take(']')) return result
                    } while (take(','))
                    throw Invalid()
                }
                '"' -> return string()
                else -> {
                    val start = offset
                    while (offset < text.length && text[offset] !in ",]} \t\r\n") offset++
                    return when (val token = text.substring(start, offset)) {
                        "true" -> true
                        "false" -> false
                        "null" -> null
                        else -> {
                            if (!token.matches(Regex("-?(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?"))) throw Invalid()
                            token.toLongOrNull() ?: token.toDoubleOrNull() ?: throw Invalid()
                        }
                    }
                }
            }
        }
        private fun string(): String {
            if (offset >= text.length || text[offset++] != '"') throw Invalid()
            val result = StringBuilder()
            while (offset < text.length) {
                val character = text[offset++]
                if (character == '"') return result.toString()
                if (character < ' ') throw Invalid()
                if (character != '\\') { result.append(character); continue }
                if (offset >= text.length) throw Invalid()
                result.append(when (text[offset++]) {
                    '"' -> '"'
                    '\\' -> '\\'
                    '/' -> '/'
                    'b' -> '\b'
                    'f' -> '\u000c'
                    'n' -> '\n'
                    'r' -> '\r'
                    't' -> '\t'
                    'u' -> {
                        if (offset + 4 > text.length) throw Invalid()
                        val digits = text.substring(offset, offset + 4)
                        if (!digits.matches(Regex("[0-9a-fA-F]{4}"))) throw Invalid()
                        offset += 4
                        digits.toInt(16).toChar()
                    }
                    else -> throw Invalid()
                })
            }
            throw Invalid()
        }
    }
}

private fun readSmall(input: InputStream, limit: Int): String {
    val bytes = input.readNBytes(limit + 1)
    if (bytes.size > limit) throw IOException("Runtime metadata is too large")
    return bytes.toString(Charsets.UTF_8)
}
