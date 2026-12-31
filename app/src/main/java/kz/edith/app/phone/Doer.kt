// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.app.AlarmManager
import android.app.KeyguardManager
import android.app.PendingIntent
import android.app.SearchManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.AlarmClock
import android.provider.MediaStore
import android.provider.Settings
import kz.edith.app.*
import kz.edith.app.ai.Action
import kz.edith.app.link.ToEdith
import java.time.LocalDateTime
import java.time.ZoneId
import java.util.concurrent.TimeUnit

/** Does what the owner asked for. Returns another line to say when it could not. */
class Doer(private val c: Context, private val edith: Edith) {
    fun run(a: Action?): String? = when (a) {
        null, is Action.OnEdith, is Action.Look -> null
        is Action.Name -> { edith.named(a.name); null }
        is Action.Route -> open(route(a.to), "Маршрут дайын", a.to)
        is Action.Call -> call(a.who)
        is Action.Music -> open(Intent(MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH)
            .putExtra(MediaStore.EXTRA_MEDIA_FOCUS, "vnd.android.cursor.item/*").putExtra(SearchManager.QUERY, a.what)
            .takeIf { it.resolveActivity(c.packageManager) != null }
            ?: web("https://music.youtube.com/search?q=" + Uri.encode(a.what)), "Музыка дайын", a.what)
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

    /** Opens it now when Android lets a hidden app do so; a notification does it with one tap otherwise. */
    private fun open(i: Intent, title: String, text: String): String? {
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val direct = MainActivity.visible || Settings.canDrawOverlays(c)
        val locked = c.getSystemService(KeyguardManager::class.java)?.isKeyguardLocked == true
        val opened = direct && runCatching { c.startActivity(i) }.isSuccess
        if (opened && !locked) return null
        Notes.show(c, Notes.ID_ACTION, Notes.build(c, Notes.URGENT, title, text, Notes.tap(c, i, title.hashCode())).build())
        return if (locked) null else "$title. Телефондағы хабарламаны бас."
    }

    private fun remind(a: Action.Reminder): String? {
        val at = runCatching { LocalDateTime.parse(a.at).atZone(ZoneId.systemDefault()).toInstant().toEpochMilli() }.getOrNull()
        if (at == null || at < System.currentTimeMillis()) return "Ол уақыт өтіп кеткен. Қай кезде еске салайын?"
        Reminders.add(c, at, a.text)
        return null
    }

    /** The owner asked on the phone for something Edith does: a clock works here too, the rest is told to her. */
    fun onEdithFromPhone(text: String) {
        val v = text.substringAfter(':')
        val i = when (text.substringBefore(':')) {
            "timer" -> Intent(AlarmClock.ACTION_SET_TIMER).putExtra(AlarmClock.EXTRA_LENGTH, v.toInt())
            "alarm" -> Intent(AlarmClock.ACTION_SET_ALARM).putExtra(AlarmClock.EXTRA_HOUR, v.substringBefore(':').toInt()).putExtra(AlarmClock.EXTRA_MINUTES, v.substringAfter(':').toInt())
            else -> return
        }
        open(i.putExtra(AlarmClock.EXTRA_SKIP_UI, true), "Сағат", "Таймер не ояту")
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
