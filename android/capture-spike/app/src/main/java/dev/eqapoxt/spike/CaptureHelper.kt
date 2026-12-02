package dev.eqapoxt.spike

import android.content.Context
import android.media.AudioRecord
import android.os.Binder
import android.os.Bundle
import android.os.IBinder
import android.os.Process
import android.os.SharedMemory
import java.nio.ByteBuffer
import java.util.concurrent.locks.LockSupport

/** Shizuku instantiates this Binder in its shell-UID UserService process. */
class CaptureHelper() : CaptureBinder() {
    @Suppress("UNUSED_PARAMETER")
    constructor(context: Context) : this()

    private val lock = Any()
    @Volatile private var running = false
    @Volatile private var effect = false
    @Volatile private var detail = "Not started"
    @Volatile private var recordInfo = "Record not created"
    @Volatile private var trackInfo = "Track not created"
    @Volatile private var frames = 0L
    @Volatile private var stalls = 0L
    @Volatile private var peakText = "peak: no audio yet"
    @Volatile private var ringInfo = "No ring"
    @Volatile private var failure = ""
    private var thread: Thread? = null
    private var client: IBinder? = null
    private val death = IBinder.DeathRecipient { stop() }
    private var shell: ShellAudioPolicy? = null

    private fun policy(): ShellAudioPolicy = shell ?: ShellAudioPolicy().also { shell = it }

    override fun start(mode: Int, appUid: Int, client: IBinder): SharedMemory? = synchronized(lock) {
        require(mode in 0..1 && appUid >= 10000) { "Invalid mode or application UID" }
        require(Binder.getCallingUid() == appUid) { "Client UID does not match Binder caller" }
        val identity = Binder.clearCallingIdentity()
        try {
            stopLocked()
            failure = ""
            check(Process.myUid() == 2000) { "Expected shell UID 2000; actual UID ${Process.myUid()}" }
            this.client = client
            client.linkToDeath(death, 0)
            var record: AudioRecord? = null
            var memory: SharedMemory? = null
            var mapping: ByteBuffer? = null
            try {
                val policy = policy()
                record = policy.register(if (mode == 0) 2000 else appUid)
                detail = policy.registration
                check(record.state == AudioRecord.STATE_INITIALIZED) { "AudioRecord initialization failed" }
                check(record.sampleRate == PcmAudio.RATE && record.channelCount == 2 &&
                    record.audioFormat == android.media.AudioFormat.ENCODING_PCM_16BIT) { "Unexpected record format" }
                recordInfo = "record=${record.sampleRate} Hz/${record.channelCount} ch/encoding ${record.audioFormat}; " +
                    "buffer=${record.bufferSizeInFrames} frames"
                val ring = if (mode == 1) {
                    memory = SharedMemory.create("eqapoxt-pcm", SpscRing.BYTES)
                    mapping = memory.mapReadWrite()
                    SpscRing(mapping)
                } else null
                record.startRecording()
                check(record.recordingState == AudioRecord.RECORDSTATE_RECORDING) { "AudioRecord did not start" }
                frames = 0
                ringInfo = if (ring == null) "No ring" else "ring=${SpscRing.CAPACITY} frames"
                trackInfo = if (mode == 0) "Track starting" else "Track in app process"
                running = true
                val source = record
                val shared = memory
                val mapped = mapping
                thread = Thread({ pump(source, policy, ring, shared, mapped) }, "shell-capture").also { it.start() }
                memory
            } catch (error: Throwable) {
                failure = error.stackTraceToString()
                running = false
                cleanup(record, memory, mapping)
                unlinkClient()
                throw IllegalStateException("UID ${Process.myUid()}: $failure", error)
            }
        } finally {
            Binder.restoreCallingIdentity(identity)
        }
    }

