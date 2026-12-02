package dev.eqapoxt.spike

import android.content.Context
import android.os.Process
import android.os.SharedMemory
import java.util.Arrays
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit

/** The audio thread owns all mapped memory and AudioTrack lifetime. */
class AppPlayer(private val context: Context, private val memory: SharedMemory) : AutoCloseable {
    @Volatile var effect = false
    @Volatile var running = true
        private set
    @Volatile var status = "App track starting"
        private set
    @Volatile var error = ""
        private set
    private val ready = CompletableFuture<Unit>()
    private val worker = Thread({ pump() }, "app-pcm-playback")

    fun start() {
        worker.start()
        ready.get(5, TimeUnit.SECONDS)
    }

    private fun pump() {
        var mapping: java.nio.ByteBuffer? = null
        var output: PcmAudio.Output? = null
        try {
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
            mapping = memory.mapReadWrite()
            val ring = SpscRing(mapping)
            output = PcmAudio.Output(context)
            val samples = ShortArray(PcmAudio.BLOCK * 2)
            val active = { running }
            var nextSnapshot = 0L
            ready.complete(Unit)
            while (running) {
                val count = ring.poll(samples, PcmAudio.BLOCK)
                // Fixed output cadence: silence on a short read, rather than a busy polling loop.
                Arrays.fill(samples, count * 2, samples.size, 0.toShort())
                output.write(samples, samples.size, effect, active)
                val now = System.nanoTime()
                if (now >= nextSnapshot) {
                    status = "${output.description}; played frames=${output.frames}; " +
                        "ring underrun blocks=${ring.underruns()}; overrun blocks=${ring.overruns()}; " +
                        "dropped frames=${ring.droppedFrames()}"
                    nextSnapshot = now + 250_000_000L
                }
            }
        } catch (failure: Throwable) {
            error = failure.stackTraceToString()
            ready.completeExceptionally(failure)
        } finally {
            running = false
            runCatching { output?.close() }.onFailure { error += "\n$it" }
            if (mapping != null) SharedMemory.unmap(mapping)
            memory.close()
        }
    }

    override fun close() {
        running = false
        worker.join(4000)
        check(!worker.isAlive) { "App playback thread did not stop" }
    }
}
