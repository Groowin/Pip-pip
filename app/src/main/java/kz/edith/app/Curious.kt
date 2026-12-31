// SPDX-License-Identifier: MIT
package kz.edith.app

import android.Manifest
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.CalendarContract
import android.content.ContentUris
import kz.edith.app.link.ToEdith
import kz.edith.app.phone.has
import java.time.LocalDateTime

/** When Edith may speak first, and what she asks when there is no AI to think of something. */
object Curious {
    private const val HOUR = 3600_000L

    /** asks: 0 never, 1 now and then, 2 often. last: when she asked last; talked: when anything was said. */
    fun due(asks: Int, hour: Int, now: Long, last: Long, talked: Long): Boolean {
        if (asks == 0 || hour !in 9..20) return false
        val gap = if (asks == 2) 2 * HOUR else 5 * HOUR
        return now - last >= gap && now - talked >= HOUR / 2
    }

    fun prompt(name: String) = """
You speak first now: nobody asked you anything. Say one short, warm line with ONE question to your owner${if (name.isBlank()) "" else " ($name)"} that is worth answering: about their day, plans, mood, health, studies or work, something they told you before, or a curious fact with a question about it. Fit it to the time of day. Do not repeat a question from the talk before, do not offer a list of things you can do. "heard" and "action" are "", "more" is true.
""".trim()

    private val MORNING = listOf("Қайырлы таң! Бүгінгі ең маңызды ісің қандай?", "Бүгін қандай жоспарың бар?", "Жақсы ұйықтадың ба?", "Таңғы ас іштің бе?")
    private val DAY = listOf("Қалайсың? Шаршаған жоқсың ба?", "Соңғы сағатта су іштің бе?", "Бүгін қандай жаңалық болды?", "Кішкене үзіліс жасап, тыныс алайық па?", "Бүгін не үйрендің?",
        "Түстен кейінгі жоспарың қандай?", "Көңіл күйің қалай?", "Саған қандай ән қосып берейін?")
    private val EVENING = listOf("Күнің қалай өтті?", "Бүгінгі ең жақсы сәтің қандай болды?", "Ертеңге еске салатын ісің бар ма?", "Бүгін демалдың ба?", "Ертең нешеде тұрасың?")

    fun plain(hour: Int, before: List<String>, pick: Int): String {
        val all = if (hour < 12) MORNING else if (hour < 18) DAY else EVENING
        val fresh = all.filter { it !in before }.ifEmpty { all }
        return fresh[Math.floorMod(pick, fresh.size)]
    }
}

/** A meeting with a place in the calendar: the way there is prepared in time. Its title and place stay on the phone. */
object Trips {
    class Trip(val id: Long, val at: Long, val title: String, val place: String)

    /** The next event with a place that begins in 30 to 75 minutes. */
    fun next(c: Context, now: Long): Trip? {
        if (!c.has(Manifest.permission.READ_CALENDAR)) return null
        val u = CalendarContract.Instances.CONTENT_URI.buildUpon()
        ContentUris.appendId(u, now + 30 * 60_000)
        ContentUris.appendId(u, now + 75 * 60_000)
        return runCatching {
            c.contentResolver.query(u.build(), arrayOf(CalendarContract.Instances.EVENT_ID, CalendarContract.Instances.BEGIN, CalendarContract.Instances.TITLE, CalendarContract.Instances.EVENT_LOCATION),
                "${CalendarContract.Instances.VISIBLE} = 1 AND ${CalendarContract.Instances.ALL_DAY} = 0", null, "${CalendarContract.Instances.BEGIN} ASC")?.use { q ->
                while (q.moveToNext()) {
                    val place = q.getString(3).orEmpty().trim()
                    val at = q.getLong(1)
                    if (at >= now + 30 * 60_000 && isPlace(place)) return Trip(q.getLong(0) * 31 + at / 1000, at, q.getString(2).orEmpty(), place)
                }
                null
            }
        }.getOrNull()
    }

    /** A link to a video call is not a place to drive to. */
    fun isPlace(s: String) = s.length > 2 && "://" !in s && !Regex("(?i)(zoom|meet\\.google|teams|онлайн|online|skype)").containsMatchIn(s)

    fun line(t: Trip, now: Long) = "${(t.at - now + 30_000) / 60_000} минуттан кейін: ${t.title.ifBlank { "кездесу" }}. Маршрутын дайындадым, телефоннан аш."
}
