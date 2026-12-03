// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app;

import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;

/** Run write -> native CaptureRingConsumer -> verify against the SAME mapped file. */
public final class CaptureRingFixture {
    public static void main(String[] args) throws Exception {
        if (args.length != 2) throw new IllegalArgumentException("write|verify <file>");
        try (RandomAccessFile file = new RandomAccessFile(args[1], "rw")) {
            if (args[0].equals("write")) file.setLength(CaptureRing.bytes(8));
            ByteBuffer memory = file.getChannel().map(FileChannel.MapMode.READ_WRITE, 0, CaptureRing.bytes(8))
                    .order(ByteOrder.LITTLE_ENDIAN);
            if (args[0].equals("write")) {
                CaptureRing ring = new CaptureRing(memory, 8, 5);
                memory.putLong(CaptureRing.WRITE, 6);
                memory.putLong(CaptureRing.READ, 6); // Seed both counters before sharing.
                short[] samples = new short[24];
                for (int i = 0; i < 12; i++) {
                    samples[i * 2] = (short) (1000 + i * 17);
                    samples[i * 2 + 1] = (short) (-1000 - i * 11);
                }
                if (ring.writeSamples(samples, 12, 123456789) != 8 || ring.droppedFrames() != 4)
                    throw new AssertionError("Producer count mismatch");
                System.out.println("Java producer: header, wrapped stereo PCM, timestamp and drop counter written");
            } else if (args[0].equals("verify")) {
                if (memory.getLong(CaptureRing.READ) != 14 || memory.getLong(CaptureRing.WRITE) != 14)
                    throw new AssertionError("Native consumer did not publish readFrames");
                System.out.println("Java producer: native readFrames publication observed");
            } else throw new IllegalArgumentException("Unknown mode");
        }
    }
}
