package dev.eqapoxt.spike

import android.annotation.SuppressLint
import android.app.Application
import android.app.Instrumentation
import android.content.AttributionSource
import android.content.Context
import android.content.ContextWrapper
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.os.Build
import android.os.Looper
import android.os.Process

/** Reflection is confined to the shell UserService, never used to bypass app permissions.
 * Signatures checked against AOSP android16-release AudioPolicy/AudioMix/AudioMixingRule.
 */
@SuppressLint("PrivateApi", "DiscouragedPrivateApi")
class ShellAudioPolicy {
    val context: Context = shellContext()
    private val manager = requireNotNull(context.getSystemService(AudioManager::class.java))
    private val policyClass = Class.forName("android.media.audiopolicy.AudioPolicy")
    private var policy: Any? = null
    var registration = "Not registered"
        private set

    fun register(excludedUid: Int): AudioRecord {
        check(Process.myUid() == 2000) { "Rootless test requires shell UID 2000; actual UID ${Process.myUid()}" }
        val ruleClass = Class.forName("android.media.audiopolicy.AudioMixingRule")
        val ruleBuilderClass = Class.forName("android.media.audiopolicy.AudioMixingRule\$Builder")
        val mixClass = Class.forName("android.media.audiopolicy.AudioMix")
        val mixBuilderClass = Class.forName("android.media.audiopolicy.AudioMix\$Builder")
        val policyBuilderClass = Class.forName("android.media.audiopolicy.AudioPolicy\$Builder")
        val intType = Int::class.javaPrimitiveType!!
        val ruleBuilder = ruleBuilderClass.getConstructor().newInstance()
        ruleBuilderClass.getMethod("setTargetMixRole", intType).invoke(ruleBuilder, 0) // MIX_TYPE_PLAYERS
        val add = ruleBuilderClass.getMethod("addMixRule", intType, Any::class.java)
        for (usage in intArrayOf(AudioAttributes.USAGE_MEDIA, AudioAttributes.USAGE_GAME, AudioAttributes.USAGE_UNKNOWN)) {
            add.invoke(ruleBuilder, 1, AudioAttributes.Builder().setUsage(usage).build()) // RULE_MATCH_ATTRIBUTE_USAGE
        }
        ruleBuilderClass.getMethod("excludeMixRule", intType, Any::class.java)
            .invoke(ruleBuilder, 4, excludedUid) // RULE_MATCH_UID, exclusion bit added by framework
        val rule = ruleBuilderClass.getMethod("build").invoke(ruleBuilder)
        val mixBuilder = mixBuilderClass.getConstructor(ruleClass).newInstance(rule)
        mixBuilderClass.getMethod("setFormat", AudioFormat::class.java).invoke(mixBuilder, PcmAudio.format())
        mixBuilderClass.getMethod("setRouteFlags", intType).invoke(mixBuilder, 2) // LOOP_BACK only; never RENDER
        val mix = mixBuilderClass.getMethod("build").invoke(mixBuilder)
        val builder = policyBuilderClass.getConstructor(Context::class.java).newInstance(context)
        policyBuilderClass.getMethod("addMix", mixClass).invoke(builder, mix)
        val candidate = policyBuilderClass.getMethod("build").invoke(builder)
        // Retain even across a failed registration: cleanup must attempt to unregister it.
        policy = candidate
        val result = AudioManager::class.java.getMethod("registerAudioPolicy", policyClass)
            .invoke(manager, candidate) as Int
        registration = "registerAudioPolicy=$result; LOOP_BACK only; excluded UID=$excludedUid"
        check(result == 0) { registration } // AudioManager.SUCCESS (hidden from SDK stubs)
        return requireNotNull(policyClass.getMethod("createAudioRecordSink", mixClass)
            .invoke(candidate, mix) as AudioRecord?) { "createAudioRecordSink returned null" }
    }

    fun close() {
        val current = policy ?: return
        // Keep the reference when unregister throws so the caller can retry or kill the helper.
        AudioManager::class.java.getMethod("unregisterAudioPolicy", policyClass).invoke(manager, current)
        policy = null
    }

    companion object {
        private const val SHELL = "com.android.shell"
        private fun shellContext(): Context {
            if (Looper.getMainLooper() == null) Looper.prepareMainLooper()
            val type = Class.forName("android.app.ActivityThread")
            val thread = type.getMethod("currentActivityThread").invoke(null)
                ?: type.getMethod("systemMain").invoke(null)
            val system = type.getMethod("getSystemContext").invoke(thread) as Context
            val base = system.createPackageContext(SHELL, 0)
            val shell = object : ContextWrapper(base) {
                override fun getPackageName(): String = SHELL
                override fun getOpPackageName(): String = SHELL
                override fun getApplicationContext(): Context = this
                override fun createAttributionContext(attributionTag: String?): Context = this
                override fun getAttributionSource(): AttributionSource = AttributionSource.Builder(Process.myUid())
                    .setPackageName(SHELL).apply {
                        if (Build.VERSION.SDK_INT >= 34) setPid(Process.myPid())
                        if (Build.VERSION.SDK_INT >= 35) setDeviceId(0)
                    }.build()
                override fun getDeviceId(): Int = 0
            }
            // AudioRecord's legacy constructor consults ActivityThread.currentApplication().
            // Populate both identities, as scrcpy does, not just the policy Builder's context.
            val dataType = Class.forName("android.app.ActivityThread\$AppBindData")
            val data = dataType.getDeclaredConstructor().apply { isAccessible = true }.newInstance()
            dataType.getDeclaredField("appInfo").apply { isAccessible = true }.set(data, base.applicationInfo)
            type.getDeclaredField("mBoundApplication").apply { isAccessible = true }.set(thread, data)
            val application = Instrumentation.newApplication(Application::class.java, shell)
            type.getDeclaredField("mInitialApplication").apply { isAccessible = true }.set(thread, application)
            return shell
        }
    }
}
