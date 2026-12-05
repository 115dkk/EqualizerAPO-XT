// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.IOException
import java.net.URI
import java.security.MessageDigest

internal enum class UpdateReason(val id: String) {
    Network("network"), RateLimited("rateLimited"), NotFound("notFound"),
    BadManifest("badManifest"), Storage("storage"), Damaged("damaged"),
    InstallFailed("installFailed"), Incompatible("incompatible")
}

internal class UpdateFailure(val reason: UpdateReason) : IOException(reason.id)

internal data class UpdateOffer(
    val versionCode: Long, val versionName: String, val channel: String,
    val size: Long, val sha256: String, val url: String
)

/** The transport parses JSON; selection and validation never call Android's JSON stubs. */
internal object UpdateFeed {
    const val MANIFEST = "android-update.json"
    const val RELEASE_DIGEST = "9f90667665e37f1080726ab48c3c599e33ae61184298a57456b8834607d3c019"
    enum class Channel(val id: String) { Beta("beta"), Stable("stable") }
    data class Asset(val name: String, val url: String, val size: Long)
    data class Release(val tag: String, val prerelease: Boolean, val draft: Boolean, val assets: List<Asset>)
    data class Manifest(
        val schema: Long, val channel: String, val versionCode: Long, val versionName: String,
        val minSdk: Long, val apkName: String, val size: Long, val sha256: String
    )
    interface Source {
        fun releases(page: Int): List<Release>
        /** A 404 is absence, not a failed check. */
        fun latest(): Release?
        fun manifest(asset: Asset): Manifest
    }

    fun check(source: Source, channel: Channel, installed: Long, sdk: Int): UpdateOffer? {
        var beta: Release? = null
        if (channel == Channel.Beta) {
            for (page in 1..3) {
                beta = source.releases(page).firstOrNull {
                    it.prerelease && !it.draft && it.tag.startsWith("android-v") &&
                        it.assets.any { asset -> asset.name == MANIFEST }
                }
                if (beta != null) break
            }
        }
        val stable = source.latest()?.takeIf { !it.prerelease && !it.draft }
        val offers = listOfNotNull(beta, stable).mapNotNull { release ->
            val asset = release.assets.singleOrNull { it.name == MANIFEST }
                ?: if (release.assets.any { it.name == MANIFEST }) badManifest() else return@mapNotNull null
            if (!https(asset.url)) badManifest()
            val manifest = source.manifest(asset)
            // A stable-only phone must never accept a beta mislabeled as a stable release.
            if (manifest.channel != if (release.prerelease) "beta" else "stable") badManifest()
            validate(manifest, release.assets, sdk)
        }
        if (offers.isEmpty()) throw UpdateFailure(UpdateReason.NotFound)
        // Prefer stable on a tie, avoiding a beta label once that version has graduated.
        return offers.sortedWith(compareBy<UpdateOffer> { it.versionCode }.thenBy { it.channel == "stable" })
            .last().takeIf { it.versionCode > installed }
    }

    fun validate(manifest: Manifest, assets: List<Asset>, sdk: Int): UpdateOffer {
        val asset = assets.singleOrNull { it.name == manifest.apkName } ?: badManifest()
        if (manifest.schema != 1L || manifest.channel !in setOf("beta", "stable") ||
            manifest.versionCode <= 0 || manifest.versionName.isBlank() ||
            manifest.minSdk <= 0 || manifest.minSdk > sdk || manifest.apkName.isBlank() ||
            manifest.size <= 0 || manifest.size > Long.MAX_VALUE - UpdateFiles.RESERVE ||
            manifest.size != asset.size || !manifest.sha256.matches(Regex("[0-9a-f]{64}")) ||
            !https(asset.url)) badManifest()
        return UpdateOffer(manifest.versionCode, manifest.versionName, manifest.channel,
            asset.size, manifest.sha256, asset.url)
    }

    fun hasReleaseSignature(digests: Iterable<String>): Boolean = digests.any { it == RELEASE_DIGEST }
    fun sha256(bytes: ByteArray): String = hex(MessageDigest.getInstance("SHA-256").digest(bytes))
    fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it.toInt() and 255) }
    fun https(url: String): Boolean = try {
        val uri = URI(url)
        uri.scheme == "https" && !uri.host.isNullOrEmpty() && uri.rawUserInfo == null
    } catch (_: Exception) { false }
    fun httpFailure(status: Int, remaining: String?): UpdateReason = when {
        status in setOf(403, 429) && remaining?.trim() == "0" -> UpdateReason.RateLimited
        status == 404 -> UpdateReason.NotFound
        else -> UpdateReason.Network
    }
    fun badManifest(): Nothing = throw UpdateFailure(UpdateReason.BadManifest)
}
