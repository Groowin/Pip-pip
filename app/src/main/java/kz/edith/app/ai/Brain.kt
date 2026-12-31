// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.Http
import kz.edith.app.HttpError
import kz.edith.app.Turned
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.SocketTimeoutException

/** Why there is no answer, in words for the owner. */
class NoAnswer(message: String) : Exception(message)

/** An AI service, used with the owner's own key. All of it blocks: never from the main thread. */
interface Brain {
    /** Takes a recording as it is; otherwise somebody has to write it down first. */
    val hears: Boolean

    /** Asks with a recording (WAV) or with text. deadline: System.currentTimeMillis() by which it must be over. */
    fun ask(system: String, talk: List<Turned>, wav: ByteArray?, text: String?, deadline: Long): Answer

    /** Reads the web for the answer; null when it cannot. */
    fun lookUp(prompt: String, deadline: Long, plain: Boolean = true): String?

    /** Asks a real question: null when that works, else what is wrong. */
    fun check(): String?

    companion object {
        fun of(key: String): Brain = when {
            key.startsWith("gsk_") -> Compat(key, "https://api.groq.com/openai/v1", Compat.GROQ, hears = true)
            key.startsWith("xai-") -> Compat(key, "https://api.x.ai/v1", Compat.XAI, hears = false)
            else -> Gemini(key)
        }

        /** Google's key and another one may be kept side by side. */
        fun isOther(key: String) = key.startsWith("gsk_") || key.startsWith("xai-")
        fun name(key: String) = if (key.startsWith("gsk_")) "Groq" else if (key.startsWith("xai-")) "Grok" else "Gemini"
    }
}

/** Only what was said just now, for a question that goes on from it. With more of it the models begin to answer old
 *  questions again. */
internal fun recent(talk: List<Turned>): List<Turned> {
    val since = System.currentTimeMillis() - 3 * 60_000L
    return talk.takeLast(3).filter { it.at == 0L || it.at > since }
}

/** Beside the newest message: the models are told once more which one it is. */
internal const val ANSWER_THIS = "(This is the owner's new message. Answer only this one; everything above is already answered.)"

/** Stands for the owner's words where Edith spoke first. */
internal const val SHE_ASKS = "(You speak first.)"

fun lookPrompt(question: String, now: String) = """
Find the answer on the web and say it in Kazakh (Cyrillic), as a friend would aloud: the answer itself first, 1-3 short sentences, at most 350 characters.
No links, sources, lists, markdown or emoji. Do not say that you searched. If places or times differ, name the likeliest and say so in a few words.
Now: $now
Question: $question
""".trim()

