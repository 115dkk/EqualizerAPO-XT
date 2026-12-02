package dev.eqapoxt.spike

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.os.Build
import java.util.concurrent.locks.LockSupport
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.sin

object PcmAudio {
    const val RATE = 48000
    const val BLOCK = 240
    fun format(): AudioFormat = AudioFormat.Builder().setSampleRate(RATE)
        .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build()
    fun attributes(): AudioAttributes = AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build()

    class Output(context: Context) : AutoCloseable {
        private val minimum = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_STEREO,
            AudioFormat.ENCODING_PCM_16BIT).also { check(it > 0) { "AudioTrack min buffer=$it" } }
        val track: AudioTrack = AudioTrack.Builder().apply {
            // API 33 uses ActivityThread's application; ShellAudioPolicy installs shell identity there.
            if (Build.VERSION.SDK_INT >= 34) setContext(context)
        }.setAudioAttributes(attributes())
            .setAudioFormat(format()).setTransferMode(AudioTrack.MODE_STREAM)
            .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
            .setBufferSizeInBytes(maxOf(minimum * 4, BLOCK * 4 * 8)).build()
        private val filter = LowPass()
        @Volatile var frames = 0L
            private set
        @Volatile var description = ""
            private set
        private var observedUnderruns = 0

        init {
            try {
                check(track.state == AudioTrack.STATE_INITIALIZED) { "AudioTrack initialization failed" }
                check(track.setBufferSizeInFrames((minimum + 3) / 4) > 0) { "Track buffer configuration failed" }
                track.play()
                refresh()
            } catch (failure: Throwable) {
                track.release()
                throw failure
            }
        }

        fun write(samples: ShortArray, count: Int, effect: Boolean, active: () -> Boolean) {
            filter.process(samples, count, effect)
            var offset = 0
            var lastProgress = System.nanoTime()
            while (offset < count && active()) {
                val n = track.write(samples, offset, count - offset, AudioTrack.WRITE_NON_BLOCKING)
                check(n >= 0) { "AudioTrack.write=$n" }
                if (n == 0) {
                    check(System.nanoTime() - lastProgress < 2_000_000_000L) { "AudioTrack stalled for 2 s" }
                    LockSupport.parkNanos(1_000_000)
                } else {
                    offset += n
                    frames += n / 2
                    lastProgress = System.nanoTime()
                }
            }
            val underruns = track.underrunCount
            if (underruns > observedUnderruns) {
                // Start at the platform minimum; increase one 5 ms block only on actual underruns.
                track.setBufferSizeInFrames(minOf(track.bufferCapacityInFrames, track.bufferSizeInFrames + BLOCK))
                observedUnderruns = underruns
                refresh()
            }
        }

        private fun refresh() {
            description = "track=${track.sampleRate} Hz/${track.channelCount} ch/encoding ${track.audioFormat}; " +
                "buffer=${track.bufferSizeInFrames} frames; capacity=${track.bufferCapacityInFrames}; " +
                "performance=${track.performanceMode}; underruns=${track.underrunCount}"
        }

        override fun close() {
            try { track.pause(); track.flush() } finally { track.release() }
        }
    }

    private class LowPass {
        private val alpha = 1.0 - exp(-2.0 * PI * 800.0 / RATE)
        private val state = DoubleArray(2)
        fun process(samples: ShortArray, count: Int, enabled: Boolean) {
            for (i in 0 until count) {
                val channel = i and 1
                state[channel] += alpha * (samples[i] - state[channel])
                if (enabled) samples[i] = state[channel].toInt().coerceIn(-32768, 32767).toShort()
            }
        }
    }

    /** Returns CLOCK_MONOTONIC time immediately before play(), shared across both processes. */
    fun click(context: Context): Long {
        val samples = ShortArray(RATE / 10 * 2)
        for (f in 0 until 720) {
            val value = (12000 * sin(2 * PI * 1200 * f / RATE) * (1.0 - f / 720.0)).toInt().toShort()
            samples[2 * f] = value
            samples[2 * f + 1] = value
        }
        val track = AudioTrack.Builder().apply {
            // API 33 uses ActivityThread's application; ShellAudioPolicy installs shell identity there.
            if (Build.VERSION.SDK_INT >= 34) setContext(context)
        }.setAudioAttributes(attributes())
            .setAudioFormat(format()).setTransferMode(AudioTrack.MODE_STATIC)
            .setBufferSizeInBytes(samples.size * 2).build()
        try {
            check(track.state == AudioTrack.STATE_INITIALIZED) { "Click track initialization failed" }
            check(track.write(samples, 0, samples.size) == samples.size) { "Short click write" }
            val started = System.nanoTime()
            track.play()
            val deadline = started + 1_500_000_000L
            while (track.playbackHeadPosition < samples.size / 2) {
                check(System.nanoTime() < deadline) { "Click playback did not complete" }
                LockSupport.parkNanos(2_000_000)
            }
            return started
        } finally {
            track.release()
        }
    }
}
