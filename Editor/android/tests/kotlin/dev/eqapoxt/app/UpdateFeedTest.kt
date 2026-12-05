// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class UpdateFeedTest {
    private val hash = "a".repeat(64)
    private fun manifest(code: Long = 20, channel: String = "beta") =
        UpdateFeed.Manifest(1, channel, code, "2.97.0-beta.2", 33, "app.apk", 100, hash)
    private fun release(tag: String = "android-v2", beta: Boolean = true, draft: Boolean = false,
                        withManifest: Boolean = true): UpdateFeed.Release = UpdateFeed.Release(tag, beta, draft,
        listOf(UpdateFeed.Asset("app.apk", "https://example.org/$tag/app.apk", 100)) +
            if (withManifest) listOf(UpdateFeed.Asset(UpdateFeed.MANIFEST, "https://example.org/$tag/manifest", 200)) else emptyList())
    private class Source : UpdateFeed.Source {
        val pages = mutableMapOf<Int, List<UpdateFeed.Release>>()
        val visited = mutableListOf<Int>()
        var stable: UpdateFeed.Release? = null
        var latestCalls = 0
        val manifests = mutableMapOf<String, UpdateFeed.Manifest>()
        val fetched = mutableListOf<String>()
        override fun releases(page: Int): List<UpdateFeed.Release> {
            visited.add(page)
            return pages[page].orEmpty()
        }
        override fun latest(): UpdateFeed.Release? { latestCalls++; return stable }
        override fun manifest(asset: UpdateFeed.Asset): UpdateFeed.Manifest {
            fetched.add(asset.url)
            return manifests.getValue(asset.url)
        }
        fun add(release: UpdateFeed.Release, manifest: UpdateFeed.Manifest) {
            manifests[release.assets.single { it.name == UpdateFeed.MANIFEST }.url] = manifest
        }
    }
    private fun failure(reason: UpdateReason, block: () -> Unit) {
        try { block(); fail("Expected ${reason.id}") }
        catch (error: UpdateFailure) { assertEquals(reason, error.reason) }
    }

    @Test fun betaSkipsWindowsDraftsOtherPrereleasesAndMissingManifests() {
        val source = Source()
        source.pages[1] = listOf(release("v2", false), release(draft = true), release("preview"), release(withManifest = false))
        val beta = release()
        source.pages[2] = listOf(beta)
        source.add(beta, manifest())
        assertEquals(20L, UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.versionCode)
        assertEquals(listOf(1, 2), source.visited)
        assertEquals(1, source.latestCalls)
    }

    @Test fun stopsAtFirstMatchingBetaRatherThanHighestCodeInList() {
        val source = Source()
        val first = release("android-v1")
        val later = release("android-v2")
        source.pages[1] = listOf(first, later)
        source.add(first, manifest(20))
        source.add(later, manifest(30))
        assertEquals(20L, UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.versionCode)
        assertEquals(listOf(1), source.visited)
        assertEquals(1, source.fetched.size)
    }

    @Test fun onlyThreePagesAreReadWhenNoBetaExists() {
        val source = Source()
        source.pages[4] = listOf(release())
        failure(UpdateReason.NotFound) { UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33) }
        assertEquals(listOf(1, 2, 3), source.visited)
        assertEquals(1, source.latestCalls)
    }

    @Test fun newerStableGraduatesABetaPhone() {
        val source = Source()
        val beta = release()
        val stable = release("v3", false)
        source.pages[1] = listOf(beta)
        source.stable = stable
        source.add(beta, manifest(20))
        source.add(stable, manifest(30, "stable"))
        val offer = UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!
        assertEquals(30L, offer.versionCode)
        assertEquals("stable", offer.channel)
    }

    @Test fun newerBetaWinsOverStable() {
        val source = Source()
        val beta = release()
        val stable = release("v3", false)
        source.pages[1] = listOf(beta)
        source.stable = stable
        source.add(beta, manifest(30))
        source.add(stable, manifest(20, "stable"))
        assertEquals("beta", UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.channel)
    }

    @Test fun stableChannelNeverListsPrereleases() {
        val source = Source()
        val stable = release("v3", false)
        source.stable = stable
        source.add(stable, manifest(20, "stable"))
        assertEquals("stable", UpdateFeed.check(source, UpdateFeed.Channel.Stable, 10, 33)!!.channel)
        assertTrue(source.visited.isEmpty())
    }

    @Test fun stableCanBeOfferedEvenWhenNoBetaIsPublished() {
        val source = Source()
        val stable = release("v3", false)
        source.stable = stable
        source.add(stable, manifest(20, "stable"))
        assertEquals("stable", UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.channel)
    }

    @Test fun stableWithoutAnAndroidManifestDoesNotHideBeta() {
        val source = Source()
        val beta = release()
        source.pages[1] = listOf(beta)
        source.add(beta, manifest())
        source.stable = release("v3", false, withManifest = false)
        assertEquals("beta", UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.channel)
    }

    @Test fun sameOrOlderVersionIsUpToDate() {
        for (code in listOf(10L, 9L)) {
            val source = Source()
            val beta = release()
            source.pages[1] = listOf(beta)
            source.add(beta, manifest(code))
            assertNull(UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33))
        }
    }

    @Test fun stableWinsATie() {
        val source = Source()
        val beta = release()
        val stable = release("v3", false)
        source.pages[1] = listOf(beta)
        source.stable = stable
        source.add(beta, manifest())
        source.add(stable, manifest(channel = "stable"))
        assertEquals("stable", UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33)!!.channel)
    }

    @Test fun mismatchedReleaseAndManifestChannelsAreRejected() {
        val source = Source()
        val stable = release("v3", false)
        source.stable = stable
        source.add(stable, manifest())
        failure(UpdateReason.BadManifest) { UpdateFeed.check(source, UpdateFeed.Channel.Stable, 10, 33) }
    }

    @Test fun invalidManifestFieldsAreRejected() {
        val good = manifest()
        val invalid = listOf(good.copy(schema = 2), good.copy(channel = "nightly"), good.copy(versionCode = 0),
            good.copy(versionCode = -1), good.copy(versionName = ""), good.copy(versionName = " "),
            good.copy(minSdk = 34), good.copy(minSdk = 0), good.copy(apkName = ""), good.copy(apkName = "other.apk"),
            good.copy(size = 101), good.copy(size = 0), good.copy(sha256 = hash.uppercase()),
            good.copy(sha256 = "a".repeat(63)), good.copy(sha256 = "g".repeat(64)))
        for (value in invalid) failure(UpdateReason.BadManifest) { UpdateFeed.validate(value, release().assets, 33) }
    }

    @Test fun assetUrlAndSizeComeFromTheSameRelease() {
        val release = release()
        val offer = UpdateFeed.validate(manifest(), release.assets, 33)
        assertEquals(release.assets[0].url, offer.url)
        assertEquals(release.assets[0].size, offer.size)
        failure(UpdateReason.BadManifest) { UpdateFeed.validate(manifest(), emptyList(), 33) }
        failure(UpdateReason.BadManifest) { UpdateFeed.validate(manifest(), release.assets + release.assets[0], 33) }
    }

    @Test fun httpAssetsAndMalformedUrlsAreRejected() {
        for (url in listOf("http://example.org/app.apk", "file:///app.apk", "https:///app.apk", "https://user@example.org/app.apk")) {
            assertFalse(UpdateFeed.https(url))
            failure(UpdateReason.BadManifest) {
                UpdateFeed.validate(manifest(), listOf(UpdateFeed.Asset("app.apk", url, 100)), 33)
            }
        }
        assertTrue(UpdateFeed.https("https://example.org/app.apk?token=abc"))
    }

    @Test fun invalidManifestDownloadUrlIsRejectedBeforeFetching() {
        val source = Source()
        source.pages[1] = listOf(release().copy(assets = listOf(UpdateFeed.Asset(UpdateFeed.MANIFEST, "http://example.org/m", 200))))
        failure(UpdateReason.BadManifest) { UpdateFeed.check(source, UpdateFeed.Channel.Beta, 10, 33) }
        assertTrue(source.fetched.isEmpty())
    }

    @Test fun releaseDigestMustMatchExactlyAndMayBeOneOfSeveralSigners() {
        assertTrue(UpdateFeed.hasReleaseSignature(listOf(UpdateFeed.RELEASE_DIGEST)))
        assertTrue(UpdateFeed.hasReleaseSignature(listOf(hash, UpdateFeed.RELEASE_DIGEST)))
        assertFalse(UpdateFeed.hasReleaseSignature(emptyList()))
        assertFalse(UpdateFeed.hasReleaseSignature(listOf(hash)))
        assertFalse(UpdateFeed.hasReleaseSignature(listOf(UpdateFeed.RELEASE_DIGEST.uppercase())))
        assertEquals("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", UpdateFeed.sha256("abc".toByteArray()))
    }

    @Test fun rateLimitNeedsTheExhaustedQuotaHeader() {
        for (status in listOf(403, 429)) {
            assertEquals(UpdateReason.RateLimited, UpdateFeed.httpFailure(status, "0"))
            assertEquals(UpdateReason.Network, UpdateFeed.httpFailure(status, null))
            assertEquals(UpdateReason.Network, UpdateFeed.httpFailure(status, "1"))
        }
        assertEquals(UpdateReason.NotFound, UpdateFeed.httpFailure(404, null))
        assertEquals(UpdateReason.Network, UpdateFeed.httpFailure(500, "0"))
    }
}
