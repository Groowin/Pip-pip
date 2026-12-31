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
        assertEquals(Action.Route("Алматы, Абай 10"), Action.parse("route:Алматы, Абай 10"))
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
}
