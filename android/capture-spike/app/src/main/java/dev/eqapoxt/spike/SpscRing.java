package dev.eqapoxt.spike;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** One writer per index. Both processes map the same page-aligned SharedMemory region.
 * Release publishes PCM before the index; acquire prevents reading unreleased PCM.
 * No locks, boxing, varargs arrays, or allocation in offer/poll (signature-polymorphic calls).
 */
public final class SpscRing {
    public static final int CAPACITY = 4096;
    public static final int HEADER = 192;
    public static final int BYTES = HEADER + CAPACITY * 4;
    private static final int WRITE = 0, READ = 64, UNDER = 128, OVER = 132, DROPPED = 136;
    private static final VarHandle INTS = MethodHandles.byteBufferViewVarHandle(
            int[].class, ByteOrder.nativeOrder());
    private final ByteBuffer memory;

    public SpscRing(ByteBuffer memory) {
        if (memory.capacity() != BYTES) throw new IllegalArgumentException("Ring size mismatch");
        this.memory = memory.order(ByteOrder.nativeOrder());
    }

    public static int used(int written, int read) {
        // Java int subtraction deliberately wraps, including after ~12 hours at 48 kHz.
        int count = written - read;
        if (count < 0 || count > CAPACITY) throw new IllegalStateException("Corrupt ring indices");
        return count;
    }

    public int offer(short[] samples, int frames) {
        if (frames < 0 || frames * 2 > samples.length || frames > CAPACITY)
            throw new IllegalArgumentException("Invalid frame count");
        int written = (int) INTS.getAcquire(memory, WRITE);
        int read = (int) INTS.getAcquire(memory, READ);
        int count = Math.min(frames, CAPACITY - used(written, read));
        for (int f = 0; f < count; f++) {
            int pos = HEADER + ((written + f) & (CAPACITY - 1)) * 4;
            memory.putShort(pos, samples[f * 2]);
            memory.putShort(pos + 2, samples[f * 2 + 1]);
        }
        INTS.setRelease(memory, WRITE, written + count);
        if (count < frames) {
            INTS.setRelease(memory, OVER, (int) INTS.getAcquire(memory, OVER) + 1);
            INTS.setRelease(memory, DROPPED, (int) INTS.getAcquire(memory, DROPPED) + frames - count);
        }
        return count;
    }

    public int poll(short[] samples, int frames) {
        if (frames < 0 || frames * 2 > samples.length || frames > CAPACITY)
            throw new IllegalArgumentException("Invalid frame count");
        int read = (int) INTS.getAcquire(memory, READ);
        int written = (int) INTS.getAcquire(memory, WRITE);
        int count = Math.min(frames, used(written, read));
        for (int f = 0; f < count; f++) {
            int pos = HEADER + ((read + f) & (CAPACITY - 1)) * 4;
            samples[f * 2] = memory.getShort(pos);
            samples[f * 2 + 1] = memory.getShort(pos + 2);
        }
        INTS.setRelease(memory, READ, read + count);
        if (count < frames) INTS.setRelease(memory, UNDER, (int) INTS.getAcquire(memory, UNDER) + 1);
        return count;
    }

    public long underruns() { return Integer.toUnsignedLong((int) INTS.getAcquire(memory, UNDER)); }
    public long overruns() { return Integer.toUnsignedLong((int) INTS.getAcquire(memory, OVER)); }
    public long droppedFrames() { return Integer.toUnsignedLong((int) INTS.getAcquire(memory, DROPPED)); }
}
