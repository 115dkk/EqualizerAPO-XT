// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.annotation.SuppressLint
import android.app.Application
import android.app.Instrumentation
import android.content.AttributionSource
import android.content.Context
import android.content.ContextWrapper
import android.os.Build
import android.os.Looper
import android.os.Process

/** Used only by the privileged UserService; tested in the capture spike on One UI 9.
 * AudioPolicy's context AND AudioRecord's ActivityThread application must be
 * privileged-backed (shell 2000 over adb, root 0 with a rooted server).
 */
@SuppressLint("PrivateApi", "DiscouragedPrivateApi")
internal object ShellIdentity {
    private const val PACKAGE = "com.android.shell"

    /** Identities the capture helper may run under: Shizuku over adb (shell) or root. */
    internal val PRIVILEGED_UIDS = setOf(2000, 0)

    @Suppress("DEPRECATION") // A shell UserService has no normal Android main-thread bootstrap.
    fun createContext(): Context {
        check(Process.myUid() in PRIVILEGED_UIDS) {
            "Expected shell UID 2000 or root UID 0, got ${Process.myUid()}"
        }
        if (Looper.getMainLooper() == null) Looper.prepareMainLooper()
        val type = Class.forName("android.app.ActivityThread")
        val thread = type.getMethod("currentActivityThread").invoke(null)
            ?: type.getMethod("systemMain").invoke(null)
        val system = type.getMethod("getSystemContext").invoke(thread) as Context
        val base = system.createPackageContext(PACKAGE, 0)
        val shell = object : ContextWrapper(base) {
            override fun getPackageName(): String = PACKAGE
            override fun getOpPackageName(): String = PACKAGE
            override fun getApplicationContext(): Context = this
            override fun createAttributionContext(attributionTag: String?): Context = this
            override fun getDeviceId(): Int = 0
            override fun getAttributionSource(): AttributionSource = AttributionSource.Builder(Process.myUid())
                .setPackageName(PACKAGE).apply {
                    if (Build.VERSION.SDK_INT >= 34) setPid(Process.myPid())
                    if (Build.VERSION.SDK_INT >= 35) setDeviceId(0)
                }.build()
        }
        val dataType = Class.forName("android.app.ActivityThread\$AppBindData")
        val data = dataType.getDeclaredConstructor().apply { isAccessible = true }.newInstance()
        dataType.getDeclaredField("appInfo").apply { isAccessible = true }.set(data, base.applicationInfo)
        type.getDeclaredField("mBoundApplication").apply { isAccessible = true }.set(thread, data)
        type.getDeclaredField("mInitialApplication").apply { isAccessible = true }
            .set(thread, Instrumentation.newApplication(Application::class.java, shell))
        return shell
    }
}
