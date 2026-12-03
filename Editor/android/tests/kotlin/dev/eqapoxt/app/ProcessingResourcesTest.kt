// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import java.io.File
import javax.xml.parsers.DocumentBuilderFactory
import org.junit.Assert.*
import org.junit.Test

class ProcessingResourcesTest {
    private fun component(tag: String, name: String): org.w3c.dom.Element {
        val root = File(System.getProperty("eqapoxt.resourceRoot") ?: "res")
        val factory = DocumentBuilderFactory.newInstance().apply {
            isNamespaceAware = true
            setFeature("http://apache.org/xml/features/disallow-doctype-decl", true)
        }
        val nodes = factory.newDocumentBuilder().parse(File(root.parentFile, "AndroidManifest.xml")).getElementsByTagName(tag)
        return (0 until nodes.length).map { nodes.item(it) as org.w3c.dom.Element }.single {
            it.getAttributeNS("http://schemas.android.com/apk/res/android", "name") == name
        }
    }

    private fun org.w3c.dom.Element.android(name: String): String =
        getAttributeNS("http://schemas.android.com/apk/res/android", name)

    @Test fun processingComponentsShareAnOwnerSeparateFromQt() {
        for ((tag, name) in listOf("service" to "dev.eqapoxt.app.ProcessingService",
                "service" to "dev.eqapoxt.app.ProcessingTile", "provider" to "dev.eqapoxt.app.ProcessingProvider",
                "provider" to "rikka.shizuku.ShizukuProvider")) {
            assertEquals(name, ":processing", component(tag, name).android("process"))
        }
        assertEquals("", component("activity", "dev.eqapoxt.app.ProcessingActivity").android("process"))
    }

    @Test fun privateProcessingProviderAndServiceDoNotFollowTheEditorTask() {
        val provider = component("provider", "dev.eqapoxt.app.ProcessingProvider")
        assertEquals("false", provider.android("exported"))
        assertTrue(provider.android("authorities") in setOf("\${applicationId}.processing", "dev.eqapoxt.app.processing"))
        val service = component("service", "dev.eqapoxt.app.ProcessingService")
        assertEquals("false", service.android("stopWithTask"))
        assertEquals("false", service.android("exported"))
    }

    @Test fun shizukuBinderIsDeliveredToExactlyOneProtectedProvider() {
        val provider = component("provider", "rikka.shizuku.ShizukuProvider")
        assertEquals("false", provider.android("multiprocess"))
        assertEquals("true", provider.android("exported"))
        assertEquals("android.permission.INTERACT_ACROSS_USERS_FULL", provider.android("permission"))
    }

    private fun catalogue(folder: String): Map<String, String> {
        val root = File(System.getProperty("eqapoxt.resourceRoot") ?: "res")
        val factory = DocumentBuilderFactory.newInstance().apply {
            setFeature("http://apache.org/xml/features/disallow-doctype-decl", true)
        }
        val strings = factory.newDocumentBuilder().parse(File(root, "$folder/strings.xml")).getElementsByTagName("string")
        val values = (0 until strings.length).associate { index ->
            val node = strings.item(index)
            node.attributes.getNamedItem("name").nodeValue to node.textContent
        }
        assertEquals("Duplicate resource keys", strings.length, values.size)
        return values
    }

    @Test fun englishAndKoreanKeepExactlyTheSameKeysAndPlaceholders() {
        val english = catalogue("values")
        val korean = catalogue("values-ko")
        assertEquals(7, english.size)
        assertEquals(english.keys, korean.keys)
        val placeholder = Regex("%([0-9]+\\$)?[a-zA-Z]")
        for (key in english.keys) assertEquals(placeholder.findAll(english.getValue(key)).map { it.value }.toList(),
            placeholder.findAll(korean.getValue(key)).map { it.value }.toList())
    }

    @Test fun requestedControlLabelsAreKept() {
        assertEquals(listOf("EqualizerAPO-XT", "Audio processing", "On", "Off", "Stop", "Shizuku is not running", "Shizuku permission needed"),
            catalogue("values").values.toList())
        assertEquals(listOf("EqualizerAPO-XT", "오디오 처리", "켜짐", "꺼짐", "중지", "Shizuku가 실행되고 있지 않습니다", "Shizuku 권한이 필요합니다"),
            catalogue("values-ko").values.toList())
    }
}
