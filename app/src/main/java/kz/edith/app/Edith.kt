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
import kz.edith.app.voice.Jukebox
import kz.edith.app.voice.Speaker
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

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
    val io = Executors.newScheduledThreadPool(6)   // a song or a way is looked for while she answers
    val link by lazy { EdithLink(app, this) }
    val music by lazy { Music(app, this) }
    val finder by lazy { FindPhone(app, this) }
    val speaker by lazy { Speaker(app, this) }
    val guide by lazy { Guide(app, this) }
    val jukebox by lazy { Jukebox(app, this) }
    private val doer by lazy { Doer(app, this) }
    private val wiki = Wiki()

    /** Firmware 2.3.0 and later: long texts, her voice, questions of her own. */
    val modern: Boolean get() = atLeast(now.value.firmware, 2, 3)
    /** Firmware 2.4.0 and later: every command of core/devcmd.h, several at once. */
    val obeys: Boolean get() = atLeast(now.value.firmware, 2, 4)
    /** Firmware 2.5.0 and later: the whole way on the screen, songs from her loudspeaker. */
    val shows: Boolean get() = atLeast(now.value.firmware, 2, 5)
    /** Firmware 2.6.0 and later: the live map with the speed. */
    val maps: Boolean get() = atLeast(now.value.firmware, 2, 6)
    val sings: Boolean get() = shows && now.value.link == Link.READY
    val textMax: Int get() = if (modern) 1900 else 500
    /** The last recording that came from her, to be listened to. Only in memory. */
    @Volatile var lastClip: ByteArray? = null
        private set

    fun changed() = now.update { it.copy(stored = it.stored + 1) }

    // --- the link ---

    fun connect(pair: Boolean = false) {
        val a = store.device ?: return
        now.update { if (it.link == Link.READY && !pair) it else it.copy(link = Link.SEARCHING) }
        link.start(a, pair)
    }

    /** The owner looks for an Edith near by. A waiting link would take her at once and hide her from the search. */
    fun lookAround() = link.stop()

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
        main.post { music.resend(); Listener.live?.resendTurn(); guide.resend() }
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
    fun sendAi() = send(ToEdith.hello(now.value.voice && (store.aiOn || Speech.hearsEdith(app)), store.owner))

    /** The owner told their name, here or aloud. */
    fun named(name: String) {
        store.owner = name
        sendAi()
        changed()
    }

    override fun onLine(line: String) {
        when (val m = FromEdith.parse(line)) {
            is FromEdith.Version -> { now.update { it.copy(firmware = m.firmware) }; io.execute { speaker.fetchIfFree() } }
            is FromEdith.Battery -> now.update { it.copy(battery = m.percent, charging = m.charging) }
            is FromEdith.Music -> main.post { music.command(m.command) }
            is FromEdith.Call -> main.post { Calls.answer(app, m.accept) }
            is FromEdith.Dismiss -> main.post { Listener.live?.dismiss(m.id) }
            is FromEdith.FindPhone -> main.post { if (m.on) finder.start() else finder.stop() }
            is FromEdith.CalendarIds -> io.execute { CalendarSync.run(app, this, m.ids) }
            is FromEdith.VoiceStart -> { asked.incrementAndGet(); goOn = jukebox.on || (goOn && jukebox.held); jukebox.hold(); speaker.hush(); synchronized(this) { clip = VoiceClip() }; link.hurry(true); now.update { it.copy(listening = true) } }
            is FromEdith.VoiceCancel -> { synchronized(this) { clip = null }; link.hurry(false); now.update { it.copy(listening = false, thinking = false) }; songGoesOn(500) }
            is FromEdith.VoiceEnd -> voiceEnd(m)
            is FromEdith.Steps, null -> {}
        }
    }

    // --- questions ---

    private var clip: VoiceClip? = null
    /** Counts the questions: an answer that comes when a newer one was asked is thrown away. */
    private val asked = AtomicInteger()
    /** A song fell silent for the question; it goes on after the answer. */
    @Volatile private var goOn = false

    private fun songGoesOn(afterMs: Long) {
        if (!goOn) return
        io.schedule({ if (goOn && !now.value.listening && !now.value.thinking) { goOn = false; jukebox.go() } }, afterMs, TimeUnit.MILLISECONDS)
    }

    override fun onVoice(block: ByteArray) { synchronized(this) { clip?.add(block) } }

    private fun voiceEnd(m: FromEdith.VoiceEnd) {
        val c = synchronized(this) { clip.also { clip = null } }
        link.hurry(false)
        now.update { it.copy(listening = false, thinking = false) }
        // a third of a second is a click, not a question
        if (c != null) lastClip = c.wav()
        if (c == null || c.samples < VoiceClip.RATE / 3) { send(ToEdith.answer(false, "surprised", "Естімей қалдым. Қайта айтшы.", "", "")); return }
        ask(c.wav(), null, m.state) { a, why ->
            if (a != null) reply(a) else { send(ToEdith.answer(false, "sad", why, "", "", textMax.coerceAtMost(1100))); speaker.onEdith(why) }
        }
    }

    private fun reply(a: Answer, asks: Boolean = false) {
        val voice = speaker.reachesEdith()
        val act = if (obeys) a.onEdith else a.onEdith.substringBefore(';')
        send(ToEdith.answer(true, a.face, a.line, a.heard, act, if (modern) 1100 else 400, asks, a.more && modern, voice, if (obeys) 159 else 23))
        if (voice) speaker.onEdith(a.line)
        (a.action as? Action.Route)?.let { io.schedule({ leading(it.to) }, 2500, TimeUnit.MILLISECONDS) }
        if (a.action is Action.Player || a.action is Action.Music) goOn = false
        else if (!a.more) songGoesOn(if (voice) 2500L + a.line.length * 75 else 1500)
    }

    /** The way screen opens on Edith at once; the way itself takes its place, or the map's first turn, or it goes when none comes. */
    private fun leading(to: String) {
        if (!obeys || now.value.turn != null || noWayAt > uptime() - 12_000) return
        send(ToEdith.nav("$to: жол ізделіп жатыр", "", "", "continue", null))
        io.schedule({ if (now.value.turn == null) send(ToEdith.navEnd()) }, 90, TimeUnit.SECONDS)
    }
    @Volatile private var noWayAt = -100_000L

    /** Edith could not find the way: her screen does not wait for it. */
    fun noWay() { noWayAt = uptime(); if (obeys && now.value.turn == null) send(ToEdith.navEnd()) }

    /** What came of it later: she says it, and it stands in the talk. */
    fun tellHer(line: String, tries: Int = 8) {
        // not into the middle of a new question: it would be taken for its answer
        if (tries > 0 && (now.value.listening || now.value.thinking)) { io.schedule({ tellHer(line, tries - 1) }, 3, TimeUnit.SECONDS); return }
        store.addTalk(Turned("", line, System.currentTimeMillis()))
        changed()
        reply(Answer("", "surprised", line, null, "", line.endsWith("?")), asks = true)
    }

    /** A command for Edith alone, without a word. */
    fun onHerself(command: String) { if (obeys) send(ToEdith.answer(true, "idle", "", "", command, asks = true, actionMax = 159)) }

    /** The web, read by the owner's AI; null without one. Blocking. */
    fun lookUp(prompt: String): String? {
        val end = System.currentTimeMillis() + 15_000
        return store.aiKeys.takeIf { store.aiOn }.orEmpty().firstNotNullOfOrNull { Brain.of(it).lookUp(prompt, end, plain = false) }
    }

    /** From the phone's own microphone or keyboard. texts: what was typed, or what the phone may have heard. */
    fun askHere(wav: ByteArray?, texts: List<String>?, aloud: Boolean = false) = ask(wav, texts, "{}", byEdith = false) { a, why ->
        if (aloud) speaker.here(a?.line ?: why)
        if (a == null) tell(texts?.firstOrNull() ?: "", why)
        else if (a.onEdith.isNotEmpty() && obeys && now.value.link == Link.READY) send(ToEdith.answer(true, a.face, a.line, a.heard, a.onEdith, 1100, asks = true, actionMax = 159))
        else if (a.onEdith.isNotEmpty()) doer.onEdithFromPhone(a.onEdith)
        (a?.action as? Action.Route)?.let { leading(it.to) }
    }

    fun tell(heard: String, line: String) { store.addTalk(Turned(heard, line, System.currentTimeMillis())); changed() }

    /** The AI when there is a key; without it, or when it cannot answer now, the phone's speech recognition and Rules. */
    private fun ask(wav: ByteArray?, texts: List<String>?, state: String, byEdith: Boolean = true, done: (Answer?, String) -> Unit) {
        val mine = asked.incrementAndGet()
        now.update { it.copy(thinking = true) }
        val end = System.currentTimeMillis() + 21000   // Edith herself waits 25 s
        io.execute {
            var why = ""
            var a: Answer? = null
            try {
                if (store.aiOn) {
                    val backup = if (texts != null) 3500 else if (Speech.hearsEdith(app)) 6000 else 0
                    var said = texts
                    // Google's recogniser knows Kazakh better than Whisper does; the AI gets all of its guesses
                    if (said == null && store.aiKeys.firstOrNull()?.let(Brain::isOther) == true && Speech.hearsEdith(app))
                        said = Speech.hear(app, wav!!.copyOfRange(44, wav.size), 7000).texts.ifEmpty { null }
                    val r = think(Mind.system(state, store.facts, nowText(), store.owner), store.talk, wav, said, end - backup)
                    a = r.first
                    why = r.second
                }
                if (a == null) a = withoutAi(wav, texts, why, end).let { (r, w) -> why = w; r }
            } catch (_: Exception) {
                why = "Бірдеңе дұрыс болмады. Қайта сұра."
            }
            if (mine != asked.get()) return@execute   // a newer question: this answer would be taken for its own
            val told = a?.let { it.copy(heard = it.heard.ifEmpty { texts?.first() ?: "" }, line = doer.run(it.action, byEdith) ?: done(it)) }
                ?.let { it.copy(line = Mind.clean(it.line)) }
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

    /** What was only promised is done by now. */
    private fun done(a: Answer): String = if (!Mind.isPromise(a.line)) a.line else when (val x = a.action) {
        is Action.Music -> "Қосамын: ${x.what}."
        is Action.Route -> "Кеттік: ${x.to}."
        null, is Action.Search -> a.line
        else -> "Дайын."
    }

    /** Asks the owner's AI services one after the other; or says why none of them answered. */
    private fun think(system: String, talk: List<Turned>, wav: ByteArray?, texts: List<String>?, end: Long): Pair<Answer?, String> {
        val brains = store.aiKeys.map(Brain::of)
        if (brains.isEmpty()) return null to Gemini.BAD_KEY
        var why = ""
        var written = texts?.first()
        for ((i, b) in brains.withIndex()) {
            val now = System.currentTimeMillis()
            if (end - now < 2000) break
            try {
                if (written == null && !b.hears) {
                    val h = Speech.hear(app, wav!!.copyOfRange(44, wav.size), minOf(8000, end - now))
                    written = h.texts.firstOrNull() ?: throw NoAnswer(h.why)
                }
                val guesses = texts.orEmpty().drop(1).distinct().take(4)
                val said = written?.let { if (guesses.isEmpty()) it else "$it\n(the speech recogniser was not sure; it may also be: ${guesses.joinToString(" | ")})" }
                val a = b.ask(system, talk, wav.takeIf { written == null }, said, if (i < brains.lastIndex) now + (end - now) * 6 / 10 else end)
                    .let { x -> if (said != null && (x.heard.isEmpty() || x.heard == said)) x.copy(heard = written!!) else x }
                val question = (a.action as? Action.Look)?.question
                    ?: a.heard.takeIf { it.isNotEmpty() && Mind.isPromise(a.line) && (a.action == null || a.action is Action.Search) }
                return (if (question != null) looked(a, question, system, brains, end) else a) to ""
            } catch (e: NoAnswer) {
                if (why.isEmpty()) why = e.message!!
            }
        }
        return null to why.ifEmpty { "ЖИ жауап бермеді. Сәлден кейін қайта сұра." }
    }

    /** Fresh facts: the web is read for the answer. When that fails, what the AI knows itself, with an encyclopedia
     *  beside it: the owner gets an answer, not a promise. */
    private fun looked(a: Answer, question: String, system: String, brains: List<Brain>, end: Long): Answer {
        fun left() = end - System.currentTimeMillis()
        for (b in brains) if (left() > 7000) b.lookUp(lookPrompt(question, nowText()), end - 5000)?.takeIf { !Mind.isPromise(it) }?.let { return a.copy(line = it, action = null, more = false) }
        val pages = if (left() > 5000) wiki.find(question, end - 3500) else emptyList()
        val found = pages.joinToString("\n") { "${it.title}: ${it.text.take(500)}" }
        for (b in brains) if (left() > 1500) try {
            val own = b.ask(Mind.withoutWeb(system, found), emptyList(), null, question, end)
            if (own.line.isNotBlank() && own.action !is Action.Look && !Mind.isPromise(own.line)) return a.copy(face = own.face, line = own.line, action = null, more = own.more)
        } catch (_: NoAnswer) {
        }
        if (pages.isNotEmpty()) return a.copy(line = Wiki.brief(pages[0]), action = null, more = false)
        return if (a.line.isNotEmpty() && !Mind.isPromise(a.line)) a.copy(action = null)
        else a.copy(line = "Нақты жауабын таппадым, телефонда Google-дан аштым.", action = Action.Search(question))
    }

    // --- Edith speaks first ---

    /** Every few minutes while she is connected. */
    fun wonder() {
        val t = System.currentTimeMillis()
        val n = now.value
        val since = asked.get()
        if (n.link != Link.READY || !modern || jukebox.on || n.thinking || n.listening || n.turn != null || (n.battery in 0..14 && !n.charging)) return
        Trips.next(app, t)?.takeIf { it.id != store.tripFor }?.let { trip ->
            store.tripFor = trip.id
            doer.prepare(trip.place)
            // not kept in the talk: the AI never learns what is in the calendar
            reply(Answer("", "happy", Trips.line(trip, t), null, ""), asks = true)
            return
        }
        val hour = LocalDateTime.now().hour
        if (!Curious.due(store.asks, hour, t, store.askedAt, store.talk.lastOrNull()?.at ?: 0)) return
        store.askedAt = t
        val a = (if (store.aiOn) think(Mind.system("{}", store.facts, nowText(), store.owner) + "\n\n" + Curious.prompt(store.owner), store.talk, null, listOf(SHE_ASKS), t + 20000).first else null)
            ?.takeIf { it.action == null && it.line.isNotBlank() }?.copy(heard = "", more = true)
            ?: Answer("", "happy", Curious.plain(hour, store.talk.map { it.line }, (t / 60000).toInt()), null, "", true)
        if (since != asked.get()) return   // the owner was quicker
        store.addTalk(Turned("", a.line, t))
        changed()
        reply(a, asks = true)
    }

    /** aiWhy: why the AI did not answer, "" when it was not asked. */
    private fun withoutAi(wav: ByteArray?, texts: List<String>?, aiWhy: String, end: Long): Pair<Answer?, String> {
        val heard = if (texts != null) Speech.Heard(texts, "") else Speech.hear(app, wav!!.copyOfRange(44, wav.size), end - System.currentTimeMillis())
        if (heard.texts.isEmpty()) return null to aiWhy.ifEmpty { heard.why }
        val a = Rules.answer(heard.texts, LocalDateTime.now(), store.owner, store.talk.lastOrNull()?.takeIf { System.currentTimeMillis() - it.at < 60_000 }) { Weather.spoken(this) }
        if (a.action is Action.Search && Rules.isQuestion(a.heard)) wiki.find(a.heard, end).firstOrNull()?.let { return a.copy(face = "happy", line = Wiki.brief(it), action = null) to "" }
        if (a.action !is Action.Search || aiWhy.isEmpty()) return a to ""
        // the search is only the second best: say why, and without internet do not pretend
        return if (aiWhy.startsWith("Интернет")) null to aiWhy else a.copy(line = "$aiWhy Әзірше Google-дан аштым.") to ""
    }

    private fun nowText() = LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm, EEEE", Locale.ENGLISH)) +
        ", " + ZoneId.systemDefault().id + if (store.city.isNotBlank()) ", the owner's city: ${store.city}" else ""

    companion object {
        fun of(c: Context): Edith = (c.applicationContext as App).edith
        /** Is version "2.3.1" at least major.minor? */
        fun atLeast(version: String, major: Int, minor: Int): Boolean {
            val v = version.split('.').map { p -> p.takeWhile { it.isDigit() }.toIntOrNull() ?: 0 }
            return v.size >= 2 && (v[0] > major || v[0] == major && v[1] >= minor)
        }
        fun uptime() = SystemClock.elapsedRealtime()
        fun openApp(c: Context, extra: String? = null): Intent =
            Intent(c, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                .apply { if (extra != null) setAction("kz.edith.app.$extra").putExtra(extra, true) }   // the action keeps the pending intents apart
    }
}
