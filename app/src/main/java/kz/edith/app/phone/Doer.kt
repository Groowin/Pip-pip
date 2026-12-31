// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.app.Activity
import android.app.AlarmManager
import android.app.KeyguardManager
import android.app.PendingIntent
import android.app.SearchManager
import android.companion.CompanionDeviceManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.AlarmClock
import android.provider.MediaStore
import android.provider.Settings
import kz.edith.app.*
import kz.edith.app.ai.Action
import kz.edith.app.link.ToEdith
import java.time.LocalDateTime
import java.time.ZoneId
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit

/** Does what the owner asked for. Returns another line to say when it could not. */
class Doer(private val c: Context, private val edith: Edith) {
    fun run(a: Action?, byEdith: Boolean = true): String? = when (a) {
        null, is Action.OnEdith, is Action.Look -> null
        is Action.Name -> { edith.named(a.name); null }
        is Action.Route -> { edith.io.execute { lead(a) }; null }
        is Action.RouteOff -> { edith.guide.stop(); null }
        is Action.Here -> if (edith.guide.keepHere(a.name)) null else if (Guide.allowed(c)) "Қай жерде екеніңді таппадым. Далаға шығып қайта айт." else NO_PLACE_RIGHT
        is Action.Call -> call(a.who)
        is Action.Music -> { edith.io.execute { music(a, byEdith) }; null }
        is Action.Search -> open(web("https://www.google.com/search?q=" + Uri.encode(a.what)), "Іздеу дайын", a.what)
        is Action.Reminder -> remind(a)
        is Action.Player -> { edith.io.execute { player(a.command, byEdith) }; null }
    }

