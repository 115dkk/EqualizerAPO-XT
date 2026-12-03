// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.os.Binder
import android.os.Bundle
import android.os.IBinder
import android.os.IInterface
import android.os.Parcel

/** Hand-written AIDL-style Binder; the SDK aidl host binary is x86_64.
 * Wire methods: Bundle start(int appUid, IBinder client)=0; void stop()=1;
 * Bundle status()=2; void destroy()=16777114. FIRST_CALL_TRANSACTION is added.
 * The start Bundle contains SharedMemory 'ring' and int 'capturePeriodFrames'.
 */
abstract class CaptureBinder : Binder(), IInterface {
    init { attachInterface(this, DESCRIPTOR) }
    override fun asBinder(): IBinder = this
    abstract fun start(appUid: Int, client: IBinder): Bundle
    abstract fun stop()
    abstract fun status(): Bundle
    abstract fun destroy()

    override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
        if (code == INTERFACE_TRANSACTION) { reply?.writeString(DESCRIPTOR); return true }
        if (code !in 1..3 && code != DESTROY) return super.onTransact(code, data, reply, flags)
        data.enforceInterface(DESCRIPTOR)
        if (code == DESTROY) {
            data.enforceNoDataAvail()
            destroy() // Shizuku sends this as FLAG_ONEWAY.
            return true
        }
        val result = requireNotNull(reply)
        when (code) {
            1 -> {
                val uid = data.readInt()
                val client = requireNotNull(data.readStrongBinder())
                data.enforceNoDataAvail()
                val bundle = start(uid, client)
                result.writeNoException()
                result.writeTypedObject(bundle, 0) // Keep the helper's SharedMemory descriptor open.
            }
            2 -> { data.enforceNoDataAvail(); stop(); result.writeNoException() }
            3 -> {
                data.enforceNoDataAvail()
                val bundle = status()
                result.writeNoException()
                result.writeTypedObject(bundle, 0)
            }
        }
        return true
    }

    class Remote(val binder: IBinder) {
        private fun <T> call(code: Int, write: (Parcel) -> Unit = {}, read: (Parcel) -> T): T {
            val data = Parcel.obtain()
            val reply = Parcel.obtain()
            try {
                data.writeInterfaceToken(DESCRIPTOR)
                write(data)
                check(binder.transact(code, data, reply, 0)) { "Unknown capture transaction $code" }
                reply.readException()
                return read(reply)
            } finally { reply.recycle(); data.recycle() }
        }
        fun start(uid: Int, client: IBinder): Bundle = call(1, { it.writeInt(uid); it.writeStrongBinder(client) }) {
            requireNotNull(it.readTypedObject(Bundle.CREATOR)).apply { classLoader = CaptureBinder::class.java.classLoader }
        }
        fun stop() = call(2) { Unit }
        fun status(): Bundle = call(3) { requireNotNull(it.readTypedObject(Bundle.CREATOR)) }
    }

    companion object {
        const val DESCRIPTOR = "dev.eqapoxt.app.ICaptureHelper"
        const val DESTROY = IBinder.FIRST_CALL_TRANSACTION + 16777114
    }
}
