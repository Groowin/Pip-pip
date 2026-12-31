// SPDX-License-Identifier: MIT
package kz.edith.app.ai

import kz.edith.app.Turned
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter

/**
 * Answers without the AI: finds what to do in the words themselves (Kazakh, and the plainest Russian). What it does
 * not understand becomes a web search.
 */
object Rules {
    /** texts: how the speech recogniser may have heard it, best first. weather: a sentence about now, or null. */
    fun answer(texts: List<String>, now: LocalDateTime, owner: String = "", before: Turned? = null, weather: () -> String? = { null }): Answer {
        val said = texts.map { it.trim() }.filter { it.isNotEmpty() }
        val asked = before != null && before.line.trimEnd().endsWith("?")
        for (t in said) {
            val alone = one(t, now, owner, weather)
            if (alone != null && !alone.more) return alone
            if (asked && before!!.line.endsWith("Атың кім?")) withoutName(words(t)).singleOrNull()?.let { w -> one("менің атым ${w.raw}", now, owner, weather)?.let { return it.copy(heard = t) } }
            // "Қай кезде?" - "Тоғызда": together with the question before it is a whole one
            if (asked && before!!.heard.isNotEmpty() && !isQuestion(t)) one(before.heard + " " + t, now, owner, weather)?.takeIf { !it.more }?.let { return it.copy(heard = t) }
            if (alone != null) return alone
        }
        // she spoke first and this answers her; a question of the owner's own does not
        if (asked && before!!.heard.isEmpty() && said.isNotEmpty() && !isQuestion(said[0])) return Answer(said[0], "happy", "Түсіндім. Керек болсам, айта сал.", null, "")
        val t = said.firstOrNull() ?: return Answer("", "surprised", "Естімей қалдым. Қайта айтшы.", null, "")
        val q = withoutName(words(t)).joinToString(" ") { it.raw }
        if (q.isEmpty()) return Answer(t, "happy", "Тыңдап тұрмын. Не істейін?", null, "", true)
        return Answer(t, "idle", "Бұған нақты жауап ЖИ кілтімен ғана шығады. Әзірге телефонда Google-дан аштым.", Action.Search(q), "")
    }

    /** Is it a question an encyclopedia may know, and not a wish? */
    fun isQuestion(t: String) = Regex("(^|\\s)(кім|не|қандай|қай|қайсы|қайда|қашан|қанша|неше|неге|қалай|деген|дегеніміз|кто|что|какой|какая|где|когда|сколько|почему)(\\s|\\?|$)", RegexOption.IGNORE_CASE).containsMatchIn(t.trim())

    private class Word(val raw: String) {
        val low = raw.lowercase()
        override fun toString() = raw

        /** One of these command words, in any plain ending; not a longer word or a name that begins alike (Шалқар, салат). */
        fun isOf(stems: Set<String>) = stems.any { low == it || (low.startsWith(it) && (it.length > 5 || low.drop(it.length) in TAILS)) }
    }

    private fun words(t: String) = t.split(Regex("\\s+")).map { it.trim { c -> !c.isLetterOrDigit() } }.filter { it.isNotEmpty() }.map(::Word)
    private fun withoutName(w: List<Word>) = w.dropWhile { it.low in NAME }

