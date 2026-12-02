package dev.eqapoxt.spike;

import android.os.Bundle;
import android.os.IBinder;
import android.os.SharedMemory;

// Wire contract for CaptureBinder.kt; intentionally not fed to the host AIDL compiler.
// Explicit IDs are AIDL offsets from IBinder.FIRST_CALL_TRANSACTION.
interface ICaptureHelper {
    @nullable SharedMemory start(int mode, int appUid, IBinder client) = 0;
    void stop() = 1;
    void setEffect(boolean enabled) = 2;
    Bundle status() = 3;
    long playClick() = 4;
    void destroy() = 16777114;
}
