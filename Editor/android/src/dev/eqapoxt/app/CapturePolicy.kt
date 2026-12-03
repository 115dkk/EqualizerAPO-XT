// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.annotation.SuppressLint
import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord

/** Hidden signatures checked against android16-release; same pure reroute as the spike. */
@SuppressLint("PrivateApi", "DiscouragedPrivateApi")
internal class CapturePolicy {
    private val context = ShellIdentity.createContext()
    private val manager = requireNotNull(context.getSystemService(AudioManager::class.java))
    private val policyType = Class.forName("android.media.audiopolicy.AudioPolicy")
    private var policy: Any? = null
    var registration = "Not registered"
        private set

    fun register(appUid: Int): AudioRecord {
        val ruleType = Class.forName("android.media.audiopolicy.AudioMixingRule")
        val ruleBuilderType = Class.forName("android.media.audiopolicy.AudioMixingRule\$Builder")
        val mixType = Class.forName("android.media.audiopolicy.AudioMix")
        val mixBuilderType = Class.forName("android.media.audiopolicy.AudioMix\$Builder")
        val policyBuilderType = Class.forName("android.media.audiopolicy.AudioPolicy\$Builder")
        val integer = Int::class.javaPrimitiveType!!
        val rules = ruleBuilderType.getConstructor().newInstance()
        ruleBuilderType.getMethod("setTargetMixRole", integer).invoke(rules, 0) // MIX_TYPE_PLAYERS
        val add = ruleBuilderType.getMethod("addMixRule", integer, Any::class.java)
        for (usage in intArrayOf(AudioAttributes.USAGE_MEDIA, AudioAttributes.USAGE_GAME, AudioAttributes.USAGE_UNKNOWN)) {
            add.invoke(rules, 1, AudioAttributes.Builder().setUsage(usage).build())
        }
        ruleBuilderType.getMethod("excludeMixRule", integer, Any::class.java).invoke(rules, 4, appUid)
        val rule = ruleBuilderType.getMethod("build").invoke(rules)
        val mixBuilder = mixBuilderType.getConstructor(ruleType).newInstance(rule)
        val format = AudioFormat.Builder().setSampleRate(CaptureRing.RATE)
            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build()
        mixBuilderType.getMethod("setFormat", AudioFormat::class.java).invoke(mixBuilder, format)
        mixBuilderType.getMethod("setRouteFlags", integer).invoke(mixBuilder, 2) // LOOP_BACK, no RENDER
        val mix = mixBuilderType.getMethod("build").invoke(mixBuilder)
        val builder = policyBuilderType.getConstructor(Context::class.java).newInstance(context)
        policyBuilderType.getMethod("addMix", mixType).invoke(builder, mix)
        val candidate = policyBuilderType.getMethod("build").invoke(builder)
        policy = candidate // cleanup attempts unregister even if registration throws
        val result = AudioManager::class.java.getMethod("registerAudioPolicy", policyType).invoke(manager, candidate) as Int
        registration = "registerAudioPolicy=$result; excluded UID=$appUid"
        check(result == 0) { registration }
        return requireNotNull(policyType.getMethod("createAudioRecordSink", mixType).invoke(candidate, mix) as AudioRecord?)
    }

    fun close() {
        val current = policy ?: return
        AudioManager::class.java.getMethod("unregisterAudioPolicy", policyType).invoke(manager, current)
        policy = null
    }
}