    /** The way is ready behind one tap; nothing opens by itself. */
    fun prepare(place: String) =
        Notes.show(c, Notes.ID_ACTION, Notes.build(c, Notes.URGENT, "Маршрут дайын", place, Notes.tap(c, route(place).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK), "trip".hashCode())).build())

    private fun web(u: String) = Intent(Intent.ACTION_VIEW, Uri.parse(u))

    private fun route(to: String): Intent {
        val maps = Intent(Intent.ACTION_VIEW, Uri.parse("google.navigation:q=" + Uri.encode(to))).setPackage("com.google.android.apps.maps")
        if (maps.resolveActivity(c.packageManager) != null) return maps
        val any = Intent(Intent.ACTION_VIEW, Uri.parse("geo:0,0?q=" + Uri.encode(to)))
        return if (any.resolveActivity(c.packageManager) != null) any
        else web("https://www.google.com/maps/dir/?api=1&destination=" + Uri.encode(to))
    }

    private fun call(who: String): String? {
        val digits = who.filter { it.isDigit() || it == '+' }
        val (name, number) = if (digits.length >= 3 && digits.length >= who.length / 2) who to digits
        else Contacts.number(c, who) ?: return if (c.has(android.Manifest.permission.READ_CONTACTS)) "«$who» деген контакт таппадым." else "Контактілерге рұқсат жоқ. Қосымшадан аш."
        return open(Intent(Intent.ACTION_DIAL, Uri.fromParts("tel", number, null)), "Қоңырау шалу", name)
    }

    /** Edith shows the way herself. Only when she cannot, the phone's map opens, and she says why. */
    private fun lead(a: Action.Route) {
        if (!edith.obeys || edith.now.value.link != Link.READY) {   // no screen of hers to show it on
            open(route(a.to), "Маршрут дайын", a.to) { edith.now.value.turn != null }?.let { edith.tellHer(it) }
            return
        }
        val why = edith.guide.lead(a.to, a.walk) ?: return
        edith.noWay()
        if (why == Guide.Why.NO_NET) { edith.tellHer("Интернет жоқ сияқты, жолды таба алмадым."); return }
        val said = open(route(a.to), "Маршрут дайын", a.to) { edith.now.value.turn != null }
        edith.tellHer(when (why) {
            Guide.Why.NO_RIGHT -> NO_PLACE_RIGHT
            Guide.Why.NO_FIX -> "Қай жерде екеніңді таппадым: телефонда орналасу (GPS) қосулы ма?"
            Guide.Why.NO_PLACE -> "«${a.to}» деген жер картамда жоқ екен."
            else -> "Ол жерге жолды өзім таба алмадым."
        } + (if (said == null) " Телефоннан картаны аштым." else ""))
    }

    /** A song the owner asked for has to sound. The surest first: what this app can play itself, from Edith's own
     *  loudspeaker; then the players of the phone; and at the end the truth, not "қостым". */
    private fun music(a: Action.Music, byEdith: Boolean) {
        val hers = byEdith && !a.onPhone && edith.sings
        val mine = songs.incrementAndGet()
        fun old() = mine != songs.get()   // another song was asked for, or silence
        edith.jukebox.stop()
        Songs.own(c, a.what)?.let { if (edith.jukebox.play(it, hers) || old()) return }
        if (hers) Songs.free(a.what)?.let { if (old() || edith.jukebox.play(it, true) || old()) return }
        if (old() || byPlayer(a.what) || old()) return
        if (!hers) Songs.free(a.what)?.let { if (old() || edith.jukebox.play(it, false) || old()) return }
        val video = edith.lookUp(Songs.askForVideos(a.what))?.let { Songs.video(it, a.what) }
        if (old()) return
        val go = web(if (video != null) "https://www.youtube.com/watch?v=$video" else "https://music.youtube.com/search?q=" + Uri.encode(a.what))
        if (video != null && c.packageManager.getLaunchIntentForPackage(YOUTUBE) != null) go.setPackage(YOUTUBE)
        val said = open(go, "Музыка дайын", a.what) { edith.music.playing }
        if (said != null) { edith.tellHer(said); return }
        if (!sounds(12) && !old()) edith.tellHer("«${a.what}» әні өзі басталмады. Телефондағы хабарламаны бас.")
    }

    /** The phone's own players: one that runs is asked quietly, else the owner's music app opens with the song. */
    private fun byPlayer(what: String): Boolean {
        val before = edith.music.playingNow
        val wait = CompletableFuture<Boolean>()
        edith.main.post { wait.complete(edith.music.playFromSearch(what)) }
        if (runCatching { wait.get(2, TimeUnit.SECONDS) }.getOrDefault(false))
            repeat(12) { Thread.sleep(500); if (edith.music.playing && edith.music.playingNow.let { it.isNotEmpty() && it != before }) return true }
        val i = Intent(MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH).putExtra(MediaStore.EXTRA_MEDIA_FOCUS, "vnd.android.cursor.item/*").putExtra(SearchManager.QUERY, what)
        // one app by name: Android would ask which one otherwise. YouTube itself only shows what it found and plays nothing
        val app = choose(c.packageManager.queryIntentActivities(i, 0).map { it.activityInfo.packageName }.filter { it != YOUTUBE }, edith.music.lastApp) ?: return false
        val was = edith.music.playing
        if (open(i.setPackage(app), "Музыка дайын", what) { edith.music.playing } != null) return false
        if (was) return true   // something played before, so its sound proves nothing; the player has been asked
        if (sounds(6)) return true
        edith.main.post { edith.music.command("play") }
        return sounds(4)
    }

    private val songs = java.util.concurrent.atomic.AtomicInteger()

    private fun sounds(seconds: Int): Boolean { repeat(seconds * 2) { if (edith.music.playing) return true; Thread.sleep(500) }; return edith.music.playing }

    /** "Музыка қос" without a name: what was played last, else any song of the owner's own. */
    private fun player(command: String, byEdith: Boolean) {
        val mine = songs.incrementAndGet()
        edith.main.post { edith.music.command(command) }
        if (command != "play" || edith.jukebox.song != null || sounds(4) || mine != songs.get()) return
        Songs.own(c, "")?.let { if (edith.jukebox.play(it, byEdith && edith.sings)) return }
        edith.tellHer("Қандай ән қояйын? Атын айтшы.")
    }

    /** Is there a leave to open things while the app is hidden? A paired Edith gives one, "over other apps" the other. */
    private fun mayOpen() = MainActivity.visible || Settings.canDrawOverlays(c) || paired()

    @Suppress("DEPRECATION")
    private fun paired() = runCatching { c.getSystemService(CompanionDeviceManager::class.java)?.associations?.isNotEmpty() == true }.getOrDefault(false)

    /** Opens it now, without a tap; on a locked phone the screen lights up and it opens after the unlocking. Android does
     *  not tell when it holds an app back, so worked() is asked a little later; a notification does it then. */
    private fun open(i: Intent, title: String, text: String, worked: (() -> Boolean)? = null): String? {
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val note = { Notes.show(c, Notes.ID_ACTION, Notes.build(c, Notes.URGENT, title, text, Notes.tap(c, i, title.hashCode())).build()) }
        val locked = c.getSystemService(KeyguardManager::class.java)?.isKeyguardLocked == true
        val start = if (locked) Intent(c, UnlockActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TASK).putExtra("open", i) else i
        if (mayOpen() && runCatching { c.startActivity(start) }.isSuccess) {
            if (locked) note()
            else if (worked != null) edith.io.schedule({ if (!worked()) note() }, 12, TimeUnit.SECONDS)
            return null
        }
        note()
        return if (locked) null else "$title, бірақ өзім аша алмаймын. Қосымшада «Өзі ашсын» рұқсатын бер."
    }

    private fun remind(a: Action.Reminder): String? {
        val at = runCatching { LocalDateTime.parse(a.at).atZone(ZoneId.systemDefault()).toInstant().toEpochMilli() }.getOrNull()
        if (at == null || at < System.currentTimeMillis()) return "Ол уақыт өтіп кеткен. Қай кезде еске салайын?"
        Reminders.add(c, at, a.text)
        return null
    }

    /** The owner asked on the phone for something Edith does, and she is not there: the phone's clock can stand in. */
    fun onEdithFromPhone(all: String) {
        for (text in all.split(';')) {
            val v = text.split(':').drop(1)
            val i = when (text.substringBefore(':')) {
                "timer" -> Intent(AlarmClock.ACTION_SET_TIMER).putExtra(AlarmClock.EXTRA_LENGTH, v[0].toIntOrNull() ?: continue)
                "alarm" -> Intent(AlarmClock.ACTION_SET_ALARM).putExtra(AlarmClock.EXTRA_HOUR, v[0].toIntOrNull() ?: continue).putExtra(AlarmClock.EXTRA_MINUTES, v[1].toInt())
                else -> continue
            }
            open(i.putExtra(AlarmClock.EXTRA_SKIP_UI, true), "Сағат", "Таймер не ояту")
        }
    }

    companion object {
        private const val YOUTUBE = "com.google.android.youtube"
        private const val NO_PLACE_RIGHT = "Жолды өзім көрсетуім үшін қосымшадан «Орналасу» рұқсатын бер."
        private val PLAYERS = listOf("com.google.android.apps.youtube.music", "com.spotify.music", "ru.yandex.music", "com.apple.android.music", "deezer.android.app", "com.vk.")

        /** The app the owner listens with, else a well known one, else any that takes the request. */
        fun choose(apps: List<String>, last: String?): String? =
            apps.firstOrNull { it == last } ?: PLAYERS.firstNotNullOfOrNull { p -> apps.firstOrNull { it.startsWith(p) } } ?: apps.firstOrNull()
    }
}

