// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.Manifest
import android.annotation.SuppressLint
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.MediaPlayer
import android.media.RingtoneManager
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.provider.CalendarContract
import android.provider.ContactsContract
import android.telecom.TelecomManager
import android.telephony.TelephonyManager
import kotlinx.coroutines.flow.update
import kz.edith.app.Edith
import kz.edith.app.Link
import kz.edith.app.Notes
import kz.edith.app.link.ToEdith

fun Context.has(p: String) = checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED

/** Phone calls on Edith's screen: who rings, accept, hang up. */
class Calls : BroadcastReceiver() {
    @Suppress("DEPRECATION")
    override fun onReceive(c: Context, i: Intent) {
        if (i.action != TelephonyManager.ACTION_PHONE_STATE_CHANGED) return
        val e = Edith.of(c)
        val number = i.getStringExtra(TelephonyManager.EXTRA_INCOMING_NUMBER).orEmpty()
        h.removeCallbacksAndMessages(null)
        if (i.getStringExtra(TelephonyManager.EXTRA_STATE) != TelephonyManager.EXTRA_STATE_IDLE) e.jukebox.hold()
        when (i.getStringExtra(TelephonyManager.EXTRA_STATE)) {
            // it comes twice, first without the number: the second replaces the first
            TelephonyManager.EXTRA_STATE_RINGING -> h.postDelayed({
                e.send(ToEdith.call("incoming", Contacts.name(c, number) ?: number.ifEmpty { "Белгісіз нөмір" }, number))
            }, if (number.isEmpty()) 600 else 0)
            TelephonyManager.EXTRA_STATE_OFFHOOK -> e.send(ToEdith.call("start", "", ""))
            TelephonyManager.EXTRA_STATE_IDLE -> e.send(ToEdith.call("end", "", ""))
        }
    }

    companion object {
        private val h = Handler(Looper.getMainLooper())
        val PERMISSIONS = arrayOf(Manifest.permission.READ_PHONE_STATE, Manifest.permission.READ_CALL_LOG,
            Manifest.permission.ANSWER_PHONE_CALLS, Manifest.permission.READ_CONTACTS)

        @SuppressLint("MissingPermission")
        @Suppress("DEPRECATION")
        fun answer(c: Context, accept: Boolean) {
            if (!c.has(Manifest.permission.ANSWER_PHONE_CALLS)) return
            val t = c.getSystemService(TelecomManager::class.java) ?: return
            runCatching { if (accept) t.acceptRingingCall() else t.endCall() }
        }
    }
}

object Contacts {
    fun name(c: Context, number: String): String? {
        if (number.isEmpty() || !c.has(Manifest.permission.READ_CONTACTS)) return null
        val u = Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, Uri.encode(number))
        return runCatching {
            c.contentResolver.query(u, arrayOf(ContactsContract.PhoneLookup.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
        }.getOrNull()
    }

    /** The number of whoever the owner named: "Әлия" also finds "Әлия Сапарова". */
    fun number(c: Context, who: String): Pair<String, String>? {
        if (!c.has(Manifest.permission.READ_CONTACTS)) return null
        val all = ArrayList<Pair<String, String>>()
        runCatching {
            c.contentResolver.query(ContactsContract.CommonDataKinds.Phone.CONTENT_URI,
                arrayOf(ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME, ContactsContract.CommonDataKinds.Phone.NUMBER),
                null, null, null)?.use { while (it.moveToNext()) all += (it.getString(0) ?: continue) to (it.getString(1) ?: continue) }
        }
        return best(all, who)
    }

    fun best(all: List<Pair<String, String>>, who: String): Pair<String, String>? {
        fun norm(s: String) = s.lowercase().map { SAME[it] ?: it }.joinToString("").trim()
        val w = norm(who)
        if (w.isEmpty()) return null
        return all.firstOrNull { norm(it.first) == w }
            ?: all.firstOrNull { p -> norm(p.first).split(' ').any { it == w } }
            ?: all.firstOrNull { norm(it.first).startsWith(w) }
            // "Мамаға", "Әлияға": the name with a Kazakh ending
            ?: all.filter { p -> norm(p.first).length >= 3 && w.startsWith(norm(p.first)) }.maxByOrNull { it.first.length }
    }

    /** Names are often saved without the Kazakh letters. */
    private val SAME = mapOf('ә' to 'а', 'ғ' to 'г', 'қ' to 'к', 'ң' to 'н', 'ө' to 'о', 'ұ' to 'у', 'ү' to 'у', 'һ' to 'х', 'і' to 'и', 'ы' to 'и', 'ё' to 'е')
}

/** What plays on the phone, and the buttons for it. Main thread. */
class Music(private val c: Context, private val edith: Edith) {
    private var watched = false
    private var player: MediaController? = null
    private var said = ""
    private var all = emptyList<MediaController>()
    /** The app that played last, so that a song is asked for there again. */
    @Volatile var lastApp: String? = null
        private set
    /** Does the phone make music now? */
    val playing: Boolean get() = c.getSystemService(AudioManager::class.java)?.isMusicActive == true

