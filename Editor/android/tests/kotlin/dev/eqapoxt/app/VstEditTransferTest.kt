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
}
