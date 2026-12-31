// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.app.Notification
import android.content.ComponentName
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Rect
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.util.Base64
import kotlinx.coroutines.flow.update
import kz.edith.app.Edith
import kz.edith.app.link.ToEdith

/** Reads the phone's notifications: messages go to Edith's screen, a map's notification becomes her arrow.
 *  Nothing of it is stored, logged or sent anywhere else. */
class Listener : NotificationListenerService() {
    private val edith by lazy { Edith.of(this) }
    private val h = Handler(Looper.getMainLooper())
    private val keys = object : LinkedHashMap<Long, String>() {
        override fun removeEldestEntry(e: Map.Entry<Long, String>) = size > 100
    }
    private val last = HashMap<String, Int>()   // the same text again is not news

    private var navKey: String? = null
    private var turn: Turn? = null
    private var icon: String? = null
    private var sentAt = 0L
    private val sendTurn = Runnable { sendTurnNow() }
    private val endTurn = Runnable {
        navKey = null
        turn = null
        if (edith.guide.on) return@Runnable
        edith.now.update { it.copy(turn = null) }
        edith.send(ToEdith.navEnd())
    }

    override fun onListenerConnected() {
        live = this
        edith.changed()
        edith.music.watch(ComponentName(this, Listener::class.java))
        runCatching { activeNotifications?.filter { Nav.isMap(it.packageName) }?.forEach { onNotificationPosted(it) } }
    }

    override fun onListenerDisconnected() {
        live = null
        edith.changed()
        requestRebind(ComponentName(this, Listener::class.java))
    }

    override fun onNotificationPosted(s: StatusBarNotification) {
        val n = s.notification ?: return
        if (s.packageName == packageName) return
        val x = n.extras
        val title = x.getCharSequence(Notification.EXTRA_TITLE)?.toString().orEmpty()
        val text = whole(n)
        val ongoing = s.isOngoing || n.flags and Notification.FLAG_FOREGROUND_SERVICE != 0
        if (Nav.isMap(s.packageName) && ongoing) {
            if (edith.guide.on) return   // Edith leads the way herself
            val sub = x.getCharSequence(Notification.EXTRA_SUB_TEXT)?.toString().orEmpty()
            val short = x.getCharSequence(Notification.EXTRA_TEXT)?.toString().orEmpty()
            lastMap = "$title | $short | $sub"
            map(s.key, Nav.parse(title, short, sub), n)
            return
        }
        if (ongoing || n.flags and Notification.FLAG_GROUP_SUMMARY != 0 || (title.isBlank() && text.isBlank())) return
        if (n.category in QUIET || x.containsKey(Notification.EXTRA_MEDIA_SESSION)) return
        if (n.category == Notification.CATEGORY_CALL && isDialer(s.packageName)) return   // Calls does it
        val ranking = Ranking()
        if (currentRanking?.getRanking(s.key, ranking) == true && ranking.importance < android.app.NotificationManager.IMPORTANCE_DEFAULT) return

        val apps = edith.store.apps()
        if (s.packageName !in apps) { edith.store.setApp(s.packageName, true); edith.changed() }
        if (!edith.store.notifications || apps[s.packageName] == false) return
        val hash = (title + "\n" + text).hashCode()
        if (last.put(s.key, hash) == hash) return
        if (last.size > 300) last.clear()
        val id = s.key.hashCode().toLong() and 0x7FFFFFFF
        keys[id] = s.key
        edith.send(ToEdith.notify(id, appName(s.packageName), title, text, max = edith.textMax))
    }

    override fun onNotificationRemoved(s: StatusBarNotification) {
        if (s.key == navKey) {   // maps take it down and put it up again now and then
            h.removeCallbacks(endTurn)
            h.postDelayed(endTurn, 4000)
            return
        }
        last.remove(s.key)
        val id = s.key.hashCode().toLong() and 0x7FFFFFFF
        if (keys.remove(id) != null) edith.send(ToEdith.notifyGone(id))
    }

    fun dismiss(id: Long) { keys.remove(id)?.let { cancelNotification(it) } }

    private fun map(key: String, t: Turn?, n: Notification) {
        if (t == null) return
        h.removeCallbacks(endTurn)
        navKey = key
        val pic = n.getLargeIcon()?.loadDrawable(this)?.let { d ->
            val b = Bitmap.createBitmap(ICON_IN, ICON_IN, Bitmap.Config.ARGB_8888)
            d.setBounds(0, 0, ICON_IN, ICON_IN)
            d.draw(Canvas(b))
            Arrow.pack(b)?.let { Base64.encodeToString(it, Base64.NO_WRAP) }
        }
        if (t == turn && pic == icon) return
        turn = t
        icon = pic
        edith.now.update { it.copy(turn = t) }
        h.removeCallbacks(sendTurn)
        h.postDelayed(sendTurn, maxOf(0, sentAt + 1000 - Edith.uptime()))   // at most one a second: the newest
    }

