// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.Context
import android.media.AudioFormat
import android.media.AudioRecord
import android.os.Binder
import android.os.Bundle
import android.os.IBinder
import android.os.Process
import android.os.SharedMemory
import android.util.Log
import java.nio.ByteBuffer
import java.util.concurrent.locks.LockSupport

/** Privileged producer. All FilterEngine/AAudio work belongs to the app process. */
class CaptureHelper() : CaptureBinder() {
    @Suppress("UNUSED_PARAMETER")
    constructor(context: Context) : this()

    private val lock = Any()
    private var worker: Thread? = null
    private var client: IBinder? = null
    private val clientDeath = IBinder.DeathRecipient { stop() }
    @Volatile private var running = false
    @Volatile private var error = ""
    @Volatile private var registration = "Not registered"
    @Volatile private var recordInfo = ""
    @Volatile private var acceptedFrames = 0L
    @Volatile private var droppedFrames = 0L
    @Volatile private var lastWriteNs = 0L
    @Volatile private var largestBurstFrames = 0

    override fun start(appUid: Int, client: IBinder): Bundle = synchronized(lock) {
        require(appUid >= 10000 && Binder.getCallingUid() == appUid) { "Client UID mismatch" }
        val identity = Binder.clearCallingIdentity()
        try {
            stopLocked()
            check(Process.myUid() in ShellIdentity.PRIVILEGED_UIDS) {
                "Capture requires a privileged UID (shell 2000 or root 0); actual UID ${Process.myUid()}"
            }
            error = ""
            var policy: CapturePolicy? = null
            var record: AudioRecord? = null
            var shared: SharedMemory? = null
            var mapped: ByteBuffer? = null
            try {
                this.client = client
                client.linkToDeath(clientDeath, 0)
                policy = CapturePolicy()
                record = policy.register(appUid)
                registration = policy.registration
                check(record.state == AudioRecord.STATE_INITIALIZED && record.sampleRate == CaptureRing.RATE &&
                    record.channelCount == CaptureRing.CHANNELS && record.audioFormat == AudioFormat.ENCODING_PCM_16BIT) {
                    "Capture format is not 48000 Hz/stereo/PCM16"
                }
                recordInfo = "${record.sampleRate} Hz/${record.channelCount} ch/PCM16; buffer=${record.bufferSizeInFrames} frames"
                shared = SharedMemory.create("eqapoxt-capture-v1", CaptureRing.bytes(CaptureRing.CAPACITY))
                mapped = shared.mapReadWrite()
                val ring = CaptureRing(mapped, CaptureRing.CAPACITY, CaptureRing.PERIOD)
                record.startRecording()
                check(record.recordingState == AudioRecord.RECORDSTATE_RECORDING) { "AudioRecord failed to start" }
                acceptedFrames = 0
                droppedFrames = 0
                lastWriteNs = 0
                largestBurstFrames = 0
                running = true
                val capture = record
                val route = policy
                val memory = shared
                val mapping = mapped
                val response = Bundle().apply {
                    putParcelable("ring", shared)
                    putInt("capturePeriodFrames", CaptureRing.BURST)
                    putInt("helperUid", Process.myUid())
                }
                worker = Thread({ pump(capture, route, memory, mapping, ring) }, "eqapoxt-capture").also { it.start() }
                response
            } catch (failure: Throwable) {
                error = failure.stackTraceToString()
                running = false
                cleanup(record, policy, shared, mapped)
                unlinkClient()
                throw IllegalStateException("Capture helper UID ${Process.myUid()}: $error", failure)
            }
        } finally { Binder.restoreCallingIdentity(identity) }
    }

    private fun pump(record: AudioRecord, policy: CapturePolicy, shared: SharedMemory, mapped: ByteBuffer, ring: CaptureRing) {
        try {
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
            val reader = CaptureRing.Reader { destination, bytes ->
                record.read(destination, bytes, AudioRecord.READ_NON_BLOCKING)
            }
            var burst = 0
            while (running) {
                val count = ring.readPeriod(reader)
                acceptedFrames = ring.writtenFrames()
                droppedFrames = ring.droppedFrames()
                lastWriteNs = ring.lastWriteMonotonicNs()
                // The most frames that arrived without a pause: what BURST has to cover.
                burst = if (count == 0) 0 else burst + count
                if (burst > largestBurstFrames) largestBurstFrames = burst
                // An idle submix is not a capture error. A nonblocking read also makes stop bounded.
                if (count == 0) LockSupport.parkNanos(1_000_000)
            }
        } catch (failure: Throwable) {
            error = failure.stackTraceToString()
            Log.e("EqapoCapture", "Capture failed", failure)
        } finally {
            running = false
            cleanup(record, policy, shared, mapped)
        }
    }

    private fun cleanup(record: AudioRecord?, policy: CapturePolicy?, shared: SharedMemory?, mapped: ByteBuffer?) {
        runCatching { record?.stop() }
        runCatching { record?.release() }
        try { policy?.close() } catch (failure: Throwable) {
            Log.e("EqapoCapture", "Cannot unregister policy; terminating its Binder owner", failure)
            Process.killProcess(Process.myPid())
        }
        if (mapped != null) SharedMemory.unmap(mapped)
        shared?.close()
    }

    override fun stop() = synchronized(lock) {
        val identity = Binder.clearCallingIdentity()
        try { stopLocked() } finally { Binder.restoreCallingIdentity(identity) }
    }

    private fun stopLocked() {
        running = false
        worker?.let {
            it.join(4000)
            if (it.isAlive) Process.killProcess(Process.myPid())
        }
        worker = null
        unlinkClient()
    }

    private fun unlinkClient() {
        client?.let { runCatching { it.unlinkToDeath(clientDeath, 0) } }
        client = null
    }

    override fun status(): Bundle = Bundle().apply {
        putInt("uid", Process.myUid())
        putBoolean("running", running)
        putString("registration", registration)
        putString("record", recordInfo)
        putInt("capturePeriodFrames", CaptureRing.BURST)
        putInt("largestBurstFrames", largestBurstFrames)
        putLong("acceptedFrames", acceptedFrames)
        putLong("producerDroppedFrames", droppedFrames)
        putLong("lastWriteMonotonicNs", lastWriteNs)
        putString("error", error)
    }

    override fun destroy() {
        stop()
        Process.killProcess(Process.myPid())
    }
}
