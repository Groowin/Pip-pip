// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.Http
import kz.edith.app.HttpError
import kz.edith.app.Turned
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.util.Base64

/** Why there is no answer, in words for the owner. */
class NoAnswer(message: String) : Exception(message)

/** Google's Gemini with the owner's own free key. One request hears the question and answers it. */
class Gemini(private val key: String, private val http: (url: String, body: ByteArray?, timeoutMs: Int) -> String = { url, body, ms ->
    Http.text(url, mapOf("x-goog-api-key" to key), body, ms)
}) {
    /** Asks with a recording (WAV) or with text. deadline: System.currentTimeMillis() by which it must be over. */
    fun ask(system: String, talk: List<Turned>, wav: ByteArray?, text: String?, deadline: Long): Answer {
        val body = body(system, talk, wav, text).toByteArray()
        var why = "ЖИ жауап бермеді. Сәлден кейін қайта сұра."
        for (model in models()) {
            val left = deadline - System.currentTimeMillis()
            if (left < 1500) break
            try {
                val raw = http("$API/models/$model:generateContent", body, left.toInt())
                Mind.parse(textOf(raw))?.let { return it }
            } catch (e: HttpError) {
                when (e.code) {
                    400, 401, 403 -> if (e.code != 400 || e.body.contains("API_KEY") || e.body.contains("API key"))
                        throw NoAnswer("ЖИ кілті жарамайды. Қосымшадан тексер.")
                    429 -> why = "ЖИ-дің тегін шегі бітті. Кейінірек сұра."
                }   // 404, 429, 5xx and a refused option: another model may do
            } catch (_: JSONException) {
            } catch (_: IOException) {
                throw NoAnswer("Интернет жоқ сияқты.")
            }
        }
        throw NoAnswer(why)
    }

    /** null when the key works, else what is wrong with it. */
    fun check(): String? = try {
        cached = null
        if (list().isEmpty()) "Бұл кілтпен модель ашылмады." else null
    } catch (e: HttpError) {
        if (e.code in 400..403) "Кілт қате. Қайта көшіріп қой." else "Google жауап бермеді (${e.code})."
    } catch (_: IOException) {
        "Интернет жоқ."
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
        private val FALLBACK = listOf("gemini-flash-latest", "gemini-flash-lite-latest")
        @Volatile private var cached: List<String>? = null

        /** The fast models that hear and write, best first. */
        fun pick(names: List<String>): List<String> {
            val usable = names.filter { n -> n.startsWith("gemini") && "flash" in n && NOT.none { it in n } }
            return (FALLBACK.filter { it in usable } + usable.filter { it !in FALLBACK }.sortedDescending()).take(4)
        }

        private val NOT = listOf("image", "tts", "live", "audio", "embedding", "robotics", "computer", "8b")

        fun body(system: String, talk: List<Turned>, wav: ByteArray?, text: String?): String {
            fun part(role: String, vararg parts: JSONObject) = JSONObject().put("role", role).put("parts", JSONArray(parts.toList()))
            val contents = JSONArray()
            for (t in talk.takeLast(6)) if (t.heard.isNotEmpty()) {
                contents.put(part("user", JSONObject().put("text", t.heard)))
                contents.put(part("model", JSONObject().put("text", JSONObject().put("line", t.line).toString())))
            }
            contents.put(if (wav != null) part("user", JSONObject().put("inline_data",
                JSONObject().put("mime_type", "audio/wav").put("data", Base64.getEncoder().encodeToString(wav))))
            else part("user", JSONObject().put("text", text ?: "")))
            val props = JSONObject()
            for (k in listOf("heard", "face", "line", "action", "remember")) props.put(k, JSONObject().put("type", "STRING"))
            return JSONObject()
                .put("system_instruction", JSONObject().put("parts", JSONArray().put(JSONObject().put("text", system))))
                .put("contents", contents)
                .put("generationConfig", JSONObject().put("temperature", 0.7).put("responseMimeType", "application/json")
                    .put("responseSchema", JSONObject().put("type", "OBJECT").put("properties", props)
                        .put("required", JSONArray(listOf("heard", "face", "line", "action", "remember")))))
                .toString()
        }

        fun textOf(raw: String): String {
            val parts = JSONObject(raw).optJSONArray("candidates")?.optJSONObject(0)?.optJSONObject("content")?.optJSONArray("parts") ?: return ""
            return (0 until parts.length()).map { parts.getJSONObject(it) }
                .filter { !it.optBoolean("thought") }.joinToString("") { it.optString("text") }
        }
    }
}