    /** Asks a player that is already there to find the song and play it. false: none of them can. */
    fun playFromSearch(what: String): Boolean {
        // many players can and do not say so; the well known ones are asked in any case
        val p = all.firstOrNull { (it.playbackState?.actions ?: 0) and PlaybackState.ACTION_PLAY_FROM_SEARCH != 0L }
            ?: all.firstOrNull { x -> SEARCHERS.any { x.packageName.startsWith(it) } } ?: return false
        return runCatching { p.transportControls.playFromSearch(what, android.os.Bundle.EMPTY) }.isSuccess
    }

    /** What plays now, as the player calls it; "" when nothing does. */
    val playingNow: String get() = all.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING }?.metadata
        ?.let { "${it.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty()} ${it.getString(MediaMetadata.METADATA_KEY_ARTIST).orEmpty()}" }.orEmpty().trim()

    private val changes = object : MediaController.Callback() {
        override fun onMetadataChanged(m: MediaMetadata?) = tell()
        override fun onPlaybackStateChanged(s: PlaybackState?) = tell()
        override fun onSessionDestroyed() = choose(null)
    }

    fun watch(listener: ComponentName) {
        val m = c.getSystemService(MediaSessionManager::class.java) ?: return
        runCatching {
            if (!watched) m.addOnActiveSessionsChangedListener({ choose(it) }, listener)
            watched = true
            choose(m.getActiveSessions(listener))
        }
    }

    private fun choose(now: List<MediaController>?) {
        if (now != null) all = now
        val p = now?.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING } ?: now?.firstOrNull()
        if (p?.sessionToken == player?.sessionToken && p != null) return
        player?.unregisterCallback(changes)
        player = p
        p?.registerCallback(changes)
        tell()
    }

    private fun tell() {
        if (edith.jukebox.song != null) return   // Edith's own song is on her page now
        val p = player
        val m = p?.metadata
        val playing = p?.playbackState?.state == PlaybackState.STATE_PLAYING
        val track = m?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty()
        val artist = m?.getString(MediaMetadata.METADATA_KEY_ARTIST).orEmpty()
        if (playing) lastApp = p?.packageName
        val s = "$track|$artist|$playing"
        if (s == said) return
        said = s
        if (track.isNotEmpty()) edith.send(ToEdith.musicInfo(artist, track, ((m?.getLong(MediaMetadata.METADATA_KEY_DURATION) ?: 0) / 1000).toInt()))
        edith.send(ToEdith.musicState(playing))
    }

    /** The phone's player gives way to a song from Edith's loudspeaker. */
    fun quiet() { player?.takeIf { it.playbackState?.state == PlaybackState.STATE_PLAYING }?.transportControls?.pause() }

    /** ended: Edith's own song is over, its name must go from her page. */
    fun resend(ended: Boolean = false) {
        said = ""
        if (edith.jukebox.song != null) edith.jukebox.tell()
        else if (player != null) tell()
        else if (ended) edith.send(ToEdith.musicState(false))
    }

    fun command(cmd: String) {
        val a = c.getSystemService(AudioManager::class.java)
        val own = edith.jukebox
        if (own.song != null) when (cmd) {
            "play" -> { own.go(); return }
            "pause" -> { own.hold(); return }
            "playpause" -> { if (own.held) own.go() else own.hold(); return }
            "next", "previous" -> { own.stop(); return }
            "volumeup", "volumedown" -> { edith.onHerself(cmd.replace("volume", "volume:")); return }
        }
        when (cmd) {
            "volumeup" -> { a.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_RAISE, 0); return }
            "volumedown" -> { a.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_LOWER, 0); return }
        }
        val key = when (cmd) {
            "play" -> android.view.KeyEvent.KEYCODE_MEDIA_PLAY
            "pause" -> android.view.KeyEvent.KEYCODE_MEDIA_PAUSE
            "next" -> android.view.KeyEvent.KEYCODE_MEDIA_NEXT
            "previous" -> android.view.KeyEvent.KEYCODE_MEDIA_PREVIOUS
            "playpause" -> android.view.KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE
            else -> return
        }
        for (act in intArrayOf(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.ACTION_UP)) {
            val k = android.view.KeyEvent(act, key)
            player?.dispatchMediaButtonEvent(k) ?: a.dispatchMediaKeyEvent(k)
        }
    }

    private companion object {
        val SEARCHERS = listOf("com.google.android.apps.youtube.music", "com.spotify.music", "ru.yandex.music", "deezer.android.app", "com.apple.android.music")
    }
}

