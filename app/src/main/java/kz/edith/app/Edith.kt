// SPDX-License-Identifier: MIT
package kz.edith.app

import android.content.Context
import android.content.Intent
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import kz.edith.app.ai.*
import kz.edith.app.link.*
import kz.edith.app.phone.*
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

enum class Link { NONE, SEARCHING, READY, UNPAIRED }

/** What the screens show. */
data class Now(
    val link: Link = Link.NONE,
    val firmware: String = "",
    val battery: Int = -1,
    val charging: Boolean = false,
    /** Edith's firmware can send the question's sound to this app (2.2.0 and later). */
    val voice: Boolean = true,
    val thinking: Boolean = false,
    val listening: Boolean = false,
    val face: String = "idle",
    val turn: Turn? = null,
    val ringing: Boolean = false,
    /** Grows when something in Store changed. */
    val stored: Int = 0,
)

/** The middle of the app: between Edith, the phone and the AI. One per process. */
class Edith(private val app: Context) : EdithLink.Listener {
    val now = MutableStateFlow(Now())
    val store = Store(app)
    val main = Handler(Looper.getMainLooper())
    val io = Executors.newScheduledThreadPool(3)
    val link by lazy { EdithLink(app, this) }
    val music by lazy { Music(app, this) }
    val finder by lazy { FindPhone(app, this) }
    private val doer by lazy { Doer(app, this) }

    fun changed() = now.update { it.copy(stored = it.stored + 1) }

    // --- the link ---

    fun connect(pair: Boolean = false) {
        val a = store.device ?: return
        now.update { if (it.link == Link.READY && !pair) it else it.copy(link = Link.SEARCHING) }
        link.start(a, pair)
    }

    fun forget() {
        store.device = null
        link.stop()
        now.update { Now(stored = it.stored + 1) }
    }

    fun send(line: String) { link.send(line) }

    override fun onReady(voice: Boolean) {
        now.update { it.copy(link = Link.READY, voice = voice) }
        sendTime()
        sendAi()
        send(ToEdith.calendarSync())
        main.post { music.resend(); Listener.live?.resendTurn() }
        io.execute { Weather.send(this) }
    }

    override fun onLost() {
        synchronized(this) { clip = null }
        now.update { it.copy(link = if (store.device == null) Link.NONE else Link.SEARCHING, listening = false) }
    }

    override fun onUnpaired() = now.update { it.copy(link = Link.UNPAIRED) }

    fun sendTime() {
        val t = System.currentTimeMillis()
        send(ToEdith.time(t / 1000, TimeZone.getDefault().getOffset(t) / 60000))
    }

    /** Tells Edith whether she may send questions here. */
    fun sendAi() = send(ToEdith.hello(store.aiOn || Speech.hearsEdith(app)))

    override fun onLine(line: String) {
        when (val m = FromEdith.parse(line)) {
            is FromEdith.Version -> now.update { it.copy(firmware = m.firmware) }
            is FromEdith.Battery -> now.update { it.copy(battery = m.percent, charging = m.charging) }
            is FromEdith.Music -> main.post { music.command(m.command) }
            is FromEdith.Call -> main.post { Calls.answer(app, m.accept) }
            is FromEdith.Dismiss -> main.post { Listener.live?.dismiss(m.id) }
            is FromEdith.FindPhone -> main.post { if (m.on) finder.start() else finder.stop() }
            is FromEdith.CalendarIds -> io.execute { CalendarSync.run(app, this, m.ids) }
            is FromEdith.VoiceStart -> { synchronized(this) { clip = VoiceClip() }; link.hurry(true); now.update { it.copy(listening = true) } }
            is FromEdith.VoiceCancel -> { synchronized(this) { clip = null }; link.hurry(false); now.update { it.copy(listening = false) } }
            is FromEdith.VoiceEnd -> voiceEnd(m)
            is FromEdith.Steps, null -> {}
        }
    }

    // --- questions ---

    private var clip: VoiceClip? = null

    override fun onVoice(block: ByteArray) { synchronized(this) { clip?.add(block) } }

