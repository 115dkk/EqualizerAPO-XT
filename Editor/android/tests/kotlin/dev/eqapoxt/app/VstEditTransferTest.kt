// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class VstEditTransferTest {
    private val uuid = "123e4567-e89b-12d3-a456-426614174000"

    @Test fun acceptsOnlyUuidTransferNames() {
        assertTrue(VstEditTransfer.isRequestName("$uuid.txt"))
        assertTrue(VstEditTransfer.isReplyName("$uuid.bin"))
        assertTrue(VstEditTransfer.isRequestName("123E4567-E89B-12D3-A456-426614174000.txt"))
        assertFalse(VstEditTransfer.isRequestName("$uuid.bin"))
        assertFalse(VstEditTransfer.isReplyName("$uuid.txt"))
        for (name in listOf("../x.txt", "/$uuid.txt", "", "x".repeat(300), "$uuid.dat", "x.txt")) {
            assertFalse(VstEditTransfer.isRequestName(name))
            assertFalse(VstEditTransfer.isReplyName(name))
        }
    }

    @Test fun generatedNamesUseTheContractExtensions() {
        assertTrue(VstEditTransfer.isRequestName(VstEditTransfer.newRequestName()))
        assertTrue(VstEditTransfer.isReplyName(VstEditTransfer.newReplyName()))
    }

    @Test fun failureIsLittleEndianStatusFollowedByRawUtf16Le() {
        val reply = VstEditTransfer.failure(0x01020304, "실패 🎵")
        assertArrayEquals(byteArrayOf(4, 3, 2, 1), reply.copyOfRange(0, 4))
        assertEquals("실패 🎵", reply.copyOfRange(4, reply.size).toString(Charsets.UTF_16LE))
    }

    @Test fun statusIsLittleEndianAndTruncatedRepliesHaveNoStatus() {
        assertEquals(0x78563412, VstEditTransfer.status(byteArrayOf(0x12, 0x34, 0x56, 0x78)))
        for (size in 0..3) assertNull(VstEditTransfer.status(ByteArray(size)))
    }

    @Test fun statusConstantsMatchEditWire() {
        assertEquals(listOf(0, 1, 2, 3, 4), listOf(
            VstEditTransfer.ok, VstEditTransfer.badRequest, VstEditTransfer.notOpen,
            VstEditTransfer.pluginFailed, VstEditTransfer.unsupported,
        ))
    }

    @Test fun transferThresholdIsTwoHundredFiftySixKibibytes() {
        assertEquals(256 * 1024, VstEditTransfer.threshold)
    }

    @Test fun panelPictureHoldsTheRuntimeDesktop() {
        // A whole number of 4 KiB and of 16 KiB pages, so the kernel does not round it up.
        assertEquals(16_384_000, VstEditTransfer.panelPictureBytes)
        assertEquals(0, VstEditTransfer.panelPictureBytes % 16_384)
    }

    @Test fun panelScaleIsLimitedToTheWireRange() {
        for (scale in listOf(0.5, 1.0, 4.0)) assertTrue(VstEditTransfer.isPanelScale(scale))
        for (scale in listOf(0.49, 4.01, 0.0, -1.0, Double.NaN, Double.POSITIVE_INFINITY))
            assertFalse(VstEditTransfer.isPanelScale(scale))
    }

    @Test fun eachPanelPictureIsUnmappedOnce() {
        val unmapped = mutableListOf<String>()
        val pictures = VstPanelPictures<String> { unmapped += it }
        pictures.put(1, "first")
        pictures.put(2, "second")
        assertEquals("first", pictures[1])
        assertNull(pictures[3])

        pictures.put(1, "reopened")
        assertEquals(listOf("first"), unmapped)
        assertEquals("reopened", pictures[1])

        pictures.release(1)
        pictures.release(1)
        assertEquals(listOf("first", "reopened"), unmapped)
        assertNull(pictures[1])
    }

    @Test fun picturesOfEndedPanelsAreUnmapped() {
        val unmapped = mutableListOf<String>()
        val pictures = VstPanelPictures<String> { unmapped += it }
        for (handle in 1L..3L) pictures.put(handle, "picture $handle")
        pictures.retain { it == 2L }
        assertEquals(setOf("picture 1", "picture 3"), unmapped.toSet())
        assertEquals("picture 2", pictures[2])
        pictures.retain { it == 2L }
        assertEquals(2, unmapped.size)
    }
}
