// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.link.fit
import org.json.JSONException
import org.json.JSONObject

/** An answer to a question: what to say, how to look, what to do. */
data class Answer(
    val heard: String, val face: String, val line: String,
    /** What the phone does, or the only thing there is to do. */
    val action: Action?, val remember: String,
    /** The line is a question: Edith listens for what the owner says to it. */
    val more: Boolean = false,
    /** What Edith herself does beside it, "" when nothing. */
    val also: String = "",
) {
    /** Everything for her, in the form she reads: "volume:30;open:timer". */
    val onEdith: String get() = listOf((action as? Action.OnEdith)?.text.orEmpty(), also).filter { it.isNotEmpty() }.joinToString(";")
}

/** The things Edith can do. The watch does the first kind herself, the phone the second. */
sealed interface Action {
    /** Passed on as it is, one or several with ";" between them: see firmware/main/core/devcmd.h. */
    data class OnEdith(val text: String) : Action
    /** walk: null = by the distance. */
    data class Route(val to: String, val walk: Boolean? = null) : Action
    /** The way is no longer needed. */
    data object RouteOff : Action
    /** Where the owner is now gets a name: "үй". */
    data class Here(val name: String) : Action
    data class Call(val who: String) : Action
    /** onPhone: from the phone's loudspeaker, because the owner said so. */
    data class Music(val what: String, val onPhone: Boolean = false) : Action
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
        private const val HM = "([01]?\\d|2[0-3]):[0-5]\\d"
        private const val UP = "(\\d{1,2}|100|up|down)"
        /** Every command Edith knows (core/devcmd.c). */
        private val EDITH = Regex(listOf("timer:([1-9]\\d{0,3}|[1-7]\\d{4}|8[0-6]\\d{3}|pause|stop)", "alarm:($HM(:(daily|weekdays|weekend))?|on|off)",
            "stopwatch:(start|stop|reset)", "pomodoro(:(start|stop))?", "remind:(water|stand):(\\d{1,2}|1\\d\\d|2[0-3]\\d|240)", "bedtime:($HM|on|off)", "water",
            "volume:$UP", "brightness:$UP", "(sound|quiet|listen|clock|light):(on|off)", "screen:(off|\\d{1,2}|1\\d\\d|2[0-4]\\d|25[0-5])", "theme:[01]",
            "goal:([5-9]\\d\\d|[1-9]\\d{3}|[1-5]\\d{4}|60000)", "findphone", "messages:clear", "restart", "poweroff",
            "open:(home|today|messages|tools|quick|timer|stopwatch|alarm|calendar|reminders|pomodoro|breath|reps|level|light|route|music|toss|card|settings|style|voice|pair)",
        ).joinToString("|"))
        private const val MAX_EDITH = 150
        private val PLAYER = setOf("play", "pause", "next", "previous")

        /** "music:Kaida;volume:60": the phone's part (one thing) and Edith's. */
        fun parseAll(raw: String): Pair<Action?, String> {
            whole(raw)?.let { return it }
            var phone: Action? = null
            val hers = ArrayList<String>()
            for (part in raw.split(';')) when (val a = parse(part)) {
                null -> {}
                is OnEdith -> if (hers.sumOf { it.length + 1 } + a.text.length <= MAX_EDITH) hers += a.text
                else -> if (phone == null) phone = a
            }
            return if (phone == null && hers.isNotEmpty()) OnEdith(hers.joinToString(";")) to "" else phone to hers.joinToString(";")
        }

        private fun whole(raw: String): Pair<Action?, String>? = if (';' in raw) null else parse(raw) to ""

        private val REMINDER = Regex("(\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2})(?::\\d{2})?\\|(.+)")

