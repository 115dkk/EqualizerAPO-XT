package dev.eqapoxt.spike

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit
import org.junit.Assert.*
import org.junit.Test

class SpscRingTest {
    private fun memory(): ByteBuffer = ByteBuffer.allocateDirect(SpscRing.BYTES).order(ByteOrder.nativeOrder())

    @Test fun fullEmptyAndCounters() {
        val ring = SpscRing(memory())
        val input = ShortArray(SpscRing.CAPACITY * 2) { it.toShort() }
        val output = ShortArray(input.size)
        assertEquals(0, ring.poll(output, 1))
        assertEquals(1L, ring.underruns())
        assertEquals(SpscRing.CAPACITY, ring.offer(input, SpscRing.CAPACITY))
        assertEquals(0, ring.offer(input, 1))
        assertEquals(1L, ring.overruns())
        assertEquals(1L, ring.droppedFrames())
        assertEquals(SpscRing.CAPACITY, ring.poll(output, SpscRing.CAPACITY))
        assertArrayEquals(input, output)
    }

    @Test fun wrapsBothStorageAndSignedIndices() {
        val memory = memory()
        memory.putInt(0, Int.MAX_VALUE - 2)
        memory.putInt(64, Int.MAX_VALUE - 2)
        val ring = SpscRing(memory)
        val samples = ShortArray(20) { (100 + it).toShort() }
        assertEquals(10, ring.offer(samples, 10))
        val output = ShortArray(20)
        assertEquals(10, ring.poll(output, 10))
        assertArrayEquals(samples, output)
        assertEquals(0, SpscRing.used(memory.getInt(0), memory.getInt(64)))
    }

    @Test fun partialOverflowKeepsUnreadFrames() {
        val ring = SpscRing(memory())
        val samples = ShortArray(SpscRing.CAPACITY * 2) { 10 }
        ring.offer(samples, SpscRing.CAPACITY - 1)
        assertEquals(1, ring.offer(shortArrayOf(20, 21, 22, 23), 2))
        val output = ShortArray(samples.size)
        ring.poll(output, SpscRing.CAPACITY)
        assertEquals(10.toShort(), output[0])
        assertEquals(20.toShort(), output[output.size - 2])
        assertEquals(21.toShort(), output.last())
        assertEquals(1L, ring.droppedFrames())
    }

    @Test(expected = IllegalStateException::class) fun rejectsCorruptIndices() {
        SpscRing.used(SpscRing.CAPACITY + 1, 0)
    }

    @Test fun acquireReleasePublishesStereoFramesInOrder() {
        val memory = memory()
        val producer = SpscRing(memory.duplicate())
        val consumer = SpscRing(memory.duplicate())
        val frames = 100000
        val writing = CompletableFuture.runAsync {
            val pair = ShortArray(2)
            for (i in 0 until frames) {
                pair[0] = i.toShort(); pair[1] = i.inv().toShort()
                while (producer.offer(pair, 1) == 0) Thread.yield()
            }
        }
        val reading = CompletableFuture.runAsync {
            val pair = ShortArray(2)
            for (i in 0 until frames) {
                while (consumer.poll(pair, 1) == 0) Thread.yield()
                assertEquals(i.toShort(), pair[0])
                assertEquals(i.inv().toShort(), pair[1])
            }
        }
        CompletableFuture.allOf(writing, reading).get(15, TimeUnit.SECONDS)
    }
}