/** The services that speak OpenAI's language: Groq (free) and xAI's Grok (paid). */
class Compat(private val key: String, private val base: String, private val kind: Kind, override val hears: Boolean,
             private val http: (url: String, headers: Map<String, String>, body: ByteArray?, timeoutMs: Int) -> String = { u, h, b, ms -> Http.text(u, h, b, ms) }) : Brain {
    class Kind(val name: String, val best: List<String>, val not: List<String>, val mustHave: String)

    private fun call(path: String, body: ByteArray?, ms: Int, type: String = "application/json") =
        http("$base/$path", mapOf("Authorization" to "Bearer $key", "Content-Type" to type), body, ms)

    override fun ask(system: String, talk: List<Turned>, wav: ByteArray?, text: String?, deadline: Long): Answer {
        fun left() = deadline - System.currentTimeMillis()
        var why = "$NAME жауап бермеді. Сәлден кейін қайта сұра."
        try {
            val said = text ?: write(wav!!, left().toInt()).ifBlank { throw NoAnswer("Естімей қалдым. Қайта айтшы.") }
            val models = models().let { all -> all.filter { (resting[base + it] ?: 0) < System.currentTimeMillis() }.ifEmpty { all.take(2) } }
            for ((i, m) in models.withIndex()) {
                if (left() < 1500) break
                try {
                    val raw = one(m, messages(system, talk, said), (if (i == models.lastIndex) left() else maxOf(left() * 6 / 10, 1500)).toInt())
                    Mind.parse(raw)?.let { used = m; return if (it.heard.isEmpty()) it.copy(heard = said) else it }
                } catch (e: HttpError) {
                    if (e.code == 401 || e.code == 403) throw e
                    if (e.code == 429) rest(m, e)
                    if (e.code == 429) why = "$NAME тегін шегі бітті. Кейінірек сұра."
                } catch (_: JSONException) {
                } catch (_: SocketTimeoutException) {
                }
            }
        } catch (e: HttpError) {
            throw NoAnswer(fault(e))
        } catch (e: IOException) {
            throw NoAnswer(Http.why(e))
        }
        throw NoAnswer(why)
    }

    private val NAME get() = kind.name

    private fun fault(e: HttpError) = when (e.code) {
        401 -> Gemini.BAD_KEY
        402 -> "$NAME: шотта ақша жоқ."
        403 -> if (kind === XAI) "$NAME: шотта ақша жоқ не рұқсат жоқ." else "$NAME бұл желіде ашылмайды. VPN-ді тексер."
        429 -> "$NAME тегін шегі бітті. Кейінірек сұра."
        else -> "$NAME жауап бермеді (${e.code})."
    }

    private fun messages(system: String, talk: List<Turned>, said: String) = JSONArray().apply {
        fun say(role: String, t: String) = put(JSONObject().put("role", role).put("content", t))
        say("system", system)
        for (t in recent(talk)) {
            say("user", t.heard.ifEmpty { SHE_ASKS })
            say("assistant", JSONObject().put("line", t.line).toString())
        }
        say("user", if (recent(talk).isEmpty()) said else "$said\n$ANSWER_THIS")
    }

    private fun one(model: String, messages: JSONArray, ms: Int, json: Boolean = true): String {
        val o = JSONObject().put("model", model).put("messages", messages).put("temperature", 0.6)
        if (json && model !in plain) {
            o.put("response_format", JSONObject().put("type", "json_object"))
            // a quick answer: Edith waits. The thoughts themselves are not wanted
            if ("gpt-oss" in model) o.put("reasoning_effort", "low").put("include_reasoning", false)
            else if ("qwen3" in model) o.put("reasoning_effort", "none")
        }
        val raw = try { call("chat/completions", o.toString().toByteArray(), ms) } catch (e: HttpError) {
            if (e.code != 400 || !json || model in plain) throw e
            plain += model
            return one(model, messages, ms, false)
        }
        return JSONObject(raw).getJSONArray("choices").getJSONObject(0).getJSONObject("message").optString("content")
    }

    /** The free limits are counted for each model alone: one that is used up rests, the next one answers. */
    private fun rest(model: String, e: HttpError) {
        val day = "per day" in e.body || "TPD" in e.body || "RPD" in e.body
        resting[base + model] = System.currentTimeMillis() + if (day) 3600_000L else 60_000L
    }

    /** Groq's Whisper writes down the recording: the exact one, and the quick one when its limit is used up. */
    private fun write(wav: ByteArray, ms: Int): String = try { write(wav, ms, "whisper-large-v3") } catch (e: HttpError) {
        if (e.code != 429 && e.code != 404) throw e
        write(wav, ms, "whisper-large-v3-turbo")
    }

    private fun write(wav: ByteArray, ms: Int, model: String): String {
        val line = "edith-7c1f0b52"
        val b = ByteArrayOutputStream()
        fun part(name: String, value: String) = b.write("--$line\r\nContent-Disposition: form-data; name=\"$name\"\r\n\r\n$value\r\n".toByteArray())
        part("model", model)
        part("language", "kk")
        part("temperature", "0")
        // no example questions here: when the recording is unclear, Whisper gives them back as if the owner had said them
        part("prompt", "Эдит.")
        b.write("--$line\r\nContent-Disposition: form-data; name=\"file\"; filename=\"q.wav\"\r\nContent-Type: audio/wav\r\n\r\n".toByteArray())
        b.write(wav)
        b.write("\r\n--$line--\r\n".toByteArray())
        return JSONObject(call("audio/transcriptions", b.toByteArray(), ms, "multipart/form-data; boundary=$line")).optString("text").trim().let { if (invented(it)) "" else it }
    }

    /** What Whisper writes when nobody spoke. */
    private fun invented(t: String) = Regex("^(эдит|субтитр.*|редактор субтитров.*|продолжение следует|thank you|thanks for watching|рақмет назар.*|назарларыңызға рақмет|көргендеріңізге рақмет)[.!… ]*$", RegexOption.IGNORE_CASE).matches(t)

    override fun lookUp(prompt: String, deadline: Long, plain: Boolean): String? = try {
        // Groq's "compound" models read the web themselves
        all().filter { "compound" in it }.sortedDescending().firstNotNullOfOrNull { m ->
            val left = deadline - System.currentTimeMillis()
            if (left < 2000) null
            else one(m, JSONArray().put(JSONObject().put("role", "user").put("content", prompt)), left.toInt(), false).let { if (plain) Mind.clean(it) else it.trim() }.takeIf { it.isNotEmpty() }
        }
    } catch (_: IOException) {
        null
    } catch (_: JSONException) {
        null
    }

    override fun check(): String? = try {
        known.remove(base)
        resting.keys.removeAll { it.startsWith(base) }
        ask(Mind.system("{}", emptyList(), ""), emptyList(), null, "Сәлем", System.currentTimeMillis() + 20000)
        null
    } catch (e: NoAnswer) {
        e.message
    }

    private fun all(): List<String> = known[base] ?: run {
        val a = JSONObject(call("models", null, 8000)).getJSONArray("data")
        List(a.length()) { a.getJSONObject(it).getString("id") }.also { known[base] = it }
    }

    private fun models(): List<String> = pick(all(), kind).ifEmpty { throw NoAnswer("$NAME: модель ашылмады.") }

    companion object {
        val GROQ = Kind("Groq", listOf("gpt-oss-120b", "kimi-k2", "qwen3.8", "qwen3.7", "qwen3.6", "llama-4-maverick", "llama-3.3-70b", "qwen3", "gpt-oss-20b", "llama-4", "llama-3.1-8b"),
            listOf("whisper", "guard", "safeguard", "tts", "orpheus", "compound", "playai", "allam", "prompt"), "")
        val XAI = Kind("Grok", listOf("non-reasoning", "fast", "mini"), listOf("image", "imagine", "video", "vision", "code", "voice", "embed"), "grok")
        private val known = java.util.concurrent.ConcurrentHashMap<String, List<String>>()
        /** Models whose free limit is used up, and until when to leave them alone. */
        private val resting = java.util.concurrent.ConcurrentHashMap<String, Long>()
        /** The model that answered last, for the check in the settings. */
        @Volatile var used = ""
            private set
        /** Models that refused JSON mode. */
        private val plain: MutableSet<String> = java.util.concurrent.ConcurrentHashMap.newKeySet()

        fun pick(names: List<String>, k: Kind): List<String> = names.filter { n -> k.mustHave in n && k.not.none { it in n } }
            .sortedWith(compareBy<String> { n -> k.best.indexOfFirst { it in n }.let { if (it < 0) 99 else it } }.thenByDescending { it }).take(6)
    }
}
