package kz.edith.app

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import kz.edith.app.phone.Turn
import kz.edith.app.ui.*
import kz.edith.app.update.*
import kz.edith.app.voice.Speaker
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File

/** Draws every screen to build/looks, and presses what matters. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class, qualifiers = "w393dp-h852dp-xhdpi")
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class LooksTest {
    @get:Rule val rule = createAndroidComposeRule<androidx.activity.ComponentActivity>()
    private val r = Release(2, "1.0.1", "a.apk", "0".repeat(64), 1, listOf("Карта жебесі анығырақ"))
    private val step = Step("Хабарламаны көрсету", "Хабарлама, карта бағыты және музыка Эдит экранына шығады. Тізімнен «Эдит» дегенді қос.", "Рұқсат беру",
        "«Шектеулі параметр» деп шықса: төмендегі бетті аш, оң жақ жоғарғы ⋮ белгісінен «Шектеулі параметрлерге рұқсат беру» дегенді бас, сосын қайта кел.", "Қосымша беті") {}
    private val ready = Now(Link.READY, "2.2.0", 84)

    private fun look(name: String, tab: Tab, content: @androidx.compose.runtime.Composable () -> Unit) {
        rule.mainClock.autoAdvance = false
        rule.setContent { EdithTheme { Column(Modifier.fillMaxSize().background(C.bg)) { Box(Modifier.weight(1f)) { content() }; Tabs(tab) {} } } }
        rule.mainClock.advanceTimeBy(1500)
        File("build/looks").mkdirs()
        val v = rule.activity.window.decorView
        val b = Bitmap.createBitmap(v.width, v.height, Bitmap.Config.ARGB_8888)
        rule.runOnUiThread { v.draw(android.graphics.Canvas(b)) }
        File("build/looks/$name.png").outputStream().use { b.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    @androidx.compose.runtime.Composable
    private fun home(n: Now, u: Updater.State = Updater.State.Idle, s: List<Step> = emptyList(), rem: List<Reminder> = emptyList(), install: (Release) -> Unit = {}, pair: () -> Unit = {}) =
        HomeScreen(n, u, s, rem, install, pair, {}, {}, {})

    @Test fun first() { var n = 0; look("1-first", Tab.HOME) { home(Now(), pair = { n++ }) }; rule.onNodeWithText("Қосу").performClick(); assertEquals(1, n) }
    @Test fun searching() { var n = 0; look("11-searching", Tab.HOME) { home(Now(link = Link.SEARCHING), pair = { n++ }) }; rule.onNodeWithText("Қосу").performClick(); assertEquals(1, n) }
    @Test fun step() = look("2-step", Tab.HOME) { home(ready, s = listOf(step, step, step)) }
    @Test fun ready() = look("3-ready", Tab.HOME) { home(ready.copy(face = "happy"), rem = listOf(Reminder(1, 1798800000000, "Дәрі ішу"))) }
    @Test fun route() = look("4-route", Tab.HOME) { home(ready.copy(turn = Turn("150 м", "Абай даңғылы", "11:55"))) }
    @Test fun update() { var got: Release? = null; look("5-update", Tab.HOME) { home(ready, Updater.State.Found(r), install = { got = it }) }; rule.onNodeWithText("Жаңарту").performClick(); assertEquals(r, got) }
    @Test fun loading() = look("6-loading", Tab.HOME) { home(ready, Updater.State.Loading(r, 42)) }
    @Test fun talkEmpty() = look("7-talk-empty", Tab.TALK) { TalkScreen(emptyList(), false, false, false, {}, {}, {}) }
    @Test fun talk() {
        val said = mutableListOf<String>()
        look("8-talk", Tab.TALK) { TalkScreen(listOf(Turned("Алматы, Арбатқа апар", "Кеттік! Арбатқа маршрут аштым.", 0), Turned("Қазақстанда қанша облыс бар?", "Он жеті облыс және республикалық маңызы бар үш қала.", 0)), true, false, false, {}, { said += it }, {}) }
        rule.onNodeWithContentDescription("Сұрағың").performTextInput(" Сәлем ")
        rule.mainClock.advanceTimeBy(100)
        rule.onNodeWithText("Жібер").performClick()
        assertEquals(listOf("Сәлем"), said)
    }

    private val nothing = object : SettingsActions {
        override fun saveKey(key: String) {}
        override fun dropKey(main: Boolean) {}
        override fun otherFirst(on: Boolean) {}
        override fun openGroqPage() {}
        override fun owner(name: String) {}
        override fun aloud(on: Boolean) {}
        override fun fetchVoice() {}
        override fun tryVoice() {}
        override fun asks(how: Int) {}
        override fun playClip() {}
        override fun checkKey() {}
        override fun useAi(on: Boolean) {}
        override fun allowSpeech() {}
        override fun openKeyPage() {}
        override fun notifications(on: Boolean) {}
        override fun allowListening() {}
        override fun app(pkg: String, on: Boolean) {}
        override fun allowCalls() {}
        override fun allowCalendar() {}
        override fun allowOverlay() {}
        override fun allowWay() {}
        override fun allowSongs() {}
        override fun iAmHome() {}
        override fun city(name: String) {}
        override fun forgetFacts() {}
        override fun unpair() {}
        override fun checkUpdate() {}
        override fun install(r: Release) {}
    }
    @Test fun settings() = look("9-settings", Tab.SETTINGS) { SettingsScreen(ready, Settings(false, emptyList(), false, true, null, false, true, false, emptyList(), false, true, false, false, false, false, "Алматы", emptyList(), "", "", true, 1, false), Updater.State.Idle, Speaker.State.None, "1.0.0", nothing) }
    @Test @Config(qualifiers = "w393dp-h2500dp-xhdpi") fun settingsAll() = look("10-settings-all", Tab.SETTINGS) {
        SettingsScreen(ready, Settings(true, listOf(KeyShown("Gemini", true), KeyShown("Groq", false)), false, true, "Кілт жұмыс істейді.", true, true, true, listOf(Triple("a", "Telegram", true), Triple("b", "WhatsApp", false)), true, true, true, true, false, false, "Алматы", listOf("Аты Арман"), "150 м | Абай даңғылы | 13 мин · 11:55", "Алмас", true, 1, true), Updater.State.Latest, Speaker.State.Ready, "1.0.0", nothing)
    }
}
