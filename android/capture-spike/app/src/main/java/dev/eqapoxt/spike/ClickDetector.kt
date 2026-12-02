package dev.eqapoxt.spike

import kotlin.math.abs
import kotlin.math.max
import kotlin.math.sqrt

/** Threshold onset detector for a quiet room, not a music/click classifier. */
object ClickDetector {
    fun onset(samples: ShortArray, noiseFrames: Int, searchFrom: Int): Int? {
        require(noiseFrames in 1..samples.size)
        require(searchFrom in noiseFrames..samples.size)
        var energy = 0.0
        for (i in 0 until noiseFrames) energy += samples[i].toDouble() * samples[i]
        val threshold = max(800.0, sqrt(energy / noiseFrames) * 8.0)
        var consecutive = 0
        for (i in searchFrom until samples.size) {
            if (abs(samples[i].toInt()) >= threshold) consecutive++ else consecutive = 0
            // Reject isolated impulses. A 1.2 kHz click supplies many qualifying runs.
            if (consecutive == 3) return i - 2
        }
        return null
    }

    data class Summary(val median: Double, val minimum: Double, val maximum: Double) {
        val spread: Double get() = maximum - minimum
    }

    fun summarize(values: List<Double>): Summary {
        require(values.isNotEmpty() && values.all { it.isFinite() })
        val sorted = values.sorted()
        val middle = sorted.size / 2
        val median = if (sorted.size % 2 == 0) (sorted[middle - 1] + sorted[middle]) / 2 else sorted[middle]
        return Summary(median, sorted.first(), sorted.last())
    }
}