    private fun sendTurnNow() {
        val t = turn ?: return
        if (edith.guide.on) return
        sentAt = Edith.uptime()
        edith.send(ToEdith.nav(t.street, t.distance, t.eta, t.action, icon))
    }

    fun resendTurn() = sendTurnNow()

    /** The text as long as the phone itself can show it: the last messages of a talk, or the big text. */
    private fun whole(n: Notification): String {
        val x = n.extras
        @Suppress("DEPRECATION")
        val messages = runCatching { Notification.MessagingStyle.Message.getMessagesFromBundleArray(x.getParcelableArray(Notification.EXTRA_MESSAGES)) }.getOrNull()
        val group = x.getBoolean(Notification.EXTRA_IS_GROUP_CONVERSATION)
        val talk = messages.orEmpty().takeLast(4).mapNotNull { m ->
            val t = m.text?.toString()?.trim().orEmpty()
            if (t.isEmpty()) null else if (group && m.senderPerson?.name != null) "${m.senderPerson!!.name}: $t" else t
        }.joinToString("\n")
        val lines = x.getCharSequenceArray(Notification.EXTRA_TEXT_LINES)?.joinToString("\n").orEmpty()
        fun s(k: String) = x.getCharSequence(k)?.toString().orEmpty()
        return listOf(talk, s(Notification.EXTRA_BIG_TEXT), lines, s(Notification.EXTRA_TEXT)).maxByOrNull { it.length }.orEmpty()
    }

    private fun isDialer(pkg: String) = pkg == getSystemService(android.telecom.TelecomManager::class.java)?.defaultDialerPackage || "dialer" in pkg || "incallui" in pkg

    private fun appName(pkg: String) = appName(this, pkg)

    companion object {
        private const val ICON_IN = 176
        private val QUIET = setOf(Notification.CATEGORY_TRANSPORT, Notification.CATEGORY_PROGRESS, Notification.CATEGORY_SERVICE, Notification.CATEGORY_SYSTEM)

        /** Runs while the owner lets the app read notifications. Main thread. */
        var live: Listener? = null
            private set
        /** The last map notification as it came, for the check in the settings. Only in memory. */
        @Volatile var lastMap: String = ""

        fun allowed(c: Context): Boolean = Settings.Secure.getString(c.contentResolver, "enabled_notification_listeners")
            ?.split(':')?.any { ComponentName.unflattenFromString(it)?.packageName == c.packageName } == true

        fun appName(c: Context, pkg: String): String = runCatching {
            c.packageManager.getApplicationLabel(c.packageManager.getApplicationInfo(pkg, 0)).toString()
        }.getOrDefault(pkg.substringAfterLast('.'))
    }
}

/** Finds the arrow in the picture of a map's notification, whatever its colours are. */
object Arrow {
    fun pack(b: Bitmap): ByteArray? {
        val w = b.width
        val h = b.height
        val px = IntArray(w * h)
        b.getPixels(px, 0, w, 0, 0, w, h)
        val cover = IntArray(px.size)
        val around = px[w / 2 + 2 * w]   // the top edge: rounded pictures have clear corners
        val solid = around ushr 24 > 200
        for (i in px.indices) {
            val a = px[i] ushr 24
            cover[i] = if (!solid) a else {
                val d = maxOf(kotlin.math.abs((px[i] shr 16 and 255) - (around shr 16 and 255)),
                    kotlin.math.abs((px[i] shr 8 and 255) - (around shr 8 and 255)), kotlin.math.abs((px[i] and 255) - (around and 255)))
                (d * 2).coerceAtMost(255) * a / 255
            }
        }
        val r = Rect(w, h, -1, -1)
        for (y in 0 until h) for (x in 0 until w) if (cover[y * w + x] > 60) {
            r.left = minOf(r.left, x); r.right = maxOf(r.right, x); r.top = minOf(r.top, y); r.bottom = maxOf(r.bottom, y)
        }
        if (r.right < 0 || (r.right - r.left) < w / 12 && (r.bottom - r.top) < h / 12) return null
        // the arrow fills the square, in its own proportions; each pixel is the mean of its area
        val side = maxOf(r.width(), r.height()) + 1f
        val x0 = r.exactCenterX() + .5f - side / 2
        val y0 = r.exactCenterY() + .5f - side / 2
        val n = Nav.ICON
        val out = IntArray(n * n) { i ->
            var sum = 0
            for (sy in 0 until 4) for (sx in 0 until 4) {
                val x = (x0 + (i % n + (sx + .5f) / 4) * side / n).toInt()
                val y = (y0 + (i / n + (sy + .5f) / 4) * side / n).toInt()
                if (x in 0 until w && y in 0 until h) sum += cover[y * w + x]
            }
            sum / 16
        }
        return Nav.pack(out)
    }
}