    private fun one(text: String, now: LocalDateTime, owner: String, weather: () -> String?): Answer? {
        val w = withoutName(words(text))
        if (w.isEmpty()) return null
        val low = w.joinToString(" ") { it.low }
        fun any(vararg starts: String) = w.any { x -> starts.any { x.low.startsWith(it) } }
        fun say(line: String, action: Action? = null, face: String = "happy") = Answer(text, face, line, action, "", line.endsWith("?") && action == null && face == "surprised")

        // reminder first: "дәрі ішуді еске сал" may hold any other word
        if (Regex("ес(ке|іме|іңе) (сал|түсір)").containsMatchIn(low) || any("напомни")) return remind(w, now, ::say)
        if (any("таймер", "засеки")) {
            val (s, _) = duration(w)
            return if (s in 1..12 * 3600) say("Таймер қойдым: ${spoken(s)}.", Action.OnEdith("timer:$s")) else say("Неше минутқа қояйын?", face = "surprised")
        }
        if (any("оят", "будильник", "разбуди", "қоңырауық")) {
            val c = clock(w) ?: return say("Сағат нешеге қояйын?", face = "surprised")
            return say("%02d:%02d-ге оятқыш қойдым.".format(c.h, c.m), Action.OnEdith("alarm:%02d:%02d".format(c.h, c.m)))
        }
        if (any("қоңырау", "звон", "позвони", "набери") || Regex("(телефон|звонок) (соқ|шал|жаса)").containsMatchIn(low)) {
            val who = named(w, CALL) ?: return say("Кімге қоңырау шалайын?", face = "surprised")
            return say("$who: қоңырау терезесін аштым.", Action.Call(who))
        }
        if (any("маршрут", "навигатор", "апар", "доехать", "поехали", "проложи") || Regex("жол(ды)? (көрсет|сал|тап|тауып|аш)|қалай (бар|жет)|барар жол").containsMatchIn(low)) {
            if (w.any { x -> x.low.startsWith("тоқтат") || x.low.startsWith("өшір") || x.low == "керек" && "керек емес" in low || x.low == "стоп" }) return say("Маршрутты тоқтаттым.", Action.RouteOff)
            val walk = if (any("жаяу", "пешком")) true else if (any("көлік", "машина")) false else null
            val to = named(w.filter { x -> WAY_HOW.none { x.low.startsWith(it) } }, ROUTE) ?: return say("Қайда барамыз?", face = "surprised")
            return say("Кеттік: $to.", Action.Route(to, walk))
        }
        Regex("(?:осы жер|мына жер|бұл жер|бұл)(?:ді|ні)? (?:менің )?(үй|жұмыс)(?:(?:ім|ым|імнің|ымның)(?: деп.*)?| деп.*)$").find(low)?.let { m ->
            return say("Есімде: осы жер ${if (m.groupValues[1] == "үй") "үйің" else "жұмысың"}.", Action.Here(m.groupValues[1]))
        }
        media(w, low)?.let { return say(it.first, it.second) }
        self(w, low)?.let { (line, does) -> return say(line, Action.OnEdith(does)) }
        if (any("погод") || "ауа рай" in low) return say(weather() ?: "Ауа райы үшін қосымшаға қалаңды жаз.")
        if (Regex("сағат (неше|қанша)|уақыт (қанша|неше)|который час|сколько времени").containsMatchIn(low))
            return say("Сағат ${now.format(DateTimeFormatter.ofPattern("HH:mm"))}.")
        if (Regex("(қай|қандай|нешесі|какой|какое).*(күн|день|число)|бүгін неше|күн қанша|бүгін нешесі").containsMatchIn(low))
            return say("Бүгін ${now.dayOfMonth} ${MONTH[now.monthValue - 1]}, ${DAY[now.dayOfWeek.value - 1]}.")
        Regex("(менің )?(атым|есімім) (кім|қалай|не)|меня зовут как|как меня зовут").find(low)?.let {
            return if (owner.isBlank()) say("Әлі білмеймін. Атың кім?", face = "surprised") else say("Сенің атың $owner.")
        }
        // "Атың кім?" - "Алмас"
        Regex("(?:менің )?(?:атым|есімім|меня зовут) (\\p{L}+)$").find(low)?.let { m ->
            val name = m.groupValues[1].replaceFirstChar { it.uppercase() }
            return say("Танысқаныма қуаныштымын, $name!", Action.Name(name), "love")
        }
        if (w.size <= 3) when {
            any("сәлем", "салем", "привет") -> return say("Сәлем! Не көмек керек?")
            any("рахмет", "рақмет", "спасибо") -> return say("Әрқашан көмектесемін!", face = "love")
            "атың кім" in low || any("кімсің") -> return say("Мен Эдитпін, сенің көмекшіңмін.")
        }
        // "Гуглдан іздеп бер: ..."
        if (any("ізде", "найди", "гугл")) {
            val q = w.filter { x -> !x.isOf(SEARCH) && x.low !in FILL }.joinToString(" ")
            if (q.isNotEmpty()) return say("Google-дан аштым. Телефонды қара.", Action.Search(q))
        }
        return null
    }

    // --- reminders ---