/** Shows itself over the lock, asks for the unlocking and opens what was asked for. */
class UnlockActivity : Activity() {
    override fun onCreate(b: Bundle?) {
        super.onCreate(b)
        setShowWhenLocked(true)
        setTurnScreenOn(true)
        @Suppress("DEPRECATION")
        val i = intent.getParcelableExtra<Intent>("open")
        val k = getSystemService(KeyguardManager::class.java)
        if (i == null || k == null) { finish(); return }
        k.requestDismissKeyguard(this, object : KeyguardManager.KeyguardDismissCallback() {
            override fun onDismissSucceeded() {
                Notes.manager(this@UnlockActivity).cancel(Notes.ID_ACTION)
                runCatching { startActivity(i) }
                finish()
            }
            override fun onDismissCancelled() = finish()
            override fun onDismissError() = finish()
        })
    }
}

/** Reminders at a time: they ring on the phone and on Edith, also after a restart. */
object Reminders {
    fun add(c: Context, at: Long, text: String) {
        val s = Edith.of(c).store
        val r = Reminder((s.reminders.maxOfOrNull { it.id } ?: 0) + 1, at, text)
        s.reminders = (s.reminders + r).sortedBy { it.at }.takeLast(100)
        Edith.of(c).changed()
        schedule(c, r)
    }

    fun remove(c: Context, id: Int) {
        val e = Edith.of(c)
        e.store.reminders = e.store.reminders.filter { it.id != id }
        c.getSystemService(AlarmManager::class.java).cancel(intent(c, id))
        e.changed()
    }

    fun scheduleAll(c: Context) = Edith.of(c).store.reminders.forEach { schedule(c, it) }

    private fun intent(c: Context, id: Int) = PendingIntent.getBroadcast(c, id, Intent(c, Alarm::class.java).putExtra("id", id),
        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)

    private fun schedule(c: Context, r: Reminder) {
        val a = c.getSystemService(AlarmManager::class.java)
        try {
            a.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, r.at, intent(c, r.id))
        } catch (_: SecurityException) {
            a.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, r.at, intent(c, r.id))
        }
    }

    class Alarm : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            val e = Edith.of(c)
            val r = e.store.reminders.firstOrNull { it.id == i.getIntExtra("id", -1) } ?: return
            e.store.reminders = e.store.reminders.filter { it.id != r.id }
            e.changed()
            Notes.show(c, Notes.ID_REMINDER + r.id, Notes.build(c, Notes.URGENT, r.text, "Эдит еске салды", Notes.tap(c, Edith.openApp(c))).build())
            e.send(ToEdith.notify(0x40000000L + r.id, "Еске салу", r.text, ""))
            e.speaker.onEdith("Еске салу уақыты келді: ${r.text}.")
            // a process woken only for this may still be connecting to her
            if (e.now.value.link != Link.READY) e.io.schedule({ e.send(ToEdith.notify(0x40000000L + r.id, "Еске салу", r.text, "")) }, 8, TimeUnit.SECONDS)
        }
    }
}