    private fun voiceEnd(m: FromEdith.VoiceEnd) {
        val c = synchronized(this) { clip.also { clip = null } }
        link.hurry(false)
        now.update { it.copy(listening = false) }
        // a third of a second is a click, not a question
        if (c == null || c.samples < VoiceClip.RATE / 3) { send(ToEdith.answer(false, "surprised", "Естімей қалдым. Қайта айтшы.", "", "")); return }
        ask(c.wav(), null, m.state) { a, why ->
            if (a != null) send(ToEdith.answer(true, a.face, a.line, a.heard, (a.action as? Action.OnEdith)?.text ?: ""))
            else send(ToEdith.answer(false, "sad", why, "", ""))
        }
    }

    /** From the phone's own microphone or keyboard. texts: what was typed, or what the phone may have heard. */
    fun askHere(wav: ByteArray?, texts: List<String>?) = ask(wav, texts, "{}") { a, why ->
        if (a == null) tell(texts?.firstOrNull() ?: "", why)
        else (a.action as? Action.OnEdith)?.let { doer.onEdithFromPhone(it.text) }
    }

    fun tell(heard: String, line: String) { store.addTalk(Turned(heard, line, System.currentTimeMillis())); changed() }

    /** The AI when there is a key; without it, or when it cannot answer now, the phone's speech recognition and Rules. */
    private fun ask(wav: ByteArray?, texts: List<String>?, state: String, done: (Answer?, String) -> Unit) {
        now.update { it.copy(thinking = true) }
        val end = System.currentTimeMillis() + 21000   // Edith herself waits 25 s
        io.execute {
            var why = ""
            var a: Answer? = null
            try {
                if (store.aiOn) try {
                    val key = store.aiKey ?: throw NoAnswer(Gemini.BAD_KEY)
                    val backup = if (texts != null) 2000 else if (Speech.hearsEdith(app)) 7000 else 0
                    a = Gemini(key).ask(Mind.system(state, store.facts, nowText()), store.talk, wav, texts?.first(), end - backup)
                } catch (e: NoAnswer) {
                    why = e.message!!
                }
                if (a == null) a = withoutAi(wav, texts, why, end).let { (r, w) -> why = w; r }
            } catch (_: Exception) {
                why = "Бірдеңе дұрыс болмады. Қайта сұра."
            }
            val told = a?.let { it.copy(heard = it.heard.ifEmpty { texts?.first() ?: "" }, line = doer.run(it.action) ?: it.line) }
            now.update { it.copy(thinking = false, face = told?.face ?: "sad") }
            if (told != null) {
                store.addTalk(Turned(told.heard, told.line, System.currentTimeMillis()))
                store.remember(told.remember)
                changed()
            }
            done(told, why)
            io.schedule({ now.update { it.copy(face = "idle") } }, 8, TimeUnit.SECONDS)
        }
    }

    /** aiWhy: why the AI did not answer, "" when it was not asked. */
    private fun withoutAi(wav: ByteArray?, texts: List<String>?, aiWhy: String, end: Long): Pair<Answer?, String> {
        val heard = if (texts != null) Speech.Heard(texts, "") else Speech.hear(app, wav!!.copyOfRange(44, wav.size), end - System.currentTimeMillis())
        if (heard.texts.isEmpty()) return null to aiWhy.ifEmpty { heard.why }
        val a = Rules.answer(heard.texts, LocalDateTime.now()) { Weather.spoken(this) }
        if (a.action !is Action.Search || aiWhy.isEmpty()) return a to ""
        // the search is only the second best: say why, and without internet do not pretend
        return if (aiWhy.startsWith("Интернет")) null to aiWhy else a.copy(line = "$aiWhy Әзірше Google-дан іздедім.") to ""
    }

    private fun nowText() = LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm, EEEE", Locale.ENGLISH)) +
        ", " + ZoneId.systemDefault().id + if (store.city.isNotBlank()) ", the owner's city: ${store.city}" else ""

    companion object {
        fun of(c: Context): Edith = (c.applicationContext as App).edith
        fun uptime() = SystemClock.elapsedRealtime()
        fun openApp(c: Context, extra: String? = null): Intent =
            Intent(c, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                .apply { if (extra != null) setAction("kz.edith.app.$extra").putExtra(extra, true) }   // the action keeps the pending intents apart
    }
}
