// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.Http
import kz.edith.app.HttpError
import kz.edith.app.Turned
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.SocketTimeoutException
import java.util.Base64

/** Google's Gemini with the owner's own free key. One request hears the question and answers it. */
class Gemini(private val key: String, private val http: (url: String, body: ByteArray?, timeoutMs: Int) -> String = { url, body, ms ->
    Http.text(url, mapOf("x-goog-api-key" to key), body, ms)
}) : Brain {
    override val hears get() = true

    /** Asks with a recording (WAV) or with text. deadline: System.currentTimeMillis() by which it must be over. */
    override fun ask(system: String, talk: List<Turned>, wav: ByteArray?, text: String?, deadline: Long): Answer {
        var why = "ЖИ жауап бермеді. Сәлден кейін қайта сұра."
        val models = models()
        for ((i, model) in models.withIndex()) {
            val left = deadline - System.currentTimeMillis()
            if (left < 1500) break
            try {
                // a slow model must leave time for the next one
                val raw = one(model, system, talk, wav, text, (if (i == models.lastIndex) left else maxOf(left * 6 / 10, 1500)).toInt())
                Mind.parse(textOf(raw))?.let { return it }
            } catch (e: HttpError) {
                refused(e)?.let { throw NoAnswer(it) }
                if (e.code == 429) why = "ЖИ-дің тегін шегі бітті. Кейінірек сұра."   // 404, 429, 5xx: another model may do
            } catch (_: JSONException) {
            } catch (e: IOException) {
                why = Http.why(e)
                if (e !is SocketTimeoutException) throw NoAnswer(why)
            }
        }
        throw NoAnswer(why)
    }

    private fun one(model: String, system: String, talk: List<Turned>, wav: ByteArray?, text: String?, ms: Int): String {
        fun send(think: String?) = http("$API/models/$model:generateContent", body(system, talk, wav, text, think).toByteArray(), ms)
        // these answers need speed, not long thought; a model that does not know the setting refuses at once
        if (model in plain) return send(null)
        return try { send("low") } catch (e: HttpError) { if (e.code == 400 && refused(e) == null) { plain += model; send(null) } else throw e }
    }

    override fun lookUp(prompt: String, deadline: Long, plain: Boolean): String? {
        val b = JSONObject().put("contents", JSONArray().put(JSONObject().put("role", "user").put("parts", JSONArray().put(JSONObject().put("text", prompt)))))
            .put("tools", JSONArray().put(JSONObject().put("google_search", JSONObject()))).toString().toByteArray()
        for (model in models()) {
            val left = deadline - System.currentTimeMillis()
            if (left < 2000) return null
            try {
                textOf(http("$API/models/$model:generateContent", b, left.toInt())).let { if (plain) Mind.clean(it) else it.trim() }.takeIf { it.isNotEmpty() }?.let { return it }
            } catch (e: HttpError) {
                if (refused(e) != null) return null   // no free searches with this model: another may have some
            } catch (_: JSONException) {
            } catch (_: IOException) {
                return null
            }
        }
        return null
    }

    /** Asks a real question, so that "works" is the truth. null when it does, else what is wrong. */
    override fun check(): String? = try {
        cached = null
        if (list().isEmpty()) NO_MODEL else {
            ask(Mind.system("{}", emptyList(), ""), emptyList(), null, "Сәлем", System.currentTimeMillis() + 20000)
            null
        }
    } catch (e: NoAnswer) {
        e.message
    } catch (e: HttpError) {
        refused(e) ?: "Google жауап бермеді (${e.code})."
    } catch (e: IOException) {
        Http.why(e)
    } catch (_: JSONException) {
        "Google жауабы түсініксіз."
    }

    private fun models(): List<String> = cached ?: try { list() } catch (_: Exception) { FALLBACK }

    private fun list(): List<String> {
        val a = JSONObject(http("$API/models?pageSize=1000", null, 8000)).optJSONArray("models") ?: JSONArray()
        val names = (0 until a.length()).map { a.getJSONObject(it) }
            .filter { it.optJSONArray("supportedGenerationMethods")?.toString()?.contains("\"generateContent\"") == true }
            .map { it.getString("name").removePrefix("models/") }
        return pick(names).also { if (it.isNotEmpty()) cached = it }
    }

    companion object {
        const val API = "https://generativelanguage.googleapis.com/v1beta"
        /** The light one first: it answers sooner and its free limit is much higher. */
        private val FALLBACK = listOf("gemini-flash-lite-latest", "gemini-flash-latest")
        const val BAD_KEY = "ЖИ кілті жарамайды. Баптаудан қайта қой."

        const val NO_RIGHT = "Бұл кілтке ЖИ рұқсаты жоқ. Жаңа кілт ал."
        private const val NO_MODEL = "Бұл кілтпен модель ашылмады."
        /** Faults of the key itself: such a key is not worth keeping. */
        val KEY_FAULTS = setOf(BAD_KEY, NO_RIGHT, NO_MODEL)

        /** No other model would help: the words for the owner. */
        fun refused(e: HttpError): String? = when {
            e.code == 400 && "location is not supported" in e.body -> "Google ЖИ бұл желіде ашылмайды. VPN-ді тексер."
            e.code == 401 || (e.code == 400 && ("API_KEY" in e.body || "API key" in e.body)) -> BAD_KEY
            e.code == 403 -> NO_RIGHT
            else -> null
        }
        /** Models that refused the thinking setting. */
        private val plain: MutableSet<String> = java.util.concurrent.ConcurrentHashMap.newKeySet()
        @Volatile private var cached: List<String>? = null

        /** The fast models that hear and write, best first. */
        fun pick(names: List<String>): List<String> {
            val usable = names.filter { n -> n.startsWith("gemini") && "flash" in n && NOT.none { it in n } }
            return (FALLBACK.filter { it in usable } + usable.filter { it !in FALLBACK }.sortedDescending()).take(4)
        }

        private val NOT = listOf("image", "tts", "live", "audio", "embedding", "robotics", "computer", "8b")

        fun body(system: String, talk: List<Turned>, wav: ByteArray?, text: String?, think: String? = null): String {
            fun part(role: String, vararg parts: JSONObject) = JSONObject().put("role", role).put("parts", JSONArray(parts.toList()))
            val contents = JSONArray()
            for (t in recent(talk)) {
                contents.put(part("user", JSONObject().put("text", t.heard.ifEmpty { SHE_ASKS })))
                contents.put(part("model", JSONObject().put("text", JSONObject().put("line", t.line).toString())))
            }
            contents.put(if (wav != null) part("user", JSONObject().put("inline_data",
                JSONObject().put("mime_type", "audio/wav").put("data", Base64.getEncoder().encodeToString(wav))), *(if (recent(talk).isEmpty()) emptyArray() else arrayOf(JSONObject().put("text", ANSWER_THIS))))
            else part("user", JSONObject().put("text", if (recent(talk).isEmpty()) text ?: "" else "$text\n$ANSWER_THIS")))
            val props = JSONObject()
            for (k in listOf("heard", "face", "line", "action", "remember")) props.put(k, JSONObject().put("type", "STRING"))
            props.put("more", JSONObject().put("type", "BOOLEAN"))
            return JSONObject()
                .put("system_instruction", JSONObject().put("parts", JSONArray().put(JSONObject().put("text", system))))
                .put("contents", contents)
                .put("generationConfig", JSONObject().put("temperature", 0.6).put("responseMimeType", "application/json")
                    .put("responseSchema", JSONObject().put("type", "OBJECT").put("properties", props)
                        .put("required", JSONArray(listOf("heard", "face", "line", "action", "remember", "more"))))
                    .apply { if (think != null) put("thinkingConfig", JSONObject().put("thinkingLevel", think)) })
                .toString()
        }

        fun textOf(raw: String): String {
            val parts = JSONObject(raw).optJSONArray("candidates")?.optJSONObject(0)?.optJSONObject("content")?.optJSONArray("parts") ?: return ""
            return (0 until parts.length()).map { parts.getJSONObject(it) }
                .filter { !it.optBoolean("thought") }.joinToString("") { it.optString("text") }
        }
    }
}