    private fun pump(record: AudioRecord, policy: ShellAudioPolicy, ring: SpscRing?,
                     memory: SharedMemory?, mapping: ByteBuffer?) {
        var output: PcmAudio.Output? = null
        try {
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
            if (ring == null) output = PcmAudio.Output(policy.context)
            val samples = ShortArray(PcmAudio.BLOCK * 2)
            val active = { running }
            var nextSnapshot = 0L
            var lastRead = System.nanoTime()
            var stalled = false
            var peak = 0
            var peakSince = lastRead
            while (running) {
                val count = record.read(samples, 0, samples.size, AudioRecord.READ_NON_BLOCKING)
                check(count >= 0 && count % 2 == 0) { "AudioRecord.read=$count" }
                if (count == 0) {
                    // The submix may deliver nothing while no app plays; that is not a failure.
                    if (!stalled && System.nanoTime() - lastRead > 500_000_000L) { stalled = true; stalls++ }
                    LockSupport.parkNanos(1_000_000)
                    continue
                }
                stalled = false
                lastRead = System.nanoTime()
                for (i in 0 until count) {
                    val v = samples[i].toInt()
                    val a = if (v < 0) -v else v
                    if (a > peak) peak = a
                }
                if (lastRead - peakSince >= 1_000_000_000L) {
                    peakText = if (peak == 0) "peak (last 1 s): digital silence"
                    else "peak (last 1 s): %.1f dBFS".format(20.0 * Math.log10(peak / 32768.0))
                    peak = 0
                    peakSince = lastRead
                }
                if (ring != null) ring.offer(samples, count / 2)
                else output!!.write(samples, count, effect, active)
                frames += count / 2
                if (lastRead >= nextSnapshot) {
                    output?.let { trackInfo = "${it.description}; played frames=${it.frames}" }
                    if (ring != null) ringInfo = "ring=${SpscRing.CAPACITY} frames; underrun blocks=${ring.underruns()}; " +
                        "overrun blocks=${ring.overruns()}; dropped frames=${ring.droppedFrames()}"
                    nextSnapshot = lastRead + 250_000_000L
                }
            }
        } catch (error: Throwable) {
            failure = error.stackTraceToString()
        } finally {
            running = false
            runCatching { output?.close() }.onFailure { failure += "\n$it" }
            cleanup(record, memory, mapping)
        }
    }

    private fun cleanup(record: AudioRecord?, memory: SharedMemory?, mapping: ByteBuffer?) {
        runCatching { record?.stop() }
        runCatching { record?.release() }
        // Policy death is the final recovery if the framework refuses explicit unregister.
        try { shell?.close() } catch (error: Throwable) {
            failure += "\nunregisterAudioPolicy: ${error.stackTraceToString()}"
            Process.killProcess(Process.myPid())
        }
        if (mapping != null) SharedMemory.unmap(mapping)
        memory?.close()
    }

    override fun stop() = synchronized(lock) {
        val identity = Binder.clearCallingIdentity()
        try { stopLocked() } finally { Binder.restoreCallingIdentity(identity) }
    }

    private fun stopLocked() {
        running = false
        thread?.let {
            it.join(4000)
            if (it.isAlive) Process.killProcess(Process.myPid())
        }
        thread = null
        unlinkClient()
    }

    private fun unlinkClient() {
        client?.let { runCatching { it.unlinkToDeath(death, 0) } }
        client = null
    }

    override fun setEffect(enabled: Boolean) { effect = enabled }
    override fun status(): Bundle = Bundle().apply {
        putInt("uid", Process.myUid())
        putBoolean("running", running)
        putString("registration", detail)
        putString("record", recordInfo)
        putString("track", trackInfo)
        putString("ring", ringInfo)
        putLong("frames", frames)
        putString("level", "$peakText; gaps over 0.5 s=$stalls")
        putString("error", failure)
    }

    override fun playClick(): Long {
        val identity = Binder.clearCallingIdentity()
        try {
            val context = synchronized(lock) { policy().context }
            return PcmAudio.click(context)
        } finally { Binder.restoreCallingIdentity(identity) }
    }

    override fun destroy() {
        stop()
        Process.killProcess(Process.myPid())
    }
}
