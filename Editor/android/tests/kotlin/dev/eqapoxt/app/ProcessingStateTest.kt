// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class ProcessingStateTest {
    @Test fun startIsIdempotentAndBecomesOnOnlyForCurrentToken() {
        val state = ProcessingMachine()
        val token = state.begin()
        assertEquals(ProcessingStatus.Starting, state.current.state)
        assertEquals(token, state.begin())
        assertTrue(state.on(token))
        assertEquals(ProcessingStatus.On, state.current.state)
        assertEquals(token, state.begin())
        assertFalse(state.on(token))
    }

    @Test fun stopInvalidatesLateBindStatsAndFailures() {
        val state = ProcessingMachine()
        val token = state.begin()
        state.reset(ProcessingStatus.Off, "Stopped")
        assertFalse(state.on(token))
        assertFalse(state.stats(token, "{\"running\":true}"))
        assertFalse(state.fail(token, "late failure"))
        assertEquals(ProcessingStatus.Off, state.current.state)
    }

    @Test fun oldSessionCannotFailAReplacement() {
        val state = ProcessingMachine()
        val old = state.begin()
        state.reset(ProcessingStatus.Off)
        val fresh = state.begin()
        assertNotEquals(old, fresh)
        assertFalse(state.fail(old, "old helper death"))
        assertTrue(state.on(fresh))
    }

    @Test fun failureKeepsDiagnosticsAndRetryClearsThem() {
        val state = ProcessingMachine()
        val token = state.begin()
        state.on(token)
        state.stats(token, "{\"framesRendered\":48000}")
        assertTrue(state.fail(token, "output disconnected"))
        assertEquals("output disconnected", state.current.lastError)
        assertEquals("{\"framesRendered\":48000}", state.current.stats)
        state.begin()
        assertEquals("", state.current.lastError)
        assertEquals("{}", state.current.stats)
    }

    @Test fun shizukuUnavailableAndPermissionNeededAreNormalRetryableStates() {
        val state = ProcessingMachine()
        for (availability in listOf(ProcessingStatus.ShizukuMissing, ProcessingStatus.ShizukuNotRunning, ProcessingStatus.ShizukuPermissionNeeded)) {
            state.reset(availability, "availability")
            assertEquals(availability, state.current.state)
            val token = state.begin()
            assertTrue(state.on(token))
            state.reset(ProcessingStatus.Off)
        }
    }

    @Test fun stoppingRetainsLastStatsForSnapshot() {
        val state = ProcessingMachine()
        val token = state.begin()
        state.on(token)
        state.stats(token, "{\"underruns\":0}")
        state.reset(ProcessingStatus.Off)
        assertEquals("{\"underruns\":0}", state.current.stats)
    }

    @Test fun processListenerGetsImmediateAndSubsequentSnapshots() {
        ProcessingState.reset(ProcessingStatus.Off)
        val seen = mutableListOf<ProcessingStatus>()
        val listener = { seen.add(ProcessingState.state); Unit }
        ProcessingState.addListener(listener)
        val token = ProcessingState.begin()
        ProcessingState.on(token)
        ProcessingState.removeListener(listener)
        ProcessingState.reset(ProcessingStatus.Off)
        assertEquals(listOf(ProcessingStatus.Off, ProcessingStatus.Starting, ProcessingStatus.On), seen)
    }
}
