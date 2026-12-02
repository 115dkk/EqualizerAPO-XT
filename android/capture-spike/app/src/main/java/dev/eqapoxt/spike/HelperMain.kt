package dev.eqapoxt.spike

import android.media.AudioRecord
import android.os.Process
import java.util.Locale
import kotlin.math.log10
import kotlin.math.sqrt

/** Headless entry for `app_process`, for a shell (adb) session without Shizuku:
 * registers the reroute policy as the shell UID, reads the mix for a fixed time
 * and prints what arrived every half second. It only captures: nothing is played
 * back, so rerouted media is silent while it runs, and the policy is removed on
 * exit.
 *
 *   CLASSPATH=<path of this APK> app_process / dev.eqapoxt.spike.HelperMain [seconds] [excludedUid] [readFrames] [onsetLevel]
 *
 * With a small readFrames (240, say) it also prints `onset_ns=<CLOCK_MONOTONIC>` for
 * the first sample above onsetLevel (16 of 32768 by default) after 0.3 s below it,
 * to be compared with the time a test source wrote that sample. A higher level
 * finds a loudness step inside a continuous tone.
 */
object HelperMain {
    @JvmStatic
    fun main(args: Array<String>) {
        val seconds = args.getOrNull(0)?.toIntOrNull()?.coerceIn(1, 120) ?: 8
        val excluded = args.getOrNull(1)?.toIntOrNull() ?: Process.myUid()
        val readFrames = args.getOrNull(2)?.toIntOrNull()?.coerceIn(48, 4800) ?: 2400
        val onsetLevel = args.getOrNull(3)?.toIntOrNull()?.coerceIn(1, 32767) ?: 16
        println("uid=${Process.myUid()} seconds=$seconds excludedUid=$excluded")
        var shell: ShellAudioPolicy? = null
        var record: AudioRecord? = null
        var code = 0
        try {
            shell = ShellAudioPolicy()
            val policy = shell
            Runtime.getRuntime().addShutdownHook(Thread { runCatching { policy.close() } })
            record = policy.register(excluded)
            println(policy.registration)
            println("record: rate=${record.sampleRate} channels=${record.channelCount} encoding=${record.audioFormat} " +
                "bufferFrames=${record.bufferSizeInFrames} state=${record.state}")
            record.startRecording()
            println("recordingState=${record.recordingState}")
            val samples = ShortArray(readFrames * 2)
            var silentFrames = 48000L
            val start = System.nanoTime()
            val end = start + seconds * 1_000_000_000L
            var windowEnd = start + 500_000_000L
            var peak = 0
            var frames = 0L
            var total = 0L
            var squares = 0.0
            while (System.nanoTime() < end) {
                val count = record.read(samples, 0, samples.size, AudioRecord.READ_BLOCKING)
                if (count < 0) {
                    println("read error $count")
                    code = 2
                    break
                }
                val readAt = System.nanoTime()
                for (i in 0 until count) {
                    val v = samples[i].toInt()
                    val a = if (v < 0) -v else v
                    if (a > peak) peak = a
                    squares += v.toDouble() * v
                    if (a > onsetLevel) {
                        // 0.3 s below the level before it makes this the start of a new sound.
                        if (silentFrames >= 14400) {
                            val framesAfter = (count - i) / 2
                            println("onset_ns=${readAt - framesAfter * 1_000_000_000L / 48000}")
                        }
                        silentFrames = 0
                    } else if (i % 2 == 0) silentFrames++
                }
                frames += count / 2
                total += count / 2
                val now = System.nanoTime()
                if (now >= windowEnd) {
                    val peakText = if (peak == 0) "silence" else String.format(Locale.US, "%.1f dBFS", 20 * log10(peak / 32768.0))
                    val rmsText = if (frames == 0L || squares == 0.0) "silence"
                    else String.format(Locale.US, "%.1f dBFS", 20 * log10(sqrt(squares / (frames * 2)) / 32768.0))
                    println(String.format(Locale.US, "t=%.1fs frames=%d peak=%s rms=%s", (now - start) / 1e9, frames, peakText, rmsText))
                    peak = 0
                    frames = 0
                    squares = 0.0
                    windowEnd += 500_000_000L
                }
            }
            println("total frames=$total")
        } catch (error: Throwable) {
            println("FAILED: " + error.stackTraceToString())
            code = 1
        } finally {
            runCatching { record?.stop() }
            runCatching { record?.release() }
            runCatching { shell?.close() }
                .onSuccess { println("policy unregistered") }
                .onFailure { println("unregister failed: $it") }
        }
        System.out.flush()
        System.exit(code)
    }
}
