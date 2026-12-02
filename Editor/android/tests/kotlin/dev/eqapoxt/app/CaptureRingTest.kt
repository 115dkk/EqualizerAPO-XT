// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.lang.invoke.MethodHandles
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.*
import org.junit.Test

class CaptureRingTest {
    private val longs = MethodHandles.byteBufferViewVarHandle(LongArray::class.java, ByteOrder.LITTLE_ENDIAN)
    private fun memory(capacity: Int = 8): ByteBuffer = ByteBuffer.allocateDirect(CaptureRing.bytes(capacity)).order(ByteOrder.LITTLE_ENDIAN)
    private fun seed(memory: ByteBuffer, value: Long) { memory.putLong(CaptureRing.WRITE, value); memory.putLong(CaptureRing.READ, value) }

    @Test fun headerMatchesNativeOffsetsAndReservedBytesAreZero() {
        val memory = memory()
        CaptureRing(memory, 8, 5)
        assertArrayEquals(intArrayOf(0x42525145, 1, 8, 2, 48000, 1), IntArray(6) { memory.getInt(it * 4) })
        for (i in 24 until CaptureRing.DATA) assertEquals(0, memory.get(i).toInt())
        assertEquals(288, memory.capacity())
    }

    @Test fun directReadsSplitAtWrapAndIgnorePosition() {
        val memory = memory()
        val ring = CaptureRing(memory, 8, 5)
        seed(memory, 6)
        val requests = mutableListOf<Int>()
        var sequence = 0
        val count = ring.readPeriod { destination, bytes ->
            requests += bytes / 4
            // Like AudioRecord, write from the slice BASE, not from its position.
            destination.position(destination.capacity())
            for (i in 0 until bytes / 4) {
                destination.putShort(i * 4, (++sequence).toShort())
                destination.putShort(i * 4 + 2, (-sequence).toShort())
            }
            bytes
        }
        assertEquals(listOf(2, 3), requests)
        assertEquals(5, count)
        assertEquals(11L, ring.writtenFrames())
        assertEquals(6L, memory.getLong(CaptureRing.READ))
        assertTrue(ring.lastWriteMonotonicNs() > 0)
        for (i in 0 until 5) assertEquals((i + 1).toShort(), memory.getShort(256 + ((6 + i) and 7) * 4))
    }

    @Test fun fullRingDropsNewFramesWithoutChangingReadOrWrite() {
        val memory = memory()
        val ring = CaptureRing(memory, 8, 5)
        val accepted = ShortArray(16) { (100 + it).toShort() }
        ring.writeSamples(accepted, 8, 111)
        val original = ByteArray(memory.capacity()) { memory.get(it) }
        assertEquals(5, ring.readPeriod { destination, bytes ->
            for (i in 0 until bytes) destination.put(i, 99)
            bytes
        })
        assertEquals(5L, ring.droppedFrames())
        assertEquals(8L, ring.writtenFrames())
        assertEquals(0L, memory.getLong(CaptureRing.READ))
        assertEquals(111L, ring.lastWriteMonotonicNs())
        for (i in 256 until memory.capacity()) assertEquals(original[i], memory.get(i))
    }

    @Test fun partialSpaceAcceptsThenDiscardsRestOfPeriod() {
        val memory = memory()
        val ring = CaptureRing(memory, 8, 5)
        ring.writeSamples(ShortArray(10), 5, 1)
        assertEquals(5, ring.readPeriod { _, bytes -> bytes })
        assertEquals(8L, ring.writtenFrames())
        assertEquals(2L, ring.droppedFrames())
        assertEquals(0L, memory.getLong(CaptureRing.READ))
    }

    @Test fun shortReadsAndSilenceDoNotPublishUnwrittenSamples() {
        val memory = memory()
        val ring = CaptureRing(memory, 8, 5)
        var calls = 0
        assertEquals(1, ring.readPeriod { _, _ -> if (calls++ == 0) 4 else 0 })
        assertEquals(1L, ring.writtenFrames())
        assertEquals(0L, ring.droppedFrames())
        assertEquals(0, ring.readPeriod { _, _ -> 0 })
        assertEquals(1L, ring.writtenFrames())
    }

    @Test fun signedAndUnsignedCounterWrapUseAcceptedFrameDistance() {
        for (base in longArrayOf(Long.MAX_VALUE - 1, -2)) {
            val memory = memory()
            val ring = CaptureRing(memory, 8, 5)
            seed(memory, base)
            ring.writeSamples(ShortArray(10), 5, 77)
            assertEquals(base + 5, ring.writtenFrames())
            assertEquals(5, CaptureRing.used(ring.writtenFrames(), base, 8))
        }
    }

    @Test(expected = IllegalStateException::class) fun corruptLiveCountersFailClosed() {
        val memory = memory()
        val ring = CaptureRing(memory, 8, 5)
        memory.putLong(CaptureRing.READ, 1)
        ring.readPeriod { _, bytes -> bytes }
    }

    @Test(expected = IllegalStateException::class) fun misalignedAudioReadIsRejected() {
        CaptureRing(memory(), 8, 5).readPeriod { _, _ -> 3 }
    }

    @Test(expected = IllegalArgumentException::class) fun nonPowerOfTwoCapacityIsRejected() {
        CaptureRing.bytes(7)
    }
}
