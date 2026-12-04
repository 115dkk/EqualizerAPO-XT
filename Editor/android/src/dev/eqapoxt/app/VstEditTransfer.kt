// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.util.UUID

/** Values shared by both app processes. This object deliberately has no Android types. */
internal object VstEditTransfer {
    const val threshold = 256 * 1024
    const val ok = 0
    const val badRequest = 1
    const val notOpen = 2
    const val pluginFailed = 3
    const val unsupported = 4

    private val requestName = Regex(
        "[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.txt",
    )
    private val replyName = Regex(
        "[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.bin",
    )

    fun newRequestName(): String = "${UUID.randomUUID()}.txt"
    fun newReplyName(): String = "${UUID.randomUUID()}.bin"
    fun isRequestName(name: String): Boolean = requestName.matches(name)
    fun isReplyName(name: String): Boolean = replyName.matches(name)

    fun failure(status: Int, message: String): ByteArray {
        val text = message.toByteArray(Charsets.UTF_16LE)
        return ByteArray(4 + text.size).also { result ->
            for (index in 0 until 4) result[index] = (status ushr (index * 8)).toByte()
            text.copyInto(result, 4)
        }
    }

    /** A truncated reply has no status. */
    fun status(reply: ByteArray): Int? {
        if (reply.size < 4) return null
        var result = 0
        for (index in 0 until 4) result = result or ((reply[index].toInt() and 255) shl (index * 8))
        return result
    }
}
