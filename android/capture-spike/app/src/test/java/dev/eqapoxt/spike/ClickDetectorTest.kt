package dev.eqapoxt.spike

import org.junit.Assert.*
import org.junit.Test
import kotlin.random.Random

class ClickDetectorTest {
    @Test fun detectsKnownOnset() {
        val samples = ShortArray(48000)
        for (i in 12000..12030) samples[i] = 9000
        assertEquals(12000, ClickDetector.onset(samples, 6000, 9000))
    }

    @Test fun detectsNegativeClickInNoise() {
        val random = Random(42)
        val samples = ShortArray(24000) { random.nextInt(-200, 201).toShort() }
        for (i in 10123..10153) samples[i] = -8000
        assertEquals(10123, ClickDetector.onset(samples, 6000, 8000))
    }

    @Test fun silenceAndNoiseHaveNoClick() {
        assertNull(ClickDetector.onset(ShortArray(1000), 100, 100))
        val random = Random(17)
        assertNull(ClickDetector.onset(ShortArray(10000) { random.nextInt(-300, 301).toShort() }, 2000, 2000))
    }

    @Test fun isolatedSpikeDoesNotTrigger() {
        val samples = ShortArray(1000)
        samples[200] = Short.MAX_VALUE
        samples[300] = Short.MIN_VALUE
        assertNull(ClickDetector.onset(samples, 100, 100))
    }

    @Test fun thresholdAdaptsToNoiseAndBoundsSearch() {
        val samples = ShortArray(2000) { if (it % 2 == 0) 1000 else -1000 }
        for (i in 300..310) samples[i] = 16000
        for (i in 1001..1011) samples[i] = 16000
        assertEquals(1001, ClickDetector.onset(samples, 200, 500))
    }

    @Test fun onsetAtEndAndShortSignal() {
        val samples = ShortArray(10)
        samples[7] = 5000; samples[8] = 5000; samples[9] = 5000
        assertEquals(7, ClickDetector.onset(samples, 2, 2))
        assertNull(ClickDetector.onset(shortArrayOf(0), 1, 1))
    }

    @Test fun statisticsUseMedianAndFullRange() {
        val stats = ClickDetector.summarize(listOf(100.0, 9.0, 11.0, 10.0, 12.0))
        assertEquals(11.0, stats.median, 0.0)
        assertEquals(91.0, stats.spread, 0.0)
        assertEquals(2.5, ClickDetector.summarize(listOf(4.0, 1.0)).median, 0.0)
    }
}
