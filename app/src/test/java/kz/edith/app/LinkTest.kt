package kz.edith.app

import kz.edith.app.link.*
import kz.edith.app.phone.Flat
import kz.edith.app.phone.Road
import kz.edith.app.phone.Streets
import kz.edith.app.phone.Way
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class LinkTest {
    private fun block(tag: Int, vararg b: Int) = byteArrayOf(0, 0, 0, tag.toByte()) + b.map { it.toByte() }.toByteArray()

    /** The same block as tests/test_adpcm.c prints. */
    @Test fun decodesWhatTheFirmwareEncodes() {
        val b = block(7, 0x70, 0x77, 0xf7, 0xff)
        assertArrayEquals(shortArrayOf(0, 11, 41, 104, 240, -53, -684, -2041), Adpcm.decode(b))
        assertEquals(7, Adpcm.tag(b))
        assertNull(Adpcm.decode(byteArrayOf(0, 0, 0, 0)))
        assertNull(Adpcm.decode(byteArrayOf(0, 0, 89, 0, 1)))
    }

    @Test fun lostBlocksBecomeSilence() {
        val c = VoiceClip()
        c.add(block(0, 0x70, 0x77)); c.add(block(3, 0x70, 0x77))
        assertEquals(16, c.samples)
        val w = c.wav()
        assertEquals(44 + 32, w.size)
        assertEquals("RIFF", String(w, 0, 4)); assertEquals("data", String(w, 36, 4))
        assertEquals(32, w[40].toInt())
        assertEquals(1, w.slice(44 + 8 until 44 + 24).chunked(2).toSet().size)   // one even level
    }

    @Test fun readsLinesInAnyPieces() {
        val got = mutableListOf<String>()
        val r = LineReader { got += it }
        val all = "\r\n{\"t\":\"ver\",\"fw\":\"2.2.0\",\"hw\":\"Edith\"}\r\n\r\n{\"t\":\"voice\",\"n\":\"end\",\"samples\":9600,\"st\":{\"name\":\"Әже\"}}\r\n".toByteArray()
        all.toList().chunked(5).forEach { r.feed(it.toByteArray()) }
        assertEquals(2, got.size)
        assertEquals(FromEdith.Version("2.2.0"), FromEdith.parse(got[0]))
        val end = FromEdith.parse(got[1]) as FromEdith.VoiceEnd
        assertEquals(9600, end.samples); assertTrue(end.state.contains("Әже"))
        assertNull(FromEdith.parse("{broken")); assertNull(FromEdith.parse("{\"t\":\"info\"}"))
        assertEquals(FromEdith.CalendarIds(listOf(12L, -3L)), FromEdith.parse("{\"t\":\"force_calendar_sync\",\"ids\":[12,-3]}"))
        assertEquals(FromEdith.Dismiss(5), FromEdith.parse("{\"t\":\"notify\",\"n\":\"dismiss\",\"id\":5}"))
        assertEquals(FromEdith.FindPhone(true), FromEdith.parse("{\"t\":\"findPhone\",\"n\":true}"))
    }

    @Test fun cutsOnWholeLetters() {
        assertEquals("ә", "әә".fit(3)); assertEquals("", "😀".fit(3)); assertEquals("abc", "abc".fit(3))
    }

    /** Every kind of line, for tests/app_lines.c: the firmware's own parser must understand them. */
    @Test fun writesLinesForTheFirmware() {
        val icon = java.util.Base64.getEncoder().encodeToString(ByteArray(484) { it.toByte() })
        val long = "Қазақстан ".repeat(100)
        val town = Streets(Way(doubleArrayOf(43.24, 43.25), doubleArrayOf(76.94, 76.94), listOf(Way.Step(1112.0, "finish", "x")), 1112.0, 90.0), Flat(43.24, 76.94), false)
        town.add(List(900) { i -> Road(2, floatArrayOf(i % 30 * 20f, i % 30 * 20f + 15), floatArrayOf(i / 30 * 20f, i / 30 * 20f + 9), 0, 0, true) })
        val tile = java.util.Base64.getEncoder().encodeToString(town.tile(0.0, 0.0, 0.0, 0.0))
        File("build").mkdirs()
        File("build/app_lines.txt").writeText(listOf(
            ToEdith.time(1798700000, 300), ToEdith.hello(true), ToEdith.calendarSync(),
            ToEdith.notify(4000000001, "WhatsApp", "Әлия \"Ә\"", "Қалайсың?\nКездесеміз бе / https://a.kz", null),
            ToEdith.notify(2, long, long, long, long), ToEdith.notifyGone(4000000001),
            ToEdith.call("incoming", "Мама", "+7 700"), ToEdith.musicInfo("Димаш", "S.O.S", 200), ToEdith.musicState(true),
            ToEdith.weather("Алматы", "Қар", -7, -2, -12, 80, 40, 601), ToEdith.find(true),
            ToEdith.calendar(77, 1798701000, 3600, "Жиналыс", false), ToEdith.calendarGone(77),
            ToEdith.nav("Абай даңғылы", "650 м", "11:55", "continue", icon), ToEdith.navEnd(),
            ToEdith.answer(true, "happy", "Жарайды!", "Бес минутқа таймер қой", "timer:300"),
            ToEdith.answer(true, "happy", long, long, ""),
            ToEdith.answer(false, "sad", "Интернет жоқ.", "", ""),
            ToEdith.hello(true, "Алмас"), ToEdith.notify(3, "Telegram", "Ана", long + long + long, max = 1900),
            ToEdith.answer(true, "happy", long, "", "", 1100, asks = true, more = true, voice = true), ToEdith.say(true), ToEdith.say(false),
            ToEdith.path("Арбат", "4,6 км", "13 мин", java.util.Base64.getEncoder().encodeToString(ByteArray(144) { (it * 3).toByte() })),
            ToEdith.nav("Абай даңғылы", "650 м", "11:55", "left", null, 420), ToEdith.say(true, music = true), ToEdith.nav("А", "1 м", "", "right", null),
            ToEdith.map(3, tile), ToEdith.pos(3, 1234.56, -40.04, 87.4, 54, 50, true, 9), ToEdith.pos(4, 1.0, 2.0, null, -1, 0, false, 0),
        ).joinToString("") { it.removePrefix("\u0010") })
    }

    /** A link that waits for a known Edith takes her the moment she shows herself, and then no search can see her. */
    @Test fun theLinkLetsGoWhileTheOwnerSearches() {
        val c = org.robolectric.RuntimeEnvironment.getApplication()
        val a = c.getSystemService(android.bluetooth.BluetoothManager::class.java).adapter
        org.robolectric.Shadows.shadowOf(a).setEnabled(true)
        val addr = "AA:BB:CC:DD:EE:FF"
        val dev = org.robolectric.Shadows.shadowOf(a.getRemoteDevice(addr))
        dev.setBondState(android.bluetooth.BluetoothDevice.BOND_BONDED)
        val e = Edith(c)
        e.store.device = addr
        e.connect()
        LinkTest.settle()
        assertEquals(1, dev.bluetoothGatts.size)
        val waiting = org.robolectric.Shadows.shadowOf(dev.bluetoothGatts[0])
        assertFalse(waiting.isClosed)
        e.lookAround()
        LinkTest.settle()
        assertTrue(waiting.isClosed)
        assertEquals(1, dev.bluetoothGatts.size)
        assertEquals(addr, e.store.device)   // giving up the search goes back to the Edith from before
        e.connect()
        LinkTest.settle()
        assertEquals(2, dev.bluetoothGatts.size)
        e.link.end()
    }

    private companion object {
        fun settle() { repeat(3) { org.robolectric.shadows.ShadowLooper.shadowMainLooper().idle(); Thread.sleep(50); org.robolectric.shadows.ShadowLooper.getAllLoopers().forEach { runCatching { org.robolectric.Shadows.shadowOf(it).idle() } }   /* one of another test may be ending */ } }
    }
}
