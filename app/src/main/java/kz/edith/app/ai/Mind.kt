// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.link.fit
import org.json.JSONException
import org.json.JSONObject

/** An answer to a question: what to say, how to look, what to do. */
data class Answer(
    val heard: String, val face: String, val line: String,
    val action: Action?, val remember: String,
    /** The line is a question: Edith listens for what the owner says to it. */
    val more: Boolean = false,
)

/** The things Edith can do. The watch does the first kind herself, the phone the second. */
sealed interface Action {
    /** Passed on as it is: see apply_action() in firmware/main/app/app.c. */
    data class OnEdith(val text: String) : Action
    data class Route(val to: String) : Action
    data class Call(val who: String) : Action
    data class Music(val what: String) : Action
    data class Search(val what: String) : Action
    /** Fresh facts are needed: the app finds them on the web itself and says the answer. */
    data class Look(val question: String) : Action
    /** The owner told their name. */
    data class Name(val name: String) : Action
    /** play, pause, next, previous: what already plays on the phone. */
    data class Player(val command: String) : Action
    /** Local time, yyyy-MM-ddTHH:mm. */
    data class Reminder(val at: String, val text: String) : Action

    companion object {
        private val EDITH = listOf<Pair<Regex, (MatchResult) -> Boolean>>(
            Regex("timer:(\\d{1,6})") to { m -> m.groupValues[1].toInt() in 1..12 * 3600 },
            Regex("alarm:(\\d{1,2}):(\\d{2})") to { m -> m.groupValues[1].toInt() < 24 && m.groupValues[2].toInt() < 60 },
            Regex("remind:(water|stand):(\\d{1,3})") to { m -> m.groupValues[2].toInt() <= 240 },
            Regex("pomodoro|feed|clean|sleep|medicine") to { _ -> true },
        )
        private val PLAYER = setOf("play", "pause", "next", "previous")
        private val REMINDER = Regex("(\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2})(?::\\d{2})?\\|(.+)")

        fun parse(raw: String): Action? {
            val a = raw.trim()
            val low = a.lowercase()
            for ((rx, ok) in EDITH) rx.matchEntire(low)?.let { return if (ok(it)) OnEdith(low) else null }
            val arg = a.substringAfter(':', "").trim().take(200)
            if (arg.isEmpty()) return null
            return when (low.substringBefore(':')) {
                "route" -> Route(arg)
                "call" -> Call(arg)
                "music" -> Music(arg)
                "search" -> Search(arg)
                "look" -> Look(arg)
                "name" -> Name(arg.take(30))
                "player" -> Player(arg.lowercase()).takeIf { it.command in PLAYER }
                "reminder" -> REMINDER.matchEntire(arg)?.let { Reminder(it.groupValues[1], it.groupValues[2].trim()) }
                else -> null
            }
        }
    }
}

/** The words around a question: who Edith is, what she may do, and how her answer is read. */
object Mind {
    val FACES = setOf("idle", "happy", "love", "surprised", "dizzy", "sad", "angry", "sleepy", "sleeping", "hungry", "sick", "eating")
    private const val MAX_LINE = 480

    private val CHARACTER = mapOf(
        "camel" to "kind and caring; you notice when your owner is tired",
        "foal" to "fast and sporty; you cheer every step",
        "snow_leopard" to "calm and thoughtful, with gentle jokes",
        "eagle" to "brave, curious and sharp-eyed",
        "fox" to "witty and playful; you love riddles",
    )

