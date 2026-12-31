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
    fun run(a: Action?): String? = when (a) {
        null, is Action.OnEdith, is Action.Look -> null
        is Action.Name -> { edith.named(a.name); null }
        is Action.Route -> open(route(a.to), "Маршрут дайын", a.to) { edith.now.value.turn != null }
        is Action.Call -> call(a.who)
        is Action.Music -> music(a.what)
        is Action.Search -> open(web("https://www.google.com/search?q=" + Uri.encode(a.what)), "Іздеу дайын", a.what)
        is Action.Reminder -> remind(a)
        is Action.Player -> { edith.main.post { edith.music.command(a.command) }; null }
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

    /** What the owner asked for by voice begins without a touch of the phone: in a player that already runs when it takes
     *  requests, else in the music app, opened on this very song. */
    private fun music(what: String): String? {
        val wait = CompletableFuture<Boolean>()
        edith.main.post { wait.complete(edith.music.playFromSearch(what)) }
        if (runCatching { wait.get(2, TimeUnit.SECONDS) }.getOrDefault(false)) return null
        val i = Intent(MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH).putExtra(MediaStore.EXTRA_MEDIA_FOCUS, "vnd.android.cursor.item/*").putExtra(SearchManager.QUERY, what)
        val apps = c.packageManager.queryIntentActivities(i, 0).map { it.activityInfo.packageName }
        // one app by name: Android would ask which one otherwise, and nothing plays until the owner answers
        val app = choose(apps, edith.music.lastApp)
        val go = if (app != null) i.setPackage(app) else web("https://music.youtube.com/search?q=" + Uri.encode(what))
        return open(go, "Музыка дайын", what) { edith.music.playing }.also {
            edith.main.postDelayed({ if (!edith.music.playing) edith.music.command("play") }, 6000)
        }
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
        private val PLAYERS = listOf("com.google.android.apps.youtube.music", "com.spotify.music", "ru.yandex.music", "com.apple.android.music", "deezer.android.app", "com.vk.", "com.google.android.youtube")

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
