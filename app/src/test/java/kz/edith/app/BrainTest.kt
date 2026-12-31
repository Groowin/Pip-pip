package kz.edith.app

import kz.edith.app.ai.*
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class BrainTest {
    private val soon get() = System.currentTimeMillis() + 15000
    private fun models(vararg n: String) = JSONObject().put("data", JSONArray(n.map { JSONObject().put("id", it) })).toString()
    private fun chat(text: String) = JSONObject().put("choices", JSONArray().put(JSONObject().put("message", JSONObject().put("content", text)))).toString()

    @Test fun theKeyTellsWhoItIs() {
        assertEquals("Groq", Brain.name("gsk_1")); assertEquals("Grok", Brain.name("xai-1")); assertEquals("Gemini", Brain.name("AIza"))
        assertTrue(Brain.of("gsk_1").hears); assertFalse(Brain.of("xai-1").hears); assertTrue(Brain.of("AIza") is Gemini)
        assertTrue(Brain.isOther("gsk_1") && Brain.isOther("xai-1") && !Brain.isOther("AIza"))
    }

    @Test fun groqHearsWritesAndAnswers() {
        val asked = ArrayList<String>()
        val b = Compat("gsk_1", "https://groq.test/a", Compat.GROQ, true) { url, h, body, _ ->
            assertEquals("Bearer gsk_1", h["Authorization"])
            asked += url.substringAfter("/a/")
            when {
                url.endsWith("/models") -> models("whisper-large-v3", "openai/gpt-oss-120b", "llama-3.3-70b-versatile", "meta-llama/llama-guard-4", "groq/compound")
                url.endsWith("transcriptions") -> {
                    val s = body!!.toString(Charsets.ISO_8859_1)
                    assertTrue(h["Content-Type"]!!.startsWith("multipart/form-data; boundary=") && "RIFF-sound" in s && "name=\"language\"\r\n\r\nkk" in s)
                    "{\"text\":\" едит атым ким \"}"
                }
                else -> {
                    val o = JSONObject(String(body!!))
                    assertEquals("openai/gpt-oss-120b", o.getString("model"))
                    val m = o.getJSONArray("messages")
                    assertTrue(m.getJSONObject(m.length() - 1).getString("content").startsWith("едит атым ким\n"))
                    chat("<think>{hm}</think>{\"heard\":\"Атым кім?\",\"face\":\"happy\",\"line\":\"Сенің атың Алмас.\",\"action\":\"\",\"remember\":\"\",\"more\":false}")
                }
            }
        }
        val a = b.ask("system", listOf(Turned("Сәлем", "Сәлем!", 0)), "RIFF-sound".toByteArray(), null, soon)
        assertEquals("Сенің атың Алмас.", a.line); assertEquals("Атым кім?", a.heard); assertFalse(a.more)
        assertEquals(listOf("audio/transcriptions", "models", "chat/completions"), asked)
    }

    /** Whisper gives example sentences of its prompt back when it hears nothing, and old turns draw the models to old questions. */
    @Test fun nothingOfTheLastQuestionGetsIntoTheNew() {
        val t = System.currentTimeMillis()
        val old = listOf(Turned("Телескопты кім ойлап тапты?", "Галилей.", t - 600_000), Turned("Арбат қайда?", "Алматыда.", t - 60_000))
        var chat: JSONArray? = null
        var hears = "Ауа райы қандай?"
        val b = Compat("gsk_1", "https://groqnew.test/a", Compat.GROQ, true) { url, _, body, _ ->
            when {
                url.endsWith("/models") -> models("openai/gpt-oss-120b")
                url.endsWith("transcriptions") -> {
                    val s = body!!.toString(Charsets.UTF_8)
                    for (w in listOf("Телескоп", "Арбат", "таймер", "музыка")) assertFalse(w, w in s)
                    JSONObject().put("text", hears).toString()
                }
                else -> { chat = JSONObject(String(body!!)).getJSONArray("messages"); chat("{\"line\":\"Суық.\"}") }
            }
        }
        assertEquals("Суық.", b.ask("system", old, "RIFF".toByteArray(), null, soon).line)
        val all = chat.toString()
        assertFalse("ten minutes old", "Телескоп" in all); assertTrue("Арбат қайда" in all)
        val last = chat!!.getJSONObject(chat!!.length() - 1).getString("content")
        assertTrue(last, last.startsWith("Ауа райы қандай?") && ANSWER_THIS in last)
        for (none in listOf("Эдит.", "Продолжение следует...", "")) { hears = none; try { b.ask("system", old, "RIFF".toByteArray(), null, soon); fail(none) } catch (_: NoAnswer) {} }
    }

    @Test fun groqTriesTheNextModelAndSaysWhatIsWrong() {
        var n = 0
        fun brain(code: Int) = Compat("gsk_1", "https://groq$code.test", Compat.GROQ, true) { url, _, _, _ ->
            if (url.endsWith("/models")) models("a-llama-3.3-70b", "gpt-oss-120b") else if (n++ == 0 || code == 401) throw HttpError(code, "") else chat("{\"line\":\"Иә\"}")
        }
        assertEquals("Иә", brain(429).ask("s", emptyList(), null, "сұрақ", soon).line)
        n = 0
        assertEquals("Иә", brain(400).ask("s", emptyList(), null, "сұрақ", soon).line)   // without JSON mode
        try { brain(401).ask("s", emptyList(), null, "сұрақ", soon); fail() } catch (e: NoAnswer) { assertEquals(Gemini.BAD_KEY, e.message) }
    }

    @Test fun grokNeedsWords() {
        assertEquals(listOf("grok-9-fast-non-reasoning", "grok-9-fast", "grok-9"), Compat.pick(listOf("grok-9", "grok-9-fast", "grok-9-fast-non-reasoning", "grok-imagine-image", "other"), Compat.XAI))
    }

    @Test fun geminiReadsTheWeb() {
        val g = Gemini("AIza") { url, body, _ ->
            if (body == null) "{\"models\":[{\"name\":\"models/gemini-flash-latest\",\"supportedGenerationMethods\":[\"generateContent\"]}]}"
            else {
                val o = JSONObject(String(body))
                assertTrue(o.getJSONArray("tools").getJSONObject(0).has("google_search")); assertFalse(o.has("generationConfig"))
                "{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"Magnum сағат 23:00-ге дейін ашық [1, 2]. **Рахмет**\"}]}}]}"
            }
        }
        assertEquals("Magnum сағат 23:00-ге дейін ашық . Рахмет".replace(" .", "."), g.lookUp(lookPrompt("Magnum нешеге дейін?", "now"), soon)!!.replace(" .", "."))
        val none = Gemini("AIza") { _, _, _ -> throw HttpError(429, "") }
        assertNull(none.lookUp("x", soon))
    }

    @Test fun herOwnQuestionStaysInTheTalk() {
        val c = JSONObject(Gemini.body("s", listOf(Turned("", "Күнің қалай өтті?", 0), Turned("ескі", "ескі", 5)), null, "Жақсы")).getJSONArray("contents")
        assertEquals(3, c.length())   // yesterday's talk is left out
        assertEquals("user", c.getJSONObject(0).getString("role")); assertTrue(c.getJSONObject(1).toString().contains("Күнің қалай"))
    }

    @Test fun moreAndLook() {
        val a = Mind.parse("{\"line\":\"Қай кезде?\",\"action\":\"\",\"more\":true}")!!
        assertTrue(a.more)
        val l = Mind.parse("{\"line\":\"\",\"action\":\"look:Magnum Алматы жұмыс уақыты\"}")!!
        assertEquals(Action.Look("Magnum Алматы жұмыс уақыты"), l.action)
        assertEquals(Action.Name("Алмас"), Action.parse("name:Алмас"))
        val p = Mind.system("{}", emptyList(), "", "Алмас")
        assertTrue("Your owner's name is Алмас" in p && "look:" in p && "еске сал" in p)
    }

    /** The free models in the order they are asked; one whose limit is used up is left alone. */
    @Test fun groqTakesTheBestFreeModelAndGoesOnWhenItsLimitIsUsedUp() {
        val all = arrayOf("llama-3.1-8b-instant", "openai/gpt-oss-20b", "qwen/qwen3.8-27b", "llama-3.3-70b-versatile", "whisper-large-v3", "openai/gpt-oss-safeguard-20b", "openai/gpt-oss-120b", "groq/compound")
        assertEquals(listOf("openai/gpt-oss-120b", "qwen/qwen3.8-27b", "llama-3.3-70b-versatile", "openai/gpt-oss-20b", "llama-3.1-8b-instant"), Compat.pick(all.toList(), Compat.GROQ))
        val asked = ArrayList<String>()
        val b = Compat("gsk_1", "https://limit.test", Compat.GROQ, true) { url, _, body, _ ->
            if (url.endsWith("/models")) models(*all) else {
                val o = JSONObject(String(body!!)); asked += o.getString("model")
                if ("gpt-oss" in asked.last()) { assertEquals("low", o.getString("reasoning_effort")); throw HttpError(429, "tokens per day (TPD)") }
                assertEquals("none", o.getString("reasoning_effort"))
                chat("{\"line\":\"Иә\"}")
            }
        }
        repeat(2) { assertEquals("Иә", b.ask("s", emptyList(), null, "сұрақ", soon).line) }
        assertEquals(listOf("openai/gpt-oss-120b", "qwen/qwen3.8-27b", "qwen/qwen3.8-27b"), asked)
        assertEquals("qwen/qwen3.8-27b", Compat.used)
    }
}