    private fun remind(w: List<Word>, now: LocalDateTime, say: (String, Action?, String) -> Answer): Answer {
        val (after, spent) = duration(w)
        val later = w.withIndex().filter { (_, x) -> x.low.startsWith("кейін") || x.low == "соң" || x.low == "через" }.map { it.index }
        val c = clock(w)
        val days = when {
            w.any { it.low.startsWith("бүрсігүн") || it.low == "послезавтра" } -> 2L
            w.any { it.low.startsWith("ертең") || it.low == "завтра" } -> 1L
            else -> 0L
        }
        val used = HashSet<Int>()
        val at = when {
            after > 0 && later.isNotEmpty() -> { used += spent; used += later; now.plusSeconds(after.toLong()) }
            c != null -> {
                used += c.used
                var t = now.toLocalDate().plusDays(days).atTime(c.h, c.m)
                // "бүгін бесте" said at two o'clock is five in the afternoon
                if (days == 0L && !t.isAfter(now)) t = if (!c.sure && c.h < 12 && t.plusHours(12).isAfter(now)) t.plusHours(12) else t.plusDays(1)
                t
            }
            else -> return say("Қай кезде еске салайын?", null, "surprised")
        }
        val what = w.filterIndexed { i, x -> i !in used && x.low !in FILL && !x.isOf(REMIND) }.joinToString(" ")
            .let { if (it.endsWith("уді") || it.endsWith("уды")) it.dropLast(2) else it }.replaceFirstChar { it.uppercase() }.ifEmpty { "Еске салу" }
        val day = when (java.time.temporal.ChronoUnit.DAYS.between(now.toLocalDate(), at.toLocalDate())) { 0L -> "Бүгін"; 1L -> "Ертең"; else -> "${at.dayOfMonth} ${MONTH[at.monthValue - 1]}" }
        return say("$day ${at.format(DateTimeFormatter.ofPattern("HH:mm"))}-де еске саламын: $what.", Action.Reminder(at.format(DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm")), what), "happy")
    }

    // --- numbers and time ---

    /** "5", "5-ке", "отыз", "бесте". */
    private fun number(x: Word): Int? {
        Regex("^(\\d{1,4})(\\D.*)?$").find(x.low)?.let { m -> return if (m.groupValues[2].startsWith(":") || m.groupValues[2].startsWith(".")) null else m.groupValues[1].toInt() }
        return NUMBERS.firstOrNull { (n, _) -> x.low == n || (x.low.startsWith(n) && x.low.drop(n.length) in ENDINGS) }?.second
    }

    /** A number at i, perhaps of two words ("отыз бес"): its value and how many words it took. */
    private fun number(w: List<Word>, i: Int): Pair<Int, Int>? {
        val a = number(w.getOrNull(i) ?: return null) ?: return null
        val b = w.getOrNull(i + 1)?.takeIf { !it.low[0].isDigit() }?.let(::number)
        return if (!w[i].low[0].isDigit() && a >= 10 && a % 10 == 0 && b != null && b in 1..9) a + b to 2 else a to 1
    }

    /** All "10 минут", "бір жарым сағат", "жарты сағат" together, in seconds, and which words they were. */
    private fun duration(w: List<Word>): Pair<Int, Set<Int>> {
        fun unit(x: Word?) = when {
            x == null -> 0
            x.low.startsWith("секунд") -> 1
            x.low.startsWith("минут") || x.low == "мин" -> 60
            x.low.startsWith("сағат") || x.low == "час" || x.low == "часа" || x.low == "часов" -> 3600
            else -> 0
        }
        var sum = 0
        val used = HashSet<Int>()
        var i = 0
        while (i < w.size) {
            if (w[i].low == "жарты" || w[i].low == "полчаса") {
                val u = if (w[i].low == "полчаса") 3600 else unit(w.getOrNull(i + 1))
                if (u > 0) { sum += u / 2; used += i; if (w[i].low == "жарты") used += ++i }
            } else number(w, i)?.let { (n, k) ->
                val half = w.getOrNull(i + k)?.low == "жарым"
                val at = i + k + if (half) 1 else 0
                val u = unit(w.getOrNull(at))
                if (u > 0) { sum += n * u + if (half) u / 2 else 0; used += i..at; i = at }
            }
            i++
        }
        return sum to used
    }

    /** sure: the half of the day was said or is plain from the hour. */
    private class Clock(val h: Int, val m: Int, val sure: Boolean, val used: Set<Int>)

    private fun clock(w: List<Word>): Clock? {
        val used = HashSet<Int>()
        var h = -1
        var m = 0
        val evening = w.indices.filter { w[it].low.startsWith("кеш") || w[it].low == "вечера" } +
            w.indices.filter { w[it].low == "түстен" && w.getOrNull(it + 1)?.low?.startsWith("кейін") == true }.flatMap { listOf(it, it + 1) }
        val morning = w.indices.filter { w[it].low.startsWith("таң") || w[it].low == "утра" || w[it].low.startsWith("ертеңгі") }
        val night = w.indices.filter { w[it].low.startsWith("түнгі") || w[it].low == "ночи" }
        w.forEachIndexed { i, x ->
            if (h < 0) Regex("^(\\d{1,2})[:.](\\d{2})(\\D.*)?$").find(x.low)?.let { h = it.groupValues[1].toInt(); m = it.groupValues[2].toInt(); used += i }
        }
        if (h < 0) for (i in w.indices) {
            // "сағат 7 30-да", "сағат жеті жарымда"
            if (!w[i].low.startsWith("сағат")) continue
            val (a, k) = number(w, i + 1) ?: continue
            h = a; used += i..i + k
            val next = i + 1 + k
            if (w.getOrNull(next)?.low?.startsWith("жарым") == true) { m = 30; used += next }
            else number(w, next)?.let { (b, n) ->
                // "7 30-да", "7 30 минутта"; another number after the hour belongs to what is to be done
                val unit = w.getOrNull(next + n)?.low?.startsWith("мин") == true
                if (b in 1..59 && (unit || next + n == w.size || AT.any { w[next + n - 1].low.endsWith(it) })) { m = b; used += next until next + n + if (unit) 1 else 0 }
            }
            break
        }
        if (h < 0) for (i in w.indices) {
            // "тоғызда", "9-ға", "жеті жарымда", "в 9 часов"
            val (a, k) = number(w, i) ?: continue
            val last = w[i + k - 1].low
            val half = w.getOrNull(i + k)?.low?.startsWith("жарым") == true
            val ended = AT.any { last.endsWith(it) } || (i > 0 && w[i - 1].low in setOf("в", "на"))
            if (!half && !ended) continue
            h = a; if (half) m = 30
            used += i until i + k + if (half) 1 else 0
            if (i > 0 && w[i - 1].low in setOf("в", "на")) used += i - 1
            break
        }
        if (h !in 0..24 || m > 59) return null
        if (h == 24) h = 0
        if (evening.isNotEmpty() && h < 12) h += 12
        if (night.isNotEmpty()) h = when (h) { 12 -> 0; in 9..11 -> h + 12; else -> h }
        used += evening + morning + night
        return Clock(h, m, evening.isNotEmpty() || morning.isNotEmpty() || night.isNotEmpty() || h > 12, used)
    }

    private fun spoken(s: Int) = listOf(s / 3600 to "сағат", s % 3600 / 60 to "минут", s % 60 to "секунд").filter { it.first > 0 }.joinToString(" ") { "${it.first} ${it.second}" }

    // --- Edith herself: the commands of firmware/main/core/devcmd.h ---

    private fun self(w: List<Word>, low: String): Pair<String, String>? {
        fun has(vararg starts: String) = w.any { x -> starts.any { x.low.startsWith(it) } }
        val off = has("өшір", "сөндір", "алып таста", "выключи", "отключи", "тоқтат", "жап")
        val on = has("қос", "жақ", "жағ", "аш", "көрсет", "бас", "включи", "открой", "покажи", "қой")
        val up = has("көтер", "қатты", "жарығырақ", "жарығыра", "көбейт", "үлкейт", "громче", "ярче", "арттыр")
        val down = has("түсір", "ақырын", "бәсең", "азайт", "кішірейт", "төменде", "тише", "темнее", "күңгірт")
        val n = w.indices.firstNotNullOfOrNull { number(w, it)?.first }?.takeIf { it in 0..100 }
        fun level(word: String, name: String) = when {
            n != null -> "$name: $n." to "$word:${if (word == "brightness") maxOf(n, 10) else n}"
            up -> "$name көтерілді." to "$word:up"
            down -> "$name түсірілді." to "$word:down"
            else -> null
        }
        if (has("телефон") && has("тап", "қайда", "найди", "ізде")) return "Телефонды шырылдатып жатырмын." to "findphone"
        if (has("фонар", "қолшам") || "шамды" in low || low == "шам") return if (off) "Шам өшті." to "light:off" else "Шам жанды." to "light:on"
        if (has("экран") && off) return "Экранды сөндірдім." to "screen:off"
        if (has("жарық", "экран", "яркость")) level("brightness", "Жарық")?.let { return it }
        if (has("дыбыс", "дауыс", "громкость", "звук")) {
            level("volume", "Дыбыс")?.let { return it }
            if (off) return "Дыбысты өшірдім." to "sound:off"
            if (on) return "Дыбысты қостым." to "sound:on"
        }
        if (has("секундомер")) return if (has("тоқтат", "стоп")) "Секундомер тоқтады." to "stopwatch:stop" else "Секундомер кетті." to "stopwatch:start;open:stopwatch"
        if (has("помодоро", "фокус")) return if (off) "Фокус тоқтады." to "pomodoro:stop" else "Фокус басталды: жиырма бес минут." to "pomodoro;open:pomodoro"
        if (has("стил", "тақырып", "тема")) return if (has("ғарыш", "космос")) "Ғарыш стилі." to "theme:1" else if (has("таза", "кәдімгі", "қарапайым", "обычн")) "Таза стиль." to "theme:0" else "Стильді таңда." to "open:style"
        if (has("су") && has("ішт")) return "Жарайсың! Суды жаздым." to "water"
        if (has("хабарлама", "сообщени") && has("өшір", "тазала", "удали")) return "Хабарламаларды тазаладым." to "messages:clear"
        if (on || w.size <= 2) for ((word, page) in PAGES) if (has(word)) return "Аштым." to "open:$page"
        return null
    }

    private val PAGES = listOf("хабарлама" to "messages", "күнтізбе" to "calendar", "баптау" to "settings", "настройк" to "settings", "құрал" to "tools", "тыныс" to "breath",
        "жаттығу" to "reps", "деңгей" to "level", "визитка" to "card", "жеребе" to "toss", "басты" to "home", "еске" to "reminders")

    // --- names and places ---

    /** What is left without the command's own words: "Анама қоңырау шал" is "Анам". */
    private fun named(w: List<Word>, command: Set<String>): String? {
        val i = w.indexOfFirst { it.isOf(command) }
        val rest = w.withIndex().filter { (_, x) -> x.low !in FILL && !x.isOf(command) }
        if (rest.isEmpty()) return null
        val s = rest.joinToString(" ") { it.value.raw }
        // the ending "-ға" belongs to a name said before the command
        return (if (rest.last().index < i) toWhom(s) else s).replaceFirstChar { it.uppercase() }
    }

    /** Takes off the Kazakh ending of "to": Асқарға, Абай көшесіне, анама. */
    fun toWhom(s: String): String {
        val l = s.lowercase()
        if (s.length < 4) return s
        val before = l[l.length - 3]
        return when {
            l.endsWith("ға") || l.endsWith("ге") || l.endsWith("қа") || l.endsWith("ке") -> s.dropLast(2)
            (l.endsWith("на") || l.endsWith("не")) && before in "ыі" -> s.dropLast(2)
            l.endsWith("ма") || l.endsWith("ме") -> if (l.substringAfterLast(' ') in FAMILY) s.dropLast(1) else s
            else -> s
        }
    }

    // --- music ---

    private fun media(w: List<Word>, low: String): Pair<String, Action>? {
        val music = w.any { it.isOf(MUSIC) && it.low != "әнші" }
        val play = w.any { it.isOf(PLAY) }
        val short = w.size <= 3
        if ((music || short) && w.any { x -> x.low.startsWith("тоқтат") || x.low == "пауза" || x.low == "стоп" }) return "Тоқтаттым." to Action.Player("pause")
        if ((music || short) && w.any { x -> x.low.startsWith("келесі") || x.low.startsWith("следующ") }) return "Келесі ән." to Action.Player("next")
        if (music && w.any { x -> x.low.startsWith("алдыңғы") || x.low.startsWith("предыдущ") }) return "Алдыңғы ән." to Action.Player("previous")
        if (!play || !(music || "включи" in low || "ойнат" in low)) return null
        val phone = w.any { it.low.startsWith("телефон") }
        val what = w.filter { x -> x.low !in FILL && !x.isOf(MUSIC) && !x.isOf(PLAY) && !x.low.startsWith("телефон") }.joinToString(" ")
        return if (what.isEmpty()) "Музыка қосамын." to Action.Player("play") else "Қосамын: $what." to Action.Music(what, phone)
    }

    private val NAME = setOf("эдит", "едіт", "эдід", "едит", "әдит", "edith", "эй")
    private val FILL = setOf("маған", "мені", "өтінем", "өтінемін", "бер", "берші", "қойшы", "қой", "керек", "дейін", "де", "деп", "үшін", "бір", "пожалуйста", "мне", "меня",
        "до", "в", "на", "к", "как", "по", "сағат", "сағатта", "бүгін", "сегодня", "ертең", "завтра", "бүрсігүні", "послезавтра", "эдит", "дегенді", "деген")
    private val REMIND = setOf("еске", "есіме", "есіңе", "сал", "түсір", "напомни")
    private val CALL = setOf("қоңырау", "звонда", "звонок", "позвони", "набери", "шал", "соқ", "жаса", "телефон")
    private val ROUTE = setOf("маршрут", "навигатор", "апар", "доехать", "поехали", "проложи", "жол", "көрсет", "сал", "тап", "тауып", "аш", "қалай", "жетем", "жетуге",
        "құр", "картадан", "картаны", "барам", "барар", "барсам", "баруға", "барайық")
    private val WAY_HOW = listOf("жаяу", "пешком", "көлікпен", "машинамен", "на машине")
    private val SEARCH = setOf("ізде", "найди", "гугл", "google", "интернет", "гуглдан", "google-дан")
    private val MUSIC = setOf("ән", "музыка", "музыку", "песню", "песни")
    private val PLAY = setOf("қой", "қос", "ойнат", "включи", "поставь", "тыңда")
    private val TAILS = setOf("шы", "ші", "сана", "сене", "саңшы", "ыңыз", "іңіз", "ңыз", "ңіз", "йық", "йік", "айық", "ейік", "ып", "іп", "п", "у", "ды", "ді", "ты", "ті",
        "ға", "ге", "қа", "ке", "ын", "ін", "ны", "ні", "дан", "ден", "тан", "тен", "те")
    private val FAMILY = setOf("анама", "әкеме", "апама", "ағама", "әжеме", "атама", "ініме", "мамама", "папама", "көкеме", "қызыма", "ұлыма", "әйеліме", "күйеуіме", "досыма", "әпкеме", "сіңліме")
    private val AT = listOf("да", "де", "та", "те", "ға", "ге", "қа", "ке")
    private val ENDINGS = setOf("да", "де", "та", "те", "ға", "ге", "қа", "ке", "дан", "ден", "тан", "тен", "нан", "нен", "дегі")
    private val NUMBERS = listOf("бір" to 1, "екі" to 2, "үш" to 3, "төрт" to 4, "бес" to 5, "алты" to 6, "жеті" to 7, "сегіз" to 8, "тоғыз" to 9, "он" to 10,
        "жиырма" to 20, "отыз" to 30, "қырық" to 40, "елу" to 50, "алпыс" to 60, "жетпіс" to 70, "сексен" to 80, "тоқсан" to 90,
        "один" to 1, "одну" to 1, "две" to 2, "два" to 2, "три" to 3, "четыре" to 4, "пять" to 5, "десять" to 10, "пятнадцать" to 15, "двадцать" to 20, "тридцать" to 30)
    private val MONTH = listOf("қаңтар", "ақпан", "наурыз", "сәуір", "мамыр", "маусым", "шілде", "тамыз", "қыркүйек", "қазан", "қараша", "желтоқсан")
    private val DAY = listOf("дүйсенбі", "сейсенбі", "сәрсенбі", "бейсенбі", "жұма", "сенбі", "жексенбі")
}
