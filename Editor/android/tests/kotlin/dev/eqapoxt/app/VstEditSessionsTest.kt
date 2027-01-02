// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import org.junit.Assert.*
import org.junit.Test

class VstEditSessionsTest {
    private class StandInBridge {
        val opening = CountDownLatch(1)
        val release = CountDownLatch(1)
        private var value = 0.0

        fun open() {
            opening.countDown()
            release.await()
        }

        fun set(next: Double) { value = next }
        fun read() = value
    }

    @Test fun openingOneCardDoesNotDelayOrderedEditsOfAnother() {
        val opens = Executors.newSingleThreadExecutor()
        val edits = Executors.newSingleThreadExecutor()
        val queue = VstEditQueue(opens, edits)
        val bridge = StandInBridge()
        try {
            val open = queue.submit("vstEditOpen") { bridge.open() }
            assertTrue(bridge.opening.await(5, TimeUnit.SECONDS))
            queue.submit("vstEditSet") { bridge.set(0.25) }
            val read = queue.submit("vstEditRead") { bridge.read() }
            assertEquals(0.25, read.get(5, TimeUnit.SECONDS), 0.0)
            assertFalse(open.isDone)
        } finally {
            bridge.release.countDown()
            opens.shutdown()
            edits.shutdown()
            assertTrue(opens.awaitTermination(5, TimeUnit.SECONDS))
            assertTrue(edits.awaitTermination(5, TimeUnit.SECONDS))
        }
    }
}
