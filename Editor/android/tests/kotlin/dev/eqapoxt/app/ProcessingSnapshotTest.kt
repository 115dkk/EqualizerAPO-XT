// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class ProcessingSnapshotTest {
    @Test fun everyStateAndAllSnapshotFieldsSurviveTheWireCodec() {
        for (state in ProcessingStatus.entries) {
            val snapshot = ProcessingSnapshot(state, "처리 상태\nsecond line", "{\"frames\":123,\"running\":true}",
                "previous failure\r\nstack trace", Long.MAX_VALUE)
            val fields = ProcessingSnapshotFields.encode(snapshot)
            assertEquals(state.name, fields.state)
            assertEquals(snapshot.detail, fields.detail)
            assertEquals(snapshot.stats, fields.stats)
            assertEquals(snapshot.lastError, fields.lastError)
            assertEquals(snapshot.generation, fields.generation)
            assertEquals(snapshot, fields.decode())
        }
    }

    @Test fun defaultsSurviveTheWireCodec() {
        assertEquals(ProcessingSnapshot(), ProcessingSnapshotFields.encode(ProcessingSnapshot()).decode())
    }

    @Test fun unknownStateDecodesToOffWithoutLosingDiagnosticsOrGeneration() {
        val snapshot = ProcessingSnapshot(ProcessingStatus.On, "detail", "{}", "error", 42)
        for (name in listOf("FutureState", "", "on")) {
            val decoded = ProcessingSnapshotFields.encode(snapshot).copy(state = name).decode()
            assertEquals(snapshot.copy(state = ProcessingStatus.Off), decoded)
        }
    }
}