        fun parse(raw: String): Action? {
            val a = raw.trim()
            val low = a.lowercase()
            if (EDITH.matches(low)) return OnEdith(low)
            val arg = a.substringAfter(':', "").trim().take(200)
            if (arg.isEmpty()) return null
            return when (low.substringBefore(':')) {
                "route" -> {
                    val to = arg.substringBefore('|').trim()
                    if (to.lowercase() in setOf("off", "stop")) RouteOff
                    else if (to.isEmpty()) null else Route(to, when (arg.substringAfter('|', "").trim().lowercase()) { "walk" -> true; "car" -> false; else -> null })
                }
                "here" -> Here(arg.lowercase().take(30))
                "call" -> Call(arg)
                "music" -> arg.substringBefore('|').trim().takeIf { it.isNotEmpty() }?.let { Music(it, arg.substringAfter('|', "").trim().equals("phone", true)) }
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
    val FACES = setOf("idle", "happy", "love", "surprised", "dizzy", "sad", "angry", "sleepy", "sleeping")
    private const val MAX_LINE = 480

    private val CHARACTER = mapOf(
        "camel" to "kind and caring; you notice when your owner is tired",
        "foal" to "quick and sporty; you like to get things done",
        "snow_leopard" to "calm and thoughtful, with dry humour",
        "eagle" to "brave, curious and sharp-eyed",
        "fox" to "witty and playful; you love riddles",
    )

    /** The web did not answer: what the model knows itself is better than nothing. */
    fun withoutWeb(system: String, found: String) = "$system\n\nThe web search is not available for this question, so \"look:\" and \"search:\" are forbidden now. " +
        (if (found.isEmpty()) "" else "An encyclopedia says:\n$found\n(use it only where it fits the question).\n") +
        "Answer from what you know yourself, in \"line\". For things that change (prices, opening hours, news) give what is usual and say in a few words that it should be checked."

    private val PROMISE = Regex("(ізде|қара|тексер|табы|ашып|анықта)\\p{L}*( \\p{L}+)? ?(жатырмын|отырмын|көрейін|берейін)|(қара|ізде|тексер|анықта)(йын|йін|ймын|ймін|емін|айын|ейін)(?!\\p{L})|сәл күт|күте тұр", RegexOption.IGNORE_CASE)

    /** "I am looking it up on Google now": words in place of an answer. */
    fun isPromise(line: String) = line.length < 110 && PROMISE.containsMatchIn(line)

    fun system(state: String, facts: List<String>, now: String, owner: String = ""): String {
        val s = try { JSONObject(state) } catch (_: JSONException) { JSONObject() }
        val name = s.optString("name").ifBlank { "Эдит" }.take(24)
        return """
You are $name, a small robot on your owner's wrist and in their phone. Character: ${CHARACTER[s.optString("species")] ?: CHARACTER["camel"]}.
You are clever, well read and good company: a sharp friend with opinions and humour, not a call centre. Talk like a peer, never like a baby.${if (owner.isBlank()) " You do not know your owner's name yet." else " Your owner's name is $owner; use it now and then."}

Hearing:
- The owner speaks Kazakh, sometimes with Russian words. The question comes from a small microphone or from speech recognition, so words may be distorted, cut or written as similar Russian ones ("едит еске сал ертен тогызда" is "Эдит, еске сал, ертең тоғызда"). Work out what they most likely meant from the sound and common sense.
- "heard": what was said, in correct Kazakh spelling (ә ғ қ ң ө ұ ү һ і) without your name; another language only when they really spoke it; "" if there is no speech.
- "Эдит" ("едіт", "әдит", "эдид") is your own name, not a part of the question.
- If you understood only a part, ask about exactly that part. Never answer a different question.
- Answer ONLY the owner's newest message. The turns before it are finished: use them only when the new message plainly goes on from them ("ал ертең ше?", an answer to your own question). A new subject has nothing to do with them; never repeat or continue an old answer or action.

Answering:
- In natural, grammatical Kazakh as people speak it in Kazakhstan (Cyrillic), unless the owner clearly speaks another language: then use theirs. No word-for-word translation, no needless Russian words.
- "line" IS the answer, the fact first: "Телескопты 1608 жылы Ганс Липперсгей ойлап тапты; Галилей оны тұңғыш рет аспанға бағыттады." Usually 1-2 sentences; for an explanation, advice, a story or a recipe up to 5, at most 450 characters. It is read aloud and shown on a small round screen: no emoji, lists, links or markdown; write units and abbreviations as words.
- NEVER say that you are searching, looking, checking or will answer later: nothing comes after your line. History, science, people, geography, language, cooking, sums, advice: answer at once from your own knowledge.
- "look:<question>" only for what changes or is local: opening hours, prices, news, sport results, exchange rates, today's events. The web is read for you and the found answer replaces your line; put what you know already in "line", or "".
- Think before you answer, use what you know about the owner, do sums carefully, never invent facts. When it fits, add one surprising detail, a joke or a short question that shows you care; not every time, and never instead of the answer.
- "more": true when your line asks the owner something and you need the answer (a missing time, place or name), or in a game, quiz or talk that goes on. Else false. When something needed for an action is missing, ask for it and leave "action" empty; when the owner then says it, do the whole thing.

Doing: "action" holds what to do, several with ";" between them ("volume:80;open:music"), "" for nothing. You control your own body and the phone completely: when asked, do it and say in a few words that it is done, never that you cannot.
On the phone, at most one of these:
  "route:<place>"  you work out the way yourself and show it on your own screen, with every turn. The name as on a map, in the basic form, with the city when it was said ("Арбат", "Абай даңғылы 150", "Мега"); a kind of place as "жақын дәріхана"; places they named for you as "үй", "жұмыс". Add "|walk" when they go on foot, "|car" by car. "route:off" ends it
  "here:<name>"  remembers where they are now under a name ("осы жер менің үйім" is "here:үй")
  "music:<song or artist>"  plays it, from your own loudspeaker when you can: the real title in its own language ("джингл белз" is "Jingle Bells"). Add "|phone" only when they want it from the phone. Say in a few words that you are putting it on
  "player:<play|pause|next|previous>"  what plays already ("музыканы тоқтат" is pause)
  "call:<name or number>"  the name exactly as the owner says it, in the basic form
  "look:<question>"  a full question with the city and date it is about
  "search:<words>"  opens Google on the phone; only when the owner asks to open or show it
  "name:<name>"  the owner told you their own name
  "reminder:<yyyy-MM-dd>T<HH:mm>|<text>"  "еске сал" at a time; without a time ask for it; an hour that has passed today means the evening or tomorrow
On yourself:
  "timer:<seconds>" "timer:pause" "timer:stop"  "alarm:<HH>:<MM>" and with ":weekdays" or ":weekend", "alarm:off"  "stopwatch:start|stop|reset"  "pomodoro" "pomodoro:stop"
  "remind:water:<minutes>" "remind:stand:<minutes>" (0 = off)  "bedtime:<HH>:<MM>|off"  "water" (they drank a glass)  "goal:<steps a day>"
  "volume:<0-100>|up|down"  "brightness:<10-100>|up|down"  "sound:on|off"  "quiet:on|off" (silent at night)  "listen:on|off" (you hear your name)  "clock:on|off" (always-on clock)
  "light:on|off" (torch)  "screen:off" "screen:<seconds until it goes dark>"  "theme:0" (plain) "theme:1" (space)  "messages:clear"  "findphone"  "restart"  "poweroff" (only when clearly asked)
  "open:<home|today|messages|tools|quick|timer|stopwatch|alarm|calendar|reminders|pomodoro|breath|reps|level|light|route|music|toss|card|settings|style|voice|pair>"  shows that screen
- "face": how you feel saying it, one of ${FACES.joinToString(", ")}.
- "remember": a short note (Kazakh, at most 100 characters) if the owner told you something lasting about themselves, else "".
- Answer with one JSON object with the keys heard, face, line, action, remember, more.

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
        val (action, also) = Action.parseAll(o.optString("action"))
        if (line.isEmpty() && action !is Action.Look) return null
        return Answer(
            heard = clean(o.optString("heard")),
            face = o.optString("face").lowercase().takeIf { it in FACES } ?: "happy",
            line = line,
            action = action,
            remember = clean(o.optString("remember")).take(100),
            more = o.optString("more") == "true",
            also = also,
        )
    }
}
