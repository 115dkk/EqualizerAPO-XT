// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.attribute.PosixFilePermissions
import java.security.MessageDigest
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class VstRuntimeTest {
    @get:Rule val temporary = TemporaryFolder()
    private val directories = listOf("runtime", "runtime/files", "runtime/files/lib", "wine-prefix",
        "wine-prefix/dosdevices", "wine-prefix/drive_c", "wine-prefix/drive_c/windows", "wine-prefix/drive_c/windows/system32")
    private val registers = listOf("4020", "4021", "4024", "4030", "4031", "4032", "4038", "4039", "403A", "5801")
        .joinToString("\n", postfix = "\n") { "\"CP $it\"=hex(b):00,01,02,03,04,05,ab,ff" }
    private val drive = "wine-prefix/dosdevices/c:\t../drive_c\n"
    private val links = drive + "runtime/files/lib/alias.so\tlibrary.so\n"
    private data class Archive(val bytes: ByteArray, val size: Long) { val id: String get() = sha(bytes) }

    private fun payload(linkText: String = links) = linkedMapOf(
        "runtime/files/lib/library.so" to "library".toByteArray(),
        "runtime/files/worker" to "worker".toByteArray(),
        "wine-prefix/machine-registry.txt" to "\n[Machine]\n".toByteArray(),
        "wine-prefix/phone-fonts.txt" to "NotOnThisMachine-Regular.ttf\n".toByteArray(),
        "wine-prefix/user-registry.txt" to "[User]\n".toByteArray(),
        "links.tsv" to linkText.toByteArray())

    private fun manifest(files: Map<String, ByteArray>, dirs: List<String> = directories): ByteArray =
        ("{\"schema\":1,\"files\":{" + files.entries.joinToString(",") {
            "${VstSelfTest.quote(it.key)}:{\"size\":${it.value.size},\"sha256\":\"${sha(it.value)}\"}"
        } + "},\"directories\":[" + dirs.joinToString(",") { VstSelfTest.quote(it) } + "]}").toByteArray()

    private fun archive(files: Map<String, ByteArray> = payload(), listed: Map<String, ByteArray> = files,
                        dirs: List<String> = directories, listedDirs: List<String> = dirs,
                        extra: List<Pair<String, ByteArray>> = emptyList(), manifestBytes: ByteArray = manifest(listed, listedDirs)): Archive {
        val entries = dirs.map { "$it/" to byteArrayOf() } + files.toList() +
            ("manifest.json" to manifestBytes) + extra
        val output = ByteArrayOutputStream()
        ZipOutputStream(output).use { zip ->
            for ((name, bytes) in entries) {
                zip.putNextEntry(ZipEntry(name))
                zip.write(bytes)
                zip.closeEntry()
            }
        }
        return Archive(output.toByteArray(), entries.sumOf { it.second.size.toLong() })
    }

    private fun install(files: File, archive: Archive, id: String = archive.id, registry: () -> String = { registers },
                        space: Long = Long.MAX_VALUE, progress: (Long) -> Unit = {}): VstRuntime.State =
        VstRuntimeFiles.install(files, id, archive.size, { ByteArrayInputStream(archive.bytes) }, registry, progress, { space })

    private fun assertFailed(archive: Archive, reason: VstRuntime.Reason = VstRuntime.Reason.Damaged,
                             id: String = archive.id, registry: () -> String = { registers }): File {
        val files = temporary.newFolder()
        val root = File(files, "vst-runtime")
        val old = File(root, "a".repeat(64))
        old.mkdirs()
        File(old, "manifest.json").writeText("{}")
        Files.createSymbolicLink(File(root, "current").toPath(), old.toPath().fileName)
        assertEquals(VstRuntime.State.Failed(reason), install(files, archive, id, registry))
        assertFalse(Files.exists(File(root, "current").toPath(), NOFOLLOW_LINKS))
        assertFalse(File(root, "incoming").exists())
        return files
    }

    @Test fun goodArchivePublishesRelativeLinkAndPrivateTree() {
        val files = temporary.newFolder()
        val archive = archive()
        val progress = arrayListOf<Long>()
        assertEquals(VstRuntime.State.Ready, install(files, archive, progress = { progress.add(it) }))
        val root = File(files, "vst-runtime")
        val current = File(root, "current")
        assertEquals(archive.id, Files.readSymbolicLink(current.toPath()).toString())
        assertTrue(VstRuntimeFiles.isReady(root, archive.id))
        assertEquals("library", File(current, "runtime/files/lib/alias.so").readText())
        assertEquals("../drive_c", Files.readSymbolicLink(File(current, "wine-prefix/dosdevices/c:").toPath()).toString())
        for (name in listOf("home", "tmp", "wine-prefix/drive_c/plugins")) assertTrue(File(current, name).isDirectory)
        assertEquals(VstRuntimeFiles.registryText(registers) + "\n[Machine]\n",
            File(current, "wine-prefix/system.reg").readText())
        assertEquals("[User]\n", File(current, "wine-prefix/user.reg").readText())
        assertEquals(PosixFilePermissions.fromString("rw-------"), Files.getPosixFilePermissions(File(current, "runtime/files/worker").toPath()))
        assertEquals(PosixFilePermissions.fromString("rwx------"), Files.getPosixFilePermissions(File(current, "home").toPath()))
        assertEquals(listOf(archive.size), progress)
        assertFalse(File(root, "incoming").exists())
    }

    @Test fun unsafeEntryNamesAreRejectedWithoutEscaping() {
        val absolute = File(temporary.root, "escaped").absolutePath
        val names = listOf(absolute, "../escaped", "a/../../escaped", "./escaped", "a/./b", "a//b", "a\\b",
            "a\tb", "a\nb", "a\rb", "a\u0000b", "a\u007fb", "a\u0085b", "//escaped", "a//")
        for (name in names) {
            assertFailed(archive(extra = listOf(name to byteArrayOf())))
            assertFalse(File(temporary.root, "escaped").exists())
        }
    }

    @Test fun repeatedEntryAndFileDirectoryCollisionAreRejected() {
        val original = archive(extra = listOf("dupe-one" to byteArrayOf(1), "dupe-two" to byteArrayOf(2)))
        val changed = original.bytes.copyOf()
        val before = "dupe-two".toByteArray()
        val after = "dupe-one".toByteArray()
        for (offset in 0..changed.size - before.size) {
            if (before.indices.all { changed[offset + it] == before[it] }) after.copyInto(changed, offset)
        }
        assertFailed(Archive(changed, original.size))
        assertFailed(archive(extra = listOf("runtime/files/worker/" to byteArrayOf())))
        assertFailed(archive(extra = listOf("runtime/files/lib" to byteArrayOf())))
    }

    @Test fun manifestMustMatchEveryFileContentSizeAndDirectory() {
        val files = payload()
        val changed = files.toMutableMap().apply { put("runtime/files/worker", "broken".toByteArray()) }
        assertFailed(archive(files = changed, listed = files))
        assertFailed(archive(files = files, listed = files - "runtime/files/worker"))
        assertFailed(archive(files = files - "runtime/files/worker", listed = files))
        assertFailed(archive(listedDirs = directories + "missing"))
        assertFailed(archive(listedDirs = directories - "runtime/files/lib"))
        assertFailed(archive(listedDirs = directories + "runtime"))
        assertFailed(archive(manifestBytes = "{\"files\":{},\"files\":{},\"directories\":[]}".toByteArray()))
        assertFailed(archive(manifestBytes = "not JSON".toByteArray()))
        assertFailed(archive(manifestBytes = manifest(files).toString(Charsets.UTF_8).replace("\"size\":6", "\"size\":7").toByteArray()))
    }

    @Test fun unsafeLinksAreRejectedBeforePublication() {
        val bad = listOf(
            drive + "runtime/bad\t/absolute\n",
            drive + "runtime/bad\t../../escape\n",
            drive + "runtime/bad\tmissing\n",
            drive + "runtime/bad\tfiles\\worker\n",
            drive + "runtime/bad\tfiles/wo\u0001rker\n",
            drive + "runtime/bad\t\n",
            drive + "../bad\truntime/files/worker\n",
            drive + "wine-prefix/dosdevices/d:\t../drive_c\n",
            "wine-prefix/dosdevices/c:\t../../runtime\n",
            "runtime/bad\tfiles/worker\n",
            drive + "runtime/link\tfiles\nruntime/link/child\t../files/worker\n",
            drive + "runtime/files/worker\tlib/library.so\n",
            drive + "runtime/link\tfiles\nruntime/link\tfiles\n")
        for (table in bad) assertFailed(archive(files = payload(table)))
        val withDrive = payload().apply { put("wine-prefix/dosdevices/z:", byteArrayOf()) }
        assertFailed(archive(files = withDrive))
    }

    @Test fun wholeArchiveHashIncludesBytesBeyondZipEntries() {
        val archive = archive()
        assertFailed(archive, id = "f".repeat(64))
        val extended = Archive(archive.bytes + ByteArray(128 * 1024) { 42 }, archive.size)
        assertEquals(VstRuntime.State.Ready, install(temporary.newFolder(), extended))
        assertFailed(extended, id = archive.id)
    }

    @Test fun cpuRegistryHasExactHeaderAndAcceptsOptionalFinalNewline() {
        val text = VstRuntimeFiles.registryText(registers)
        assertEquals("WINE REGISTRY Version 2\n;; All keys relative to REGISTRY\\Machine\n\n#arch=win64\n\n" +
            "[Hardware\\\\Description\\\\System\\\\CentralProcessor\\\\0]\n\"ProcessorNameString\"=\"ARM64\"\n" + registers, text)
        assertEquals(text.removeSuffix("\n"), VstRuntimeFiles.registryText(registers.removeSuffix("\n")))
    }

    @Test fun everyMalformedCpuRegistryVariantIsOtherFailure() {
        val bad = listOf("", registers + "\n", registers + registers.lineSequence().first() + "\n",
            registers.substringAfter('\n'), registers.replace("4020", "4022"), registers.replace("403A", "403a"),
            registers.replace("ab", "AB"), registers.replace("ab,ff", "ab"), registers.replace("ab,ff", "ab,ff,00"),
            registers.replace("hex(b)", "hex(7)"), registers.replace("00,01", "0,01"), registers.replace("00,01", "00, 01"),
            registers.replace("\n", "\r\n"), "prefix\n$registers", registers.replace("\"CP", "\"cp"))
        for (text in bad) assertFailed(archive(), VstRuntime.Reason.Other, registry = { text })
        assertFailed(archive(), VstRuntime.Reason.Other, registry = { throw IOException("Launcher failed") })
    }

    @Test fun carriesMostRecentPluginsAndRemovesOldTreesWithoutFollowingLinks() {
        val files = temporary.newFolder()
        val root = File(files, "vst-runtime")
        val older = File(root, "a".repeat(64))
        val newer = File(root, "b".repeat(64))
        val outside = temporary.newFolder()
        File(outside, "keep").writeText("keep")
        for ((tree, timestamp) in listOf(older to 1000L, newer to 2000L)) {
            val plugins = File(tree, "wine-prefix/drive_c/plugins")
            plugins.mkdirs()
            File(plugins, "user.dll").writeText(tree.name)
            plugins.setLastModified(timestamp)
            File(tree, "manifest.json").writeText("{}")
        }
        File(root, "obsolete").mkdirs()
        Files.createSymbolicLink(File(older, "outside").toPath(), outside.toPath())
        Files.createSymbolicLink(File(root, "current").toPath(), newer.toPath().fileName)
        val archive = archive()
        assertEquals(VstRuntime.State.Ready, install(files, archive))
        assertEquals(newer.name, File(root, "current/wine-prefix/drive_c/plugins/user.dll").readText())
        assertFalse(older.exists())
        assertFalse(newer.exists())
        assertTrue(File(outside, "keep").isFile)
        assertEquals(setOf("lock", "current", archive.id), root.list()!!.toSet())
    }

    @Test fun recoversPluginsFromInterruptedCarryBeforeReplacingIncoming() {
        val files = temporary.newFolder()
        val root = File(files, "vst-runtime")
        val old = File(root, "a".repeat(64))
        old.mkdirs()
        File(old, "manifest.json").writeText("{}")
        val stranded = File(root, "incoming/wine-prefix/drive_c/plugins")
        stranded.mkdirs()
        File(stranded, "user.dll").writeText("user")
        assertEquals(VstRuntime.State.Ready, install(files, archive()))
        assertEquals("user", File(root, "current/wine-prefix/drive_c/plugins/user.dll").readText())
    }

    @Test fun failedUnpackDoesNotRemovePreviouslyImportedPlugins() {
        val archive = archive()
        val files = temporary.newFolder()
        val root = File(files, "vst-runtime")
        val plugin = File(root, "${"a".repeat(64)}/wine-prefix/drive_c/plugins/user.dll")
        plugin.parentFile!!.mkdirs()
        plugin.writeText("user")
        assertEquals(VstRuntime.State.Failed(VstRuntime.Reason.Other), install(files, archive, registry = { "bad" }))
        assertEquals("user", plugin.readText())
        assertFalse(File(root, "incoming").exists())
        assertFalse(Files.exists(File(root, "current").toPath(), NOFOLLOW_LINKS))
    }

    @Test fun storageThresholdAndNoSpaceIoHaveStorageReason() {
        val archive = archive()
        val files = temporary.newFolder()
        assertEquals(VstRuntime.State.Failed(VstRuntime.Reason.Storage), install(files, archive, space = archive.size + 64 * 1024 * 1024))
        assertFalse(File(files, "vst-runtime/incoming").exists())
        assertFailed(archive, VstRuntime.Reason.Storage, registry = { throw IOException("write", IOException("ENOSPC")) })
        assertEquals(VstRuntime.State.Ready, install(files, archive, space = archive.size + 64 * 1024 * 1024 + 1))
    }

    @Test fun readyRuntimeDoesNotReadArchiveOrRunLauncherAgain() {
        val files = temporary.newFolder()
        val archive = archive()
        assertEquals(VstRuntime.State.Ready, install(files, archive))
        assertEquals(VstRuntime.State.Ready, VstRuntimeFiles.install(files, archive.id, archive.size,
            { throw AssertionError("Archive reopened") }, { throw AssertionError("Launcher repeated") }))
    }

    @Test fun concurrentInstallersSerializeAndOnlyOneReadsTheArchive() {
        val files = temporary.newFolder()
        val archive = archive()
        val entered = CountDownLatch(1)
        val release = CountDownLatch(1)
        val pool = Executors.newFixedThreadPool(2)
        try {
            val first = pool.submit<VstRuntime.State> {
                VstRuntimeFiles.install(files, archive.id, archive.size, {
                    entered.countDown()
                    assertTrue(release.await(5, TimeUnit.SECONDS))
                    ByteArrayInputStream(archive.bytes)
                }, { registers })
            }
            assertTrue(entered.await(5, TimeUnit.SECONDS))
            val second = pool.submit<VstRuntime.State> {
                VstRuntimeFiles.install(files, archive.id, archive.size,
                    { throw AssertionError("Second archive opened") }, { registers })
            }
            release.countDown()
            assertEquals(VstRuntime.State.Ready, first.get(5, TimeUnit.SECONDS))
            assertEquals(VstRuntime.State.Ready, second.get(5, TimeUnit.SECONDS))
        } finally { release.countDown(); pool.shutdownNow() }
    }

    @Test fun interruptedPublicationKeepsPluginsInTheInstalledId() {
        val files = temporary.newFolder()
        val archive = archive()
        assertEquals(VstRuntime.State.Ready, install(files, archive))
        val root = File(files, "vst-runtime")
        val plugin = File(root, "${archive.id}/wine-prefix/drive_c/plugins/user.dll")
        plugin.writeText("user")
        Files.delete(File(root, "current").toPath())
        assertEquals(VstRuntime.State.Ready, install(files, archive))
        assertEquals("user", File(root, "current/wine-prefix/drive_c/plugins/user.dll").readText())
    }

    @Test fun corruptZipAndReadFailuresRemoveIncomingAndCurrent() {
        val archive = archive()
        val truncated = Archive(archive.bytes.copyOf(80), archive.size)
        assertFailed(truncated)
        val files = temporary.newFolder()
        assertEquals(VstRuntime.State.Failed(VstRuntime.Reason.Other), VstRuntimeFiles.install(files,
            archive.id, archive.size, { throw IOException("Cannot read asset") }, { registers }))
        assertFalse(File(files, "vst-runtime/incoming").exists())
        assertFalse(Files.exists(File(files, "vst-runtime/current").toPath(), NOFOLLOW_LINKS))
    }

    @Test fun packagedIdSyntaxIsExact() {
        val id = "0123456789abcdef".repeat(4)
        assertEquals(id, VstRuntime.parseId(id))
        assertEquals(id, VstRuntime.parseId("$id\n"))
        for (bad in listOf("", id.uppercase(), id.dropLast(1), "$id\r\n", "$id\n\n", " $id", "$id "))
            assertNull(VstRuntime.parseId(bad))
    }

    companion object {
        private fun sha(bytes: ByteArray): String = MessageDigest.getInstance("SHA-256").digest(bytes)
            .joinToString("") { "%02x".format(it.toInt() and 255) }
    }
}
