package kz.edith.app

import android.graphics.*
import kz.edith.app.ai.*
import kz.edith.app.link.FromEdith
import kz.edith.app.phone.*
import kz.edith.app.update.*
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import java.io.IOException

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class PhoneTest {
    private val soon get() = System.currentTimeMillis() + 20000
    private fun answer(line: String) = JSONObject().put("candidates", org.json.JSONArray().put(JSONObject().put("content", JSONObject().put("parts",
        org.json.JSONArray().put(JSONObject().put("text", "thinking...").put("thought", true)).put(JSONObject().put("text", JSONObject().put("heard", "Сәлем").put("line", line).put("face", "love").toString())))))).toString()
    private val listing = """{"models":[{"name":"models/gemini-2.5-flash-image","supportedGenerationMethods":["generateContent"]},
        {"name":"models/gemini-3-flash","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-flash-latest","supportedGenerationMethods":["generateContent"]},
        {"name":"models/gemini-pro-latest","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-flash-tts","supportedGenerationMethods":["generateContent"]}]}"""

    @Test fun asksTheNextModelWhenOneIsFull() {
        val asked = mutableListOf<String>()
        val g = Gemini("k") { url, body, _ ->
            if (body == null) return@Gemini listing
            asked += url.substringAfter("models/").substringBefore(':')
            JSONObject(String(body)).getJSONArray("contents")
            if (asked.size == 1) throw HttpError(429, "") else answer("Сәлем!")
        }
        assertNull(g.check())
        assertEquals(listOf("gemini-flash-latest", "gemini-3-flash"), asked); asked.clear(); asked += "full"
        val a = g.ask("s", listOf(Turned("Бұрын", "Иә", 0)), byteArrayOf(1, 2), null, soon)
        assertEquals("Сәлем!", a.line); assertEquals("love", a.face)
        assertEquals(listOf("full", "gemini-flash-latest"), asked)
    }

    @Test fun aSlowModelLeavesTimeForTheNext() {
        val waits = mutableListOf<Int>()
        val g = Gemini("k") { _, body, ms ->
            if (body == null) return@Gemini listing
            waits += ms
            if (waits.size == 1) throw java.net.SocketTimeoutException() else answer("Сәлем!")
        }
        g.check(); waits.clear()
        assertEquals("Сәлем!", g.ask("s", emptyList(), null, "x", soon).line)
        assertTrue(waits.size == 2 && waits[0] in 10000..12500)
    }

    @Test fun aModelThatRefusesTheThinkingSettingIsAskedWithoutIt() {
        val bodies = mutableListOf<String>()
        val g = Gemini("k") { _, body, _ ->
            if (body == null) return@Gemini listing
            bodies += String(body)
            if ("thinkingLevel" in bodies.last()) throw HttpError(400, "Thinking level is not supported") else answer("Сәлем!")
        }
        assertEquals("Сәлем!", g.ask("s", emptyList(), null, "x", soon).line); assertEquals(2, bodies.size)
    }

    @Test fun saysWhyThereIsNoAnswer() {
        fun why(e: IOException) = try { Gemini("k") { _, b, _ -> if (b == null) listing else throw e }.ask("s", emptyList(), null, "x", soon); "" } catch (n: NoAnswer) { n.message!! }
        assertTrue(why(HttpError(400, "API_KEY_INVALID")).contains("кілті"))
        assertTrue(why(HttpError(429, "")).contains("шегі"))
        assertEquals(Gemini.BAD_KEY, why(HttpError(401, "ACCESS_TOKEN_TYPE_UNSUPPORTED")))
        assertTrue(why(HttpError(400, "User location is not supported for the API use.")).contains("VPN"))
        // only a missing network may be called that
        assertTrue(why(java.net.UnknownHostException()).contains("Интернет"))
        assertTrue(why(java.net.SocketTimeoutException()).contains("уақытында"))
        assertTrue(why(javax.net.ssl.SSLException("x")).contains("сағатын"))
        assertFalse(why(IOException("x")).contains("Интернет"))
        assertEquals(Gemini.BAD_KEY, Gemini("k") { _, _, _ -> throw HttpError(400, "API key not valid") }.check())
    }

    @Test fun takesOnlyThePublishedFile() {
        val data = ByteArray(200000) { (it * 7).toByte() }
        val sha = java.security.MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }
        val r = Release.parse("""{"code":2,"version":"1.0.1","apk":"edith-1.0.1.apk","sha256":"$sha","size":${data.size},"notes":["а"]}""")
        val f = File.createTempFile("edith", ".apk")
        val seen = mutableListOf<Int>()
        Updater.fetch(data.inputStream(), f, r) { seen += it }
        assertArrayEquals(data, f.readBytes()); assertEquals(100, seen.last())
        for (bad in listOf(data.copyOf(199999), data + 1, data.copyOf().also { it[5] = 99 }))
            assertThrows(Updater.BadFile::class.java) { Updater.fetch(bad.inputStream(), f, r) {} }
        assertThrows(IllegalArgumentException::class.java) { Release.parse("""{"code":2,"version":"1","apk":"../x.apk","sha256":"$sha","size":1}""") }
    }

    @Test fun findsContacts() {
        val all = listOf("Мама" to "1", "Әлия Сапарова" to "2", "Кайрат" to "3", "Ма" to "4")
        assertEquals("1", Contacts.best(all, "мама")!!.second); assertEquals("1", Contacts.best(all, "Мамаға")!!.second)
        assertEquals("2", Contacts.best(all, "Әлия")!!.second); assertEquals("3", Contacts.best(all, "Қайрат")!!.second)
        assertNull(Contacts.best(all, "Бауыржан"))
    }

    @Test fun weather() {
        val json = """{"current":{"temperature_2m":-7.4,"relative_humidity_2m":80,"weather_code":73},"daily":{"temperature_2m_max":[-2.1],"temperature_2m_min":[-12],"precipitation_probability_max":[40]}}"""
        assertEquals("Алматы: -7°, қар. Күндіз -2°, түнде -12°.", Weather.sentence("Алматы", json))
        val l = Weather.line("Алматы", json)
        val o = JSONObject(l.substringAfter("GB(").substringBeforeLast(")"))
        assertEquals(266, o.getInt("temp")); assertEquals("Қар", o.getString("txt")); assertEquals(261, o.getInt("lo"))
    }

    /** A white arrow on a coloured tile and a plain arrow on nothing give the same picture. */
    @Test fun findsTheArrow() {
        fun pic(tile: Int?, arrow: Int) = Bitmap.createBitmap(176, 176, Bitmap.Config.ARGB_8888).also { b ->
            val c = Canvas(b)
            if (tile != null) c.drawColor(tile)
            val p = Paint().apply { color = arrow; isAntiAlias = false }
            c.drawRect(80f, 50f, 96f, 130f, p); c.drawRect(40f, 50f, 96f, 66f, p)
        }
        val plain = Arrow.pack(pic(null, Color.BLACK))!!
        val tiled = Arrow.pack(pic(Color.rgb(0, 110, 90), Color.WHITE))!!
        assertArrayEquals(plain, tiled)
        assertEquals(484, plain.size); assertTrue(plain.any { it != 0.toByte() })
        assertNull(Arrow.pack(pic(null, 0)))
        File("build/arrow.txt").writeText((0 until 44).joinToString("\n") { y -> (0 until 44).joinToString("") { x -> " .+#"[(plain[(y * 44 + x) / 4].toInt() shr (6 - 2 * (x % 4))) and 3].toString() } })
    }
}