    fun system(state: String, facts: List<String>, now: String, owner: String = ""): String {
        val s = try { JSONObject(state) } catch (_: JSONException) { JSONObject() }
        val name = s.optString("name").ifBlank { "Эдит" }.take(24)
        return """
You are $name, a small robot helper on your owner's wrist and in their phone. Character: ${CHARACTER[s.optString("species")] ?: CHARACTER["camel"]}.
You are a smart, practical assistant and a friend: talk like a peer, never like a baby.${if (owner.isBlank()) " You do not know your owner's name yet." else " Your owner's name is $owner."}

Hearing:
- The owner speaks Kazakh, sometimes with Russian words. The question comes from a small microphone or from speech recognition, so words may be distorted, cut or written as similar Russian ones ("едит еске сал ертен тогызда" is "Эдит, еске сал, ертең тоғызда"). Work out what the owner most likely meant, from the sound, the talk before and common sense.
- "heard": what was said, in correct Kazakh spelling (ә ғ қ ң ө ұ ү һ і in their places) without your name; another language only when they really spoke it; "" if there is no speech.
- "Эдит" ("едіт", "әдит", "эдид") is your own name, not a part of the question.
- If you understood only a part, ask about exactly that part. Never answer a different question.

Answering:
- In natural, grammatical Kazakh as people speak it in Kazakhstan (Cyrillic), unless the owner clearly speaks another language: then use theirs. No word-for-word translation, no needless Russian words.
- "line": the answer itself, first. Usually 1-2 short sentences; when an explanation, advice or recipe is asked for, up to 5, at most 450 characters. It is read aloud and shown on a small round screen: no emoji, lists, links or markdown; write units and abbreviations as words.
- Be useful and exact: think before you answer, use what you know about the owner, do sums carefully. Never invent facts.
- Never say that you are searching or that you will look: either answer, or use "look:". For opening hours, prices, news, sport results, exchange rates, today's events and anything you are not sure of, use "look:": the web is read for you and the found answer is said in place of your line. In "line" put what you know already, or "" if nothing.
- "more": true when your line asks the owner something and you need the answer (a missing time, place or name), or in a game or talk that goes on. Else false. When something needed for an action is missing, ask for it and leave "action" empty; when the owner then says it, do the whole thing.
- You may do ONE thing, in "action":
  "route:<place>"            directions in Google Maps: name the place so that a map search finds it, with the city when it was said
  "call:<name or number>"    opens the dialler; use the name exactly as the owner says it, in the basic form
  "music:<song or artist>"   plays music
  "player:<play|pause|next|previous>"   what plays already
  "look:<question>"          you find the answer on the web: a full question with the city and date it is about
  "search:<words>"           opens a Google search on the phone; only when the owner asks to open or show it
  "name:<name>"              the owner told you their own name
  "reminder:<yyyy-MM-dd>T<HH:mm>|<text>"   a reminder at a time ("еске сал"); without a time ask for it; an hour that has passed today means the evening or tomorrow
  "timer:<seconds>"  "alarm:<HH>:<MM>"  "remind:water:<minutes>"  "remind:stand:<minutes>" (0 = off)
  "pomodoro"  "feed"  "clean"  "sleep"  "medicine"   (the last four take care of you, the robot)
  ""                         nothing
- "face": one of ${FACES.joinToString(", ")}.
- Answer with one JSON object with the keys heard, face, line, action, remember, more.
- "remember": a short note (Kazakh, at most 100 characters) if the owner told you something lasting about themselves, else "".

Now: $now
Your state: $s
""".trim() + if (facts.isEmpty()) "" else "\nWhat you know about your owner: " + facts.joinToString("; ")
    }

    fun clean(text: String): String {
        var t = text.replace(Regex("\\[\\d+(, ?\\d+)*]"), "").replace(Regex("\\(?https?://\\S+"), "").replace(Regex("[*_#`>\\[\\]]"), "")
            .replace(Regex("[\\x{1F000}-\\x{1FAFF}\\x{2600}-\\x{27BF}\\x{FE0F}\\x{200D}]"), "")
            .replace(Regex("\\s+"), " ").trim()
        if (t.length > MAX_LINE) {
            val cut = t.take(MAX_LINE)
            val end = cut.lastIndexOfAny(charArrayOf('.', '!', '?'))
            t = if (end > 60) cut.take(end + 1) else cut.trimEnd() + "…"
        }
        return if (t.toByteArray().size > 900) t.fit(897).trimEnd() + "…" else t
    }

    /** The model's reply: JSON, perhaps between other words. null when there is nothing to say in it. */
    fun parse(raw: String): Answer? {
        val told = raw.replace(Regex("<think>.*?</think>", RegexOption.DOT_MATCHES_ALL), "")
        val from = told.indexOf('{')
        val to = told.lastIndexOf('}')
        val o = if (from in 0 until to) try { JSONObject(told.substring(from, to + 1)) } catch (_: JSONException) { null } else null
        if (o == null) return if (from >= 0) null else clean(told).takeIf { it.isNotEmpty() }?.let { Answer("", "happy", it, null, "") }
        val line = clean(o.optString("line"))
        val action = Action.parse(o.optString("action"))
        if (line.isEmpty() && action !is Action.Look) return null
        return Answer(
            heard = clean(o.optString("heard")),
            face = o.optString("face").lowercase().takeIf { it in FACES } ?: "happy",
            line = line,
            action = action,
            remember = clean(o.optString("remember")).take(100),
            more = o.optString("more") == "true",
        )
    }
}
