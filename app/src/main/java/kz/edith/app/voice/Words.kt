// SPDX-License-Identifier: MIT
package kz.edith.app.voice

/** Writes a line the way it is said: numbers, times and signs as Kazakh words, foreign letters in Cyrillic. */
object Words {
    private val ONES = listOf("", "бір", "екі", "үш", "төрт", "бес", "алты", "жеті", "сегіз", "тоғыз")
    private val TENS = listOf("", "он", "жиырма", "отыз", "қырық", "елу", "алпыс", "жетпіс", "сексен", "тоқсан")

    fun number(n: Long): String {
        if (n == 0L) return "нөл"
        if (n < 0) return "минус " + number(-n)
        val out = ArrayList<String>()
        var v = n
        for ((size, name) in listOf(1_000_000_000L to "миллиард", 1_000_000L to "миллион", 1000L to "мың")) if (v >= size) {
            val k = v / size
            if (k > 1 || size > 1000) out += number(k)   // "мың", but "бір миллион"
            out += name
            v %= size
        }
        if (v >= 100) { if (v >= 200) out += ONES[(v / 100).toInt()]; out += "жүз"; v %= 100 }
        if (v >= 10) out += TENS[(v / 10).toInt()]
        if (v % 10 > 0) out += ONES[(v % 10).toInt()]
        return out.joinToString(" ")
    }

    private const val FRONT = "әеіөүэи"
    private const val BACK = "аоұыуя"
    private fun soft(w: String) = (w.lastOrNull { it in FRONT || it in BACK } ?: 'ы') in FRONT

    /** The ending written after a number ("14:30-де") belongs to the digits; said, it follows the last word. */
    private fun ending(word: String, e: String): String {
        val s = soft(word)
        val hard = word.last() in "пткқсшщчцхһфбвгд"
        val nasal = word.last() in "мнң"
        return word + when (e) {
            "да", "де", "та", "те" -> if (hard) (if (s) "те" else "та") else if (s) "де" else "да"
            "ға", "ге", "қа", "ке" -> if (hard) (if (s) "ке" else "қа") else if (s) "ге" else "ға"
            "дан", "ден", "тан", "тен", "нан", "нен" -> if (nasal) (if (s) "нен" else "нан") else if (hard) (if (s) "тен" else "тан") else if (s) "ден" else "дан"
            else -> e
        }
    }

    private val UNITS = mapOf("км" to "километр", "м" to "метр", "см" to "сантиметр", "мм" to "миллиметр", "кг" to "килограмм", "г" to "грамм", "л" to "литр",
        "мин" to "минут", "сек" to "секунд", "сағ" to "сағат", "тг" to "теңге", "₸" to "теңге", "$" to "доллар", "€" to "еуро", "₽" to "рубль", "%" to "пайыз",
        "млн" to "миллион", "млрд" to "миллиард", "°c" to "градус", "°" to "градус", "км/сағ" to "километр сағатына", "м/с" to "метр секундына")

    private const val END = "(?:\\s?[-–]\\s?(\\p{L}{2,3})(?![\\p{L}]))?"
    private val TIME = Regex("(?<![\\d.,])(\\d{1,2}):(\\d{2})(?::\\d{2})?(?!\\d)$END")
    private val DATE = Regex("(?<!\\d)(\\d{1,2})\\.(\\d{1,2})(?:\\.(\\d{4}))?(?![\\d.])(?=\\s|$|,|;|\\))")
    private val PHONE = Regex("\\+?\\d[\\d ()-]{8,}\\d")
    private val NUMBER = Regex("(?<![\\d\\p{L}])([-−+]?)(\\d{1,3}(?:[ \\u00A0]\\d{3})+|\\d+)(?:[.,](\\d{1,3}))?(?:\\s?(км/сағ|м/с|км|см|мм|кг|мин|сек|сағ|млн|млрд|тг|°[CcСс]|°|[₸$€₽%]|[мгл])(?!\\p{L})(?:\\.(?=\\s\\p{Ll}))?)?$END")
    private val MONTH = listOf("қаңтар", "ақпан", "наурыз", "сәуір", "мамыр", "маусым", "шілде", "тамыз", "қыркүйек", "қазан", "қараша", "желтоқсан")
    private val ORDER = mapOf("бір" to "бірінші", "екі" to "екінші", "үш" to "үшінші", "төрт" to "төртінші", "бес" to "бесінші", "алты" to "алтыншы", "жеті" to "жетінші",
        "сегіз" to "сегізінші", "тоғыз" to "тоғызыншы", "он" to "оныншы", "жиырма" to "жиырмасыншы", "отыз" to "отызыншы", "қырық" to "қырқыншы", "елу" to "елуінші",
        "алпыс" to "алпысыншы", "жетпіс" to "жетпісінші", "сексен" to "сексенінші", "тоқсан" to "тоқсаныншы", "жүз" to "жүзінші", "мың" to "мыңыншы")

