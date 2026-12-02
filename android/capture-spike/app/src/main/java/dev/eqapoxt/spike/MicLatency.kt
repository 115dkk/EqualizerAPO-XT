package dev.eqapoxt.spike

import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTimestamp
import android.media.MediaRecorder
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit
import java.util.concurrent.locks.LockSupport

object MicLatency {
    data class Trial(val milliseconds: Double?, val note: String)

    @SuppressLint("MissingPermission") // Permission checked immediately below; activity requests it.
    fun trial(context: Context, cancelled: () -> Boolean, click: () -> Long): Trial {
        check(context.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
            "Grant microphone permission first"
        }
        val minimum = AudioRecord.getMinBufferSize(PcmAudio.RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
        check(minimum > 0) { "Microphone min buffer=$minimum" }
        val record = AudioRecord.Builder().setContext(context)
            .setAudioSource(MediaRecorder.AudioSource.UNPROCESSED)
            .setAudioFormat(AudioFormat.Builder().setSampleRate(PcmAudio.RATE).setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setBufferSizeInBytes(maxOf(minimum * 4, PcmAudio.RATE / 2)).build()
        var clickFuture: CompletableFuture<Long>? = null
        try {
            check(record.state == AudioRecord.STATE_INITIALIZED) { "Microphone initialization failed" }
            check(record.sampleRate == PcmAudio.RATE) { "Unexpected microphone rate ${record.sampleRate}" }
            val samples = ShortArray(PcmAudio.RATE * 2)
            record.startRecording()
            check(record.recordingState == AudioRecord.RECORDSTATE_RECORDING) { "Microphone did not start" }
            var count = 0
            val deadline = System.nanoTime() + 4_000_000_000L
            while (count < samples.size) {
                check(!cancelled()) { "Latency test cancelled; keep the activity visible" }
                check(System.nanoTime() < deadline) { "Microphone read timed out" }
                val n = record.read(samples, count, minOf(480, samples.size - count), AudioRecord.READ_NON_BLOCKING)
                check(n >= 0) { "Microphone read=$n" }
                count += n
                if (count >= PcmAudio.RATE / 4 && clickFuture == null) {
                    // The microphone reader must keep draining while a remote click is playing.
                    clickFuture = CompletableFuture.supplyAsync(click)
                }
                if (n == 0) LockSupport.parkNanos(1_000_000)
            }
            val stamp = AudioTimestamp()
            check(record.getTimestamp(stamp, AudioTimestamp.TIMEBASE_MONOTONIC) == AudioRecord.SUCCESS) {
                "Microphone provides no monotonic timestamp; no latency estimate is reported"
            }
            val played = requireNotNull(clickFuture).get(3, TimeUnit.SECONDS)
            val onset = ClickDetector.onset(samples, PcmAudio.RATE / 8, PcmAudio.RATE / 5)
                ?: return Trial(null, "No click detected (check speaker route, media volume and room noise)")
            val onsetTime = stamp.nanoTime + (onset.toLong() - stamp.framePosition) * 1_000_000_000L / PcmAudio.RATE
            val latency = (onsetTime - played) / 1_000_000.0
            if (latency !in 0.0..1500.0) return Trial(null, "Rejected onset: $latency ms (noise or timestamp mismatch)")
            return Trial(latency, "mic=${record.sampleRate} Hz/${record.channelCount} ch/encoding ${record.audioFormat}; " +
                "buffer=${record.bufferSizeInFrames} frames; device=${record.routedDevice?.type}; " +
                "onset frame=$onset; monotonic timestamp")
        } finally {
            runCatching { record.stop() }
            record.release()
            // No click may leak into the next trial, or across a policy transition.
            runCatching { clickFuture?.get(3, TimeUnit.SECONDS) }
        }
    }
}
