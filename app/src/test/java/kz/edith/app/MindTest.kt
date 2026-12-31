package kz.edith.app

import kz.edith.app.ai.*
import kz.edith.app.phone.Nav
import kz.edith.app.phone.Turn
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class MindTest {
    @Test fun actions() {
        assertEquals(Action.OnEdith("timer:300"), Action.parse("timer:300"))
        assertEquals(Action.OnEdith("remind:water:60"), Action.parse(" Remind:Water:60 "))
        assertNull(Action.parse("timer:999999")); assertNull(Action.parse("alarm:25:00")); assertNull(Action.parse("format:c"))
        assertNull(Action.parse("route:")); assertNull(Action.parse(""))
        assertEquals(Action.Route("Алматы, Абай 10"), Action.parse("route:Алматы, Абай 10")); assertEquals(Action.Route("Арбат", true), Action.parse("route:Арбат|walk"))
        assertEquals(Action.RouteOff, Action.parse("route:off")); assertEquals(Action.Here("үй"), Action.parse("here:Үй"))
        assertEquals(Action.Music("Jingle Bells", true), Action.parse("music:Jingle Bells|phone")); assertEquals(Action.Music("Jingle Bells"), Action.parse("music:Jingle Bells"))
        assertEquals(Action.Call("Мама"), Action.parse("call:Мама"))
        assertEquals(Action.Reminder("2027-01-02T09:30", "Дәрі ішу"), Action.parse("reminder:2027-01-02T09:30|Дәрі ішу"))
        assertNull(Action.parse("reminder:ертең|Дәрі"))
    }

    @Test fun readsAnswers() {
        val a = Mind.parse("```json\n{\"heard\":\"Арбатқа апар\",\"face\":\"HAPPY\",\"line\":\"Кеттік! 🚗\",\"action\":\"route:Арбат, Алматы\",\"remember\":\"\"}\n```")!!
        assertEquals("Кеттік!", a.line); assertEquals("happy", a.face); assertEquals(Action.Route("Арбат, Алматы"), a.action)
        assertEquals("happy", Mind.parse("{\"face\":\"evil\",\"line\":\"Иә\"}")!!.face)
        assertNull(Mind.parse("{\"line\":\"\"}")); assertNull(Mind.parse("{broken")); assertNull(Mind.parse("  "))
        assertEquals("Жай ғана сөз", Mind.parse("Жай ғана сөз")!!.line)
        val long = Mind.parse("{\"line\":\"${"Қысқа сөйлем осы. ".repeat(30)}\"}")!!.line
        assertTrue(long.length in 400..481 && long.toByteArray().size <= 900 && long.endsWith("."))
    }

    @Test fun promptHoldsTheEssentials() {
        val p = Mind.system("{\"name\":\"Эдит\",\"species\":\"fox\"}", listOf("Аты Алмас"), "2026-12-31 10:00, Thursday")
        assertTrue(p.contains("witty") && p.contains("Аты Алмас") && p.contains("2026-12-31") && p.contains("route:"))
        assertTrue(Mind.system("garbage", emptyList(), "").contains("Эдит"))
    }

    @Test fun turns() {
        assertEquals(Turn("150 m", "Abay Ave", "11:55 AM"), Nav.parse("150 m", "Abay Ave", "13 min · 4.6 km · 11:55 AM"))
        assertEquals(Turn("1,2 км", "Абай даңғылына қарай", "11:55"), Nav.parse("1,2 км", "Абай даңғылына қарай", "13 мин · 4,6 км · 11:55"))
        assertEquals(Turn("300 м", "Сатпаев көшесі", ""), Nav.parse("300 м - Сатпаев көшесі", "", ""))
        assertEquals("Солға бұрыл", Nav.parse("Солға бұрыл", "200 м", "5 мин · 12:10")!!.street)
        assertEquals("200 м", Nav.parse("Солға бұрыл", "200 м", "5 мин · 12:10")!!.distance)
        assertNull(Nav.parse("Rerouting...", "", "")); assertNull(Nav.parse("Rate your trip", "Tap to rate", ""))
        assertEquals("", Nav.parse("3 мин қалды", "", "12:10")!!.distance)
    }

    @Test fun packsArrows() {
        val px = IntArray(Nav.ICON * Nav.ICON); px[0] = 255; px[1] = 90; px[5] = 255
        val b = Nav.pack(px)
        assertEquals(484, b.size); assertEquals(0xD0, b[0].toInt() and 0xFF); assertEquals(0x30, b[1].toInt() and 0xFF)
    }

    @Test fun oneAnswerDoesSeveralThings() {
        val a = Mind.parse("{\"line\":\"Қостым.\",\"action\":\"music:Jingle Bells; volume:60;open:music;format:c\"}")!!
        assertEquals(Action.Music("Jingle Bells"), a.action); assertEquals("volume:60;open:music", a.onEdith)
        val b = Mind.parse("{\"line\":\"Дайын.\",\"action\":\"theme:1;brightness:up;alarm:07:30:weekdays\"}")!!
        assertEquals("theme:1;brightness:up;alarm:07:30:weekdays", b.onEdith)
        val many = Mind.parse("{\"line\":\"Иә\",\"action\":\"${"open:music;".repeat(40)}\"}")!!
        assertTrue(many.onEdith.length <= 159)
    }

    /** The same words as in firmware/main/core/devcmd.c: what the app lets through, Edith understands. */
    @Test fun knowsEveryCommandOfEdith() {
        for (c in listOf("timer:pause", "timer:stop", "timer:86400", "alarm:7:05", "alarm:off", "alarm:9:00:weekend", "stopwatch:start", "pomodoro", "pomodoro:stop", "remind:stand:0", "bedtime:23:30", "bedtime:off",
            "water", "volume:0", "volume:100", "volume:up", "brightness:down", "sound:off", "quiet:on", "listen:off", "clock:on", "light:on", "screen:off", "screen:30", "theme:0", "goal:8000", "findphone", "messages:clear",
            "restart", "poweroff", "open:route", "open:tools", "open:stopwatch")) assertEquals(c, Action.OnEdith(c), Action.parse(c))
        for (c in listOf("volume:101", "theme:2", "open:shell", "goal:10", "screen:300", "feed", "sleep", "restart:now")) assertNull(c, Action.parse(c))
    }

    @Test fun aPromiseIsNotAnAnswer() {
        for (s in listOf("Қазір гуглдан қараймын.", "Іздеп жатырмын.", "Қазір іздеп көрейін", "Бір минут, тексеремін.")) assertTrue(s, Mind.isPromise(s))
        for (s in listOf("Телескопты 1608 жылы Ганс Липперсгей ойлап тапты.", "Дүкен тоғызда ашылады.", "Кеттік!", "Мен жақсымын, өзің қалайсың?", "Галилей аспанға қарады.")) assertFalse(s, Mind.isPromise(s))
    }

    @Test fun theEncyclopediaIsReadShortly() {
        val raw = """{"query":{"pages":[{"index":2,"title":"Ай","extract":"Ай — Жердің жалғыз табиғи серігі, ол туралы көп жазылған мақала."},{"index":1,"title":"Телескоп","extract":"Телескоп (грек. tele) — алыстағы денелерді бақылайтын құрал.\nАлғашқы телескопты 1608 жылы Ганс Липперсгей жасады. Үшінші сөйлем бұл жерде тұр."}]}}"""
        val asked = ArrayList<String>()
        val w = Wiki { u, _ -> asked += u; if ("//kk." in u) "{}" else raw }
        val p = w.find("Телескопты кім ойлап тапты?", System.currentTimeMillis() + 9000)
        assertEquals("Телескоп", p[0].title); assertEquals(2, asked.size)
        assertEquals("Телескопты", Wiki.words("Эдит, телескопты кім ойлап тапты?".replaceFirst("т", "Т")).replaceFirstChar { it.uppercase() })
        assertEquals("Телескоп — алыстағы денелерді бақылайтын құрал. Алғашқы телескопты 1608 жылы Ганс Липперсгей жасады.", Wiki.brief(p[0]))
        assertTrue(Wiki { _, _ -> throw java.io.IOException("x") }.find("Телескоп", System.currentTimeMillis() + 9000).isEmpty())
    }
}