    private fun nth(n: Long): String { val w = number(n); val last = w.substringAfterLast(' '); return w.dropLast(last.length) + (ORDER[last] ?: last) }

    private val LATIN = listOf("shch" to "щ", "sch" to "ш", "sh" to "ш", "ch" to "ч", "zh" to "ж", "kh" to "х", "ph" to "ф", "th" to "т", "oo" to "у", "ee" to "и", "ck" to "к", "qu" to "кв") +
        "abcdefghijklmnopqrstuvwxyz".map { it.toString() }.zip(listOf("а", "б", "к", "д", "е", "ф", "г", "х", "и", "дж", "к", "л", "м", "н", "о", "п", "к", "р", "с", "т", "у", "в", "в", "кс", "и", "з"))
    private val KNOWN = mapOf("google" to "гугл", "iphone" to "айфон", "youtube" to "ютуб", "whatsapp" to "уатсап", "telegram" to "телеграм", "instagram" to "инстаграм", "wi-fi" to "уайфай", "wifi" to "уайфай",
        "bluetooth" to "блютуз", "android" to "андроид", "ok" to "окей", "tiktok" to "тикток", "facebook" to "фейсбук", "chatgpt" to "чат джипити", "ai" to "эй ай")

    private fun cyrillic(w: String): String {
        var s = w.lowercase()
        KNOWN[s]?.let { return it }
        for ((a, b) in LATIN) s = s.replace(a, b)
        return s
    }

    fun forSpeech(text: String): String {
        var t = text.replace('\n', ' ')
        t = PHONE.replace(t) { m -> m.value.filter { it.isDigit() }.map { number(it.digitToInt().toLong()) }.joinToString(" ") }
        t = TIME.replace(t) { m ->
            val (h, min, e) = m.destructured
            if (h.toInt() > 24 || min.toInt() > 59) m.value.replace(':', ' ') else {
                val w = number(h.toLong()) + if (min.toInt() == 0) "" else (if (min.toInt() < 10) " нөл " else " ") + number(min.toLong())
                if (e.isEmpty()) w else ending(w, e.lowercase())
            }
        }
        t = DATE.replace(t) { m ->
            val (d, mo, y) = m.destructured
            if (d.toInt() !in 1..31 || mo.toInt() !in 1..12 || mo.length < 2) m.value
            else (if (y.isEmpty()) "" else nth(y.toLong()) + " жылғы ") + number(d.toLong()) + " " + MONTH[mo.toInt() - 1]
        }
        t = NUMBER.replace(t) { m ->
            val (sign, whole, part, unit, e) = m.destructured
            val n = whole.filter { it.isDigit() }
            // too long for a number: digit by digit
            var w = if (n.length > 12) n.map { number(it.digitToInt().toLong()) }.joinToString(" ") else number(n.toLong())
            if (part.isNotEmpty()) w += " бүтін " + number(part.toLong())
            if (sign == "-" || sign == "−") w = "минус $w"
            val u = UNITS[unit.lowercase().replace('с', 'c').let { if (it.startsWith("°")) "°" else unit.lowercase() }]
            if (u != null) w += " $u"
            when {
                e.isEmpty() -> w
                e.lowercase() in setOf("ші", "шы", "нші", "ншы", "інші", "ыншы") && u == null && part.isEmpty() && n.length <= 12 -> nth(n.toLong())
                else -> ending(w, e.lowercase())
            }
        }
        t = Regex("[A-Za-z]+(?:-[A-Za-z]+)?").replace(t) { cyrillic(it.value) }
        t = t.replace("№", " нөмір ").replace("&", " және ").replace("+", " плюс ").replace(Regex("[–—]"), ", ").replace('…', '.')
        // the voice knows Cyrillic and plain marks; anything else could only confuse it
        t = t.map { c -> if (c in 'а'..'я' || c in 'А'..'Я' || c in "ёЁәғқңөұүһіӘҒҚҢӨҰҮҺІ" || c.isDigit() || c in " .,!?-") c else ' ' }.joinToString("")
        return t.replace(Regex("\\s+"), " ").replace(Regex(" ([.,!?])"), "$1").replace(Regex("([.,!?])[.,]+"), "$1").trim().trimStart('.', ',', '!', '?', '-', ' ')
    }

    /** Sentences, so that the first can be heard while the next is made. */
    fun sentences(t: String): List<String> {
        val out = ArrayList<String>()
        for (s in t.split(Regex("(?<=[.!?])\\s+"))) if (s.any { it.isLetterOrDigit() }) {
            if (out.isNotEmpty() && out.last().length < 20) out[out.lastIndex] += " $s" else out += s
        }
        return out
    }
}
