// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject

/** Redirects are followed explicitly so an asset can never downgrade from HTTPS to HTTP. */
internal class UpdateHttp(private val versionName: String) : UpdateFeed.Source {
    private val releasesUrl = "https://api.github.com/repos/115dkk/EqualizerAPO-XT/releases"

    override fun releases(page: Int): List<UpdateFeed.Release> = parse {
        val array = JSONArray(json("$releasesUrl?per_page=30&page=$page"))
        (0 until array.length()).map { release(array.getJSONObject(it)) }
    }

    override fun latest(): UpdateFeed.Release? = try {
        parse { release(JSONObject(json("$releasesUrl/latest"))) }
    } catch (error: UpdateFailure) {
        if (error.reason == UpdateReason.NotFound) null else throw error
    }

    override fun manifest(asset: UpdateFeed.Asset): UpdateFeed.Manifest = parse {
        val value = JSONObject(json(asset.url))
        val apk = value.getJSONObject("apk")
        UpdateFeed.Manifest(number(value, "schema"), string(value, "channel"), number(value, "versionCode"),
            string(value, "versionName"), number(value, "minSdk"), string(apk, "name"),
            number(apk, "size"), string(apk, "sha256"))
    }

    private fun release(value: JSONObject): UpdateFeed.Release {
        val assets = value.getJSONArray("assets")
        return UpdateFeed.Release(string(value, "tag_name"), boolean(value, "prerelease"), boolean(value, "draft"),
            (0 until assets.length()).map {
                val asset = assets.getJSONObject(it)
                UpdateFeed.Asset(string(asset, "name"), string(asset, "browser_download_url"), number(asset, "size"))
            })
    }

    private fun string(value: JSONObject, key: String): String = value.get(key) as? String ?: UpdateFeed.badManifest()
    private fun boolean(value: JSONObject, key: String): Boolean = value.get(key) as? Boolean ?: UpdateFeed.badManifest()
    private fun number(value: JSONObject, key: String): Long = when (val number = value.get(key)) {
        is Int -> number.toLong()
        is Long -> number
        else -> UpdateFeed.badManifest()
    }
    private fun <T> parse(block: () -> T): T = try { block() }
        catch (_: JSONException) { UpdateFeed.badManifest() }

    private fun json(url: String): String = stream(url, null) { UpdateFiles.readJson(it) }

    fun <T> stream(url: String, cancellation: UpdateCancellation?, block: (InputStream) -> T): T {
        var target = url
        for (redirect in 0..5) {
            cancellation?.check()
            if (!UpdateFeed.https(target)) UpdateFeed.badManifest()
            val connection = URL(target).openConnection() as HttpURLConnection
            try {
                cancellation?.connection = connection
                cancellation?.check()
                connection.connectTimeout = 15_000
                connection.readTimeout = 30_000
                connection.instanceFollowRedirects = false
                connection.setRequestProperty("Accept", "application/vnd.github+json")
                connection.setRequestProperty("User-Agent", "EqualizerAPO-XT-Android/$versionName")
                val status = connection.responseCode
                if (status in setOf(301, 302, 303, 307, 308)) {
                    val location = connection.getHeaderField("Location") ?: throw UpdateFailure(UpdateReason.Network)
                    target = URL(URL(target), location).toString()
                    continue
                }
                if (status != 200) throw UpdateFailure(UpdateFeed.httpFailure(status,
                    connection.getHeaderField("x-ratelimit-remaining")))
                return connection.inputStream.use(block)
            } catch (error: IOException) {
                cancellation?.check()
                if (error is UpdateFailure) throw error
                throw UpdateFailure(UpdateReason.Network)
            } finally {
                cancellation?.connection = null
                connection.disconnect()
            }
        }
        throw UpdateFailure(UpdateReason.Network)
    }
}
