// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.nio.ByteBuffer

object NativeVstEdit {
    init { NativeSession.ensureLoaded() }

    external fun nativeOpen(library: String, body: String, sampleRate: Double, channels: Int): ByteArray
    external fun nativeList(handle: Long): ByteArray
    external fun nativeSet(handle: Long, id: Int, value: Double): ByteArray
    external fun nativeRead(handle: Long): ByteArray
    external fun nativeClose(handle: Long): ByteArray
    external fun nativePanelOpen(handle: Long, scale: Double): ByteArray
    /** [picture] is direct and holds the canvas, rows tightly packed; the reply carries no pixels. */
    external fun nativePanelExchange(handle: Long, request: ByteArray, picture: ByteBuffer): ByteArray
    external fun nativePanelClose(handle: Long): ByteArray
    external fun nativePanelIsOpen(handle: Long): Boolean
    external fun nativeSweep(): Int
    external fun nativeSelfTest(library: String): String
}
