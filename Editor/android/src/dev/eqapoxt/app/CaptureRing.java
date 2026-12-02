// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Producer for android/session/SharedRing.h. Offsets are bytes, not a Java/C++ ABI.
 * The single consumer exclusively owns READ. All counters wrap modulo 2^64.
 */
public final class CaptureRing {
    public static final int MAGIC = 0x42525145, VERSION = 1;
    public static final int DATA = 256, WRITE = 64, READ = 128, TIME = 192, DROPPED = 200;
    public static final int CHANNELS = 2, RATE = 48000, FRAME_BYTES = 4;
    public static final int CAPACITY = 8192, PERIOD = 240;
    /** What the session is told the capture period is. The helper reads PERIOD frames at a
     * time, but a loopback AudioRecord hands them over in bursts: 960 frames (20 ms) at a time
     * on the Galaxy S26 Ultra this was first run on. A queue sized for 240 threw half of each
     * burst away and ran dry before the next. The session needs CAPACITY to be at least four
     * times its target fill, which is this plus an output block and the resampler's headroom. */
    public static final int BURST = 960;
    private static final VarHandle LONGS = MethodHandles.byteBufferViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
    private final ByteBuffer memory;
    private final ByteBuffer[] views;
    private final ByteBuffer discard;
    private final int capacity, period;

    @FunctionalInterface
    public interface Reader {
        // AudioRecord ignores position/limit: the supplied slice's BASE is the destination.
        int read(ByteBuffer destination, int bytes);
    }

    public static int bytes(int capacity) {
        if (capacity <= 0 || capacity > (1 << 20) || (capacity & (capacity - 1)) != 0)
            throw new IllegalArgumentException("Invalid ring capacity");
        return DATA + capacity * FRAME_BYTES;
    }

    public CaptureRing(ByteBuffer memory, int capacity, int period) {
        if (!memory.isDirect() || memory.isReadOnly() || memory.capacity() != bytes(capacity)
                || period <= 0 || period > capacity || ByteOrder.nativeOrder() != ByteOrder.LITTLE_ENDIAN)
            throw new IllegalArgumentException("Invalid capture mapping or period");
        this.memory = memory.order(ByteOrder.LITTLE_ENDIAN);
        this.capacity = capacity;
        this.period = period;
        for (int i = 0; i < memory.capacity(); i++) memory.put(i, (byte) 0);
        memory.putInt(0, MAGIC);
        memory.putInt(4, VERSION);
        memory.putInt(8, capacity);
        memory.putInt(12, CHANNELS);
        memory.putInt(16, RATE);
        memory.putInt(20, 1); // interleaved signed PCM16
        // Reuse slices even after short reads. Changing ByteBuffer.position is NOT
        // sufficient for AudioRecord.read; prebuild a direct base view for each slot.
        views = new ByteBuffer[capacity];
        for (int i = 0; i < capacity; i++) {
            ByteBuffer region = memory.duplicate();
            region.position(DATA + i * FRAME_BYTES);
            views[i] = region.slice().order(ByteOrder.LITTLE_ENDIAN);
        }
        discard = ByteBuffer.allocateDirect(period * FRAME_BYTES);
    }

    public static int used(long write, long read, int capacity) {
        long count = write - read; // deliberate two's-complement wrap
        if (count < 0 || count > capacity) throw new IllegalStateException("Corrupt ring counters");
        return (int) count;
    }

    public static int contiguous(long write, int available, int capacity, int requested) {
        return Math.min(Math.min(available, requested), capacity - ((int) write & (capacity - 1)));
    }

    public long writtenFrames() { return (long) LONGS.getAcquire(memory, WRITE); }
    public long droppedFrames() { return (long) LONGS.getAcquire(memory, DROPPED); }
    public long lastWriteMonotonicNs() { return (long) LONGS.getAcquire(memory, TIME); }

    /** Drains at most one capture period, splitting at wrap/free space. Never overwrites.
     * Returns frames read, including discarded new frames. No per-period allocation.
     */
    public int readPeriod(Reader reader) {
        int total = 0;
        while (total < period) {
            long write = writtenFrames();
            long read = (long) LONGS.getAcquire(memory, READ);
            int free = capacity - used(write, read, capacity);
            boolean dropping = free == 0;
            int count = dropping ? period - total : contiguous(write, free, capacity, period - total);
            ByteBuffer target = dropping ? discard : views[(int) write & (capacity - 1)];
            int received = reader.read(target, count * FRAME_BYTES);
            if (received < 0 || received > count * FRAME_BYTES || received % FRAME_BYTES != 0)
                throw new IllegalStateException("AudioRecord.read=" + received);
            if (received == 0) break;
            int frames = received / FRAME_BYTES;
            if (dropping) LONGS.setRelease(memory, DROPPED, droppedFrames() + frames);
            else publish(write + frames, System.nanoTime());
            total += frames;
        }
        return total;
    }

    private void publish(long write, long monotonicNs) {
        // SharedRing.h requires timestamp before the release publication of accepted PCM.
        LONGS.setRelease(memory, TIME, monotonicNs);
        LONGS.setRelease(memory, WRITE, write);
    }

    /** Alternate in-memory producer, also used by the JVM/native protocol fixture. */
    public int writeSamples(short[] samples, int frames, long monotonicNs) {
        if (frames < 0 || frames > samples.length / CHANNELS) throw new IllegalArgumentException("Invalid PCM length");
        long write = writtenFrames();
        int free = capacity - used(write, (long) LONGS.getAcquire(memory, READ), capacity);
        int accepted = Math.min(frames, free);
        for (int i = 0; i < accepted; i++) {
            int slot = DATA + (((int) write + i) & (capacity - 1)) * FRAME_BYTES;
            memory.putShort(slot, samples[i * CHANNELS]);
            memory.putShort(slot + 2, samples[i * CHANNELS + 1]);
        }
        if (accepted < frames) LONGS.setRelease(memory, DROPPED, droppedFrames() + frames - accepted);
        if (accepted != 0) publish(write + accepted, monotonicNs);
        return accepted;
    }
}