/** "Where is my phone?": rings out loud, also when the phone is silent. Main thread. */
class FindPhone(private val c: Context, private val edith: Edith) {
    private var player: MediaPlayer? = null
    private var volume = -1

    fun start() {
        if (player != null) return
        val a = c.getSystemService(AudioManager::class.java)
        val u = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE) ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM)
        player = runCatching {
            MediaPlayer().apply {
                setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ALARM).build())
                setDataSource(c, u)
                isLooping = true
                prepare()
                volume = a.getStreamVolume(AudioManager.STREAM_ALARM)
                runCatching { a.setStreamVolume(AudioManager.STREAM_ALARM, a.getStreamMaxVolume(AudioManager.STREAM_ALARM), 0) }
                start()
            }
        }.getOrNull()
        edith.now.update { it.copy(ringing = true) }
        Notes.show(c, Notes.ID_FIND, Notes.build(c, Notes.URGENT, "Эдит телефонды іздеп жатыр", "Тоқтату үшін бас", Notes.tap(c, Edith.openApp(c, "found"))).build())
        edith.main.postDelayed(timeout, 60000)
    }

    private val timeout = Runnable { stop() }

    fun stop() {
        edith.main.removeCallbacks(timeout)
        player?.run { runCatching { stop() }; release() }
        if (player != null && volume >= 0) runCatching { c.getSystemService(AudioManager::class.java).setStreamVolume(AudioManager.STREAM_ALARM, volume, 0) }
        player = null
        Notes.manager(c).cancel(Notes.ID_FIND)
        edith.now.update { it.copy(ringing = false) }
    }
}

/** Edith holds the next 16 events; she says which ones she has. */
object CalendarSync {
    private const val MAX = 16
    private const val DAY = 86400000L

    fun run(c: Context, e: Edith, has: List<Long>) {
        if (!c.has(Manifest.permission.READ_CALENDAR)) return
        val now = System.currentTimeMillis()
        val u = CalendarContract.Instances.CONTENT_URI.buildUpon()
        ContentUris.appendId(u, now)
        ContentUris.appendId(u, now + 14 * DAY)
        val keep = HashSet<Long>()
        val lines = ArrayList<String>()
        runCatching {
            c.contentResolver.query(u.build(), arrayOf(CalendarContract.Instances.EVENT_ID, CalendarContract.Instances.BEGIN,
                CalendarContract.Instances.END, CalendarContract.Instances.TITLE, CalendarContract.Instances.ALL_DAY),
                "${CalendarContract.Instances.VISIBLE} = 1", null, "${CalendarContract.Instances.BEGIN} ASC")?.use { q ->
                while (q.moveToNext() && keep.size < MAX) {
                    val title = q.getString(3).orEmpty()
                    val allDay = q.getInt(4) == 1
                    // all-day events are kept in UTC: move them to the local midnight
                    val begin = q.getLong(1).let { if (allDay) it - java.util.TimeZone.getDefault().getOffset(it) else it }
                    val seconds = (q.getLong(2) - q.getLong(1)) / 1000
                    // the time and title are part of the id, so a changed event is a new one
                    val id = (q.getLong(0) * 31 + begin / 1000 + seconds) * 31 + title.hashCode() and 0x1FFFFFFFFFFFFF
                    if (keep.add(id) && id !in has) lines += ToEdith.calendar(id, begin / 1000, seconds, title.ifBlank { "Оқиға" }, allDay)
                }
            } ?: return
        }.onFailure { return }
        for (id in has) if (id !in keep) e.send(ToEdith.calendarGone(id))
        lines.forEach(e::send)
    }

    fun poke(e: Edith) { if (e.now.value.link == Link.READY) e.send(ToEdith.calendarSync()) }
}
