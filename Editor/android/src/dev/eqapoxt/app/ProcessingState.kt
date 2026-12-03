// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.util.concurrent.CopyOnWriteArraySet

enum class ProcessingStatus { Off, ShizukuMissing, ShizukuNotRunning, ShizukuPermissionNeeded, Starting, On, Failed }

data class ProcessingSnapshot(
    val state: ProcessingStatus = ProcessingStatus.Off,
    val detail: String = "",
    val stats: String = "{}",
    val lastError: String = "",
    val generation: Long = 0,
)

/** Pure state machine. A generation invalidates late service/binding callbacks after stop/retry. */
internal class ProcessingMachine {
    @Volatile var current = ProcessingSnapshot()
        private set

    @Synchronized fun begin(): Long {
        if (current.state == ProcessingStatus.Starting || current.state == ProcessingStatus.On) return current.generation
        current = ProcessingSnapshot(ProcessingStatus.Starting, "Starting capture", generation = current.generation + 1)
        return current.generation
    }

    @Synchronized fun on(token: Long): Boolean {
        if (current.generation != token || current.state != ProcessingStatus.Starting) return false
        current = current.copy(state = ProcessingStatus.On, detail = "Processing")
        return true
    }

    @Synchronized fun stats(token: Long, json: String): Boolean {
        if (!isActive(token)) return false
        current = current.copy(stats = json)
        return true
    }

    @Synchronized fun fail(token: Long, reason: String): Boolean {
        if (!isActive(token)) return false
        current = current.copy(state = ProcessingStatus.Failed, detail = reason, lastError = reason)
        return true
    }

    @Synchronized fun reset(state: ProcessingStatus, detail: String = "") {
        require(state != ProcessingStatus.On && state != ProcessingStatus.Starting)
        current = current.copy(state = state, detail = detail,
            lastError = if (state == ProcessingStatus.Failed) detail else current.lastError,
            generation = current.generation + 1)
    }

    fun isActive(token: Long): Boolean {
        val value = current
        return value.generation == token && (value.state == ProcessingStatus.Starting || value.state == ProcessingStatus.On)
    }
}

/** Process-wide snapshot for Qt/JNI, the service, tile and tests. No Activity is retained. */
object ProcessingState {
    private val machine = ProcessingMachine()
    private val listeners = CopyOnWriteArraySet<() -> Unit>()
    val current: ProcessingSnapshot get() = machine.current
    val state: ProcessingStatus get() = current.state
    val lastStatsJson: String get() = current.stats
    val lastError: String get() = current.lastError

    fun addListener(listener: () -> Unit) { listeners.add(listener); listener() }
    fun removeListener(listener: () -> Unit) { listeners.remove(listener) }
    private fun changed() { listeners.forEach { runCatching { it() } } }
    internal fun begin(): Long = machine.begin().also { changed() }
    internal fun on(token: Long): Boolean = machine.on(token).also { if (it) changed() }
    internal fun stats(token: Long, json: String) { if (machine.stats(token, json)) changed() }
    internal fun fail(token: Long, reason: String) { if (machine.fail(token, reason)) changed() }
    internal fun reset(state: ProcessingStatus, detail: String = "") { machine.reset(state, detail); changed() }
    internal fun isActive(token: Long): Boolean = machine.isActive(token)
}
