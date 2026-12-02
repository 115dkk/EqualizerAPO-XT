package dev.eqapoxt.spike

import android.os.Binder
import android.os.Bundle
import android.os.IBinder
import android.os.IInterface
import android.os.Parcel
import android.os.Parcelable
import android.os.SharedMemory

/** Hand-written equivalent of protocol/ICaptureHelper.aidl. Control IPC only, never PCM. */
abstract class CaptureBinder : Binder(), IInterface {
    init { attachInterface(this, DESCRIPTOR) }
    override fun asBinder(): IBinder = this
    abstract fun start(mode: Int, appUid: Int, client: IBinder): SharedMemory?
    abstract fun stop()
    abstract fun setEffect(enabled: Boolean)
    abstract fun status(): Bundle
    abstract fun playClick(): Long
    abstract fun destroy()

    override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
        if (code == INTERFACE_TRANSACTION) {
            reply?.writeString(DESCRIPTOR)
            return true
        }
        if (code !in 1..5 && code != DESTROY) return super.onTransact(code, data, reply, flags)
        data.enforceInterface(DESCRIPTOR)
        if (code == DESTROY) {
            data.enforceNoDataAvail()
            destroy()
            reply?.writeNoException()
            return true
        }
        val result = requireNotNull(reply)
        when (code) {
            1 -> {
                val mode = data.readInt()
                val uid = data.readInt()
                val token = requireNotNull(data.readStrongBinder())
                data.enforceNoDataAvail()
                val memory = start(mode, uid, token)
                result.writeNoException()
                // SharedMemory stays owned by the helper until stop; do not transfer ownership.
                result.writeTypedObject(memory, 0)
            }
            2 -> { data.enforceNoDataAvail(); stop(); result.writeNoException() }
            3 -> {
                val enabled = data.readBoolean()
                data.enforceNoDataAvail()
                setEffect(enabled)
                result.writeNoException()
            }
            4 -> {
                data.enforceNoDataAvail()
                val snapshot = status()
                result.writeNoException()
                result.writeTypedObject(snapshot, Parcelable.PARCELABLE_WRITE_RETURN_VALUE)
            }
            5 -> {
                data.enforceNoDataAvail()
                val time = playClick()
                result.writeNoException()
                result.writeLong(time)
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
                check(binder.transact(code, data, reply, 0)) { "Unknown helper transaction $code" }
                reply.readException()
                return read(reply)
            } finally {
                reply.recycle()
                data.recycle()
            }
        }
        fun start(mode: Int, uid: Int, client: IBinder): SharedMemory? = call(1, {
            it.writeInt(mode); it.writeInt(uid); it.writeStrongBinder(client)
        }) { it.readTypedObject(SharedMemory.CREATOR) }
        fun stop() = call(2) { Unit }
        fun setEffect(enabled: Boolean) = call(3, { it.writeBoolean(enabled) }) { Unit }
        fun status(): Bundle = call(4) { requireNotNull(it.readTypedObject(Bundle.CREATOR)) }
        fun playClick(): Long = call(5) { it.readLong() }
    }

    companion object {
        const val DESCRIPTOR = "dev.eqapoxt.spike.ICaptureHelper"
        const val DESTROY = IBinder.FIRST_CALL_TRANSACTION + 16777114
    }
}
