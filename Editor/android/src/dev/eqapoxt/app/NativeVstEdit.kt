// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

object NativeVstEdit {
    init { NativeSession.ensureLoaded() }

    external fun nativeOpen(library: String, body: String, sampleRate: Double, channels: Int): ByteArray
    external fun nativeList(handle: Long): ByteArray
    external fun nativeSet(handle: Long, id: Int, value: Double): ByteArray
    external fun nativeRead(handle: Long): ByteArray
    external fun nativeClose(handle: Long): ByteArray
    external fun nativeSweep(): Int
    external fun nativeSelfTest(library: String): String
}
