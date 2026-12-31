// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.Http
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.URLEncoder

/** The free encyclopedia, read without a key: for questions the AI cannot look up, or when there is no AI. */
class Wiki(private val http: (url: String, timeoutMs: Int) -> String = { u, ms -> Http.text(u, mapOf("User-Agent" to "EdithRobot/1.3 (Android)"), timeoutMs = ms) }) {
    class Page(val title: String, val text: String)

    /** The beginnings of the articles that fit the question best. Blocking. */
    fun find(question: String, deadline: Long, languages: List<String> = listOf("kk", "ru")): List<Page> {
        val q = words(question)
        if (q.isEmpty()) return emptyList()
        for (l in languages) {
            val left = deadline - System.currentTimeMillis()
            if (left < 1500) break
            val all = try { read(http(url(l, q), minOf(left, 5000).toInt())) } catch (_: IOException) { emptyList() } catch (_: JSONException) { emptyList() }
            if (all.isNotEmpty()) return all
        }
        return emptyList()
    }

    companion object {
        fun url(language: String, q: String) = "https://$language.wikipedia.org/w/api.php?action=query&format=json&formatversion=2&generator=search&gsrlimit=3&gsrsearch=" +
            URLEncoder.encode(q, "UTF-8") + "&prop=extracts&exintro=1&explaintext=1&exlimit=3&exchars=700"

        fun read(raw: String): List<Page> {
            val a = JSONObject(raw).optJSONObject("query")?.optJSONArray("pages") ?: return emptyList()
            return (0 until a.length()).map { a.getJSONObject(it) }.sortedBy { it.optInt("index", 99) }
                .map { Page(it.optString("title"), it.optString("extract").replace(Regex("\\s+"), " ").trim()) }.filter { it.text.length > 40 }
        }

        /** What the question is about, without the words that only ask. */
        fun words(q: String) = q.split(Regex("[^\\p{L}\\p{Nd}-]+")).filter { it.isNotEmpty() && it.lowercase() !in ASKING }.joinToString(" ")

        /** The first sentences, short enough to be said. */
        fun brief(p: Page): String {
            val t = p.text.replace(Regex("\\([^()]*\\)"), "").replace(Regex(" +([,.])"), "$1").replace(Regex(" +"), " ").trim()
            val ends = Regex("[.!?](?= \\p{Lu}|$)").findAll(t).map { it.range.last + 1 }.filter { it in 40..320 }.toList()
            return if (ends.isEmpty()) t.take(300).substringBeforeLast(' ') + "…" else t.take(ends.getOrElse(1) { ends[0] })
        }

        private val ASKING = setOf("эдит", "кім", "не", "қандай", "қай", "қайсы", "қайда", "қашан", "қанша", "неше", "неге", "қалай", "деген", "дегенді", "дегеніміз", "туралы", "айт", "айтшы", "айтып",
            "берші", "бер", "ойлап", "тапты", "тапқан", "бұл", "екен", "болған", "ма", "ме", "ба", "бе", "па", "пе", "кто", "что", "такое", "такой", "где", "когда", "какой", "сколько", "расскажи", "про", "о")
    }
}
