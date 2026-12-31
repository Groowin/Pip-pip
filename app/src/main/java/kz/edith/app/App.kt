// SPDX-License-Identifier: MIT
package kz.edith.app

import android.app.Application
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import kz.edith.app.update.UpdateJob

class App : Application() {
    lateinit var edith: Edith
        private set

    override fun onCreate() {
        super.onCreate()
        edith = Edith(this)
        Notes.channels(this)
        UpdateJob.schedule(this)
        EdithService.start(this)
    }
}

/** The app's own notifications. */
object Notes {
    const val LINK = "link"
    const val URGENT = "urgent"
    const val UPDATE = "update"

    const val ID_LINK = 1
    const val ID_UPDATE = 2
    const val ID_FIND = 3
    const val ID_ACTION = 4
    const val ID_WAY = 5
    const val ID_REMINDER = 1000

    fun channels(c: Context) = manager(c).createNotificationChannels(listOf(
        NotificationChannel(LINK, "Эдитпен байланыс", NotificationManager.IMPORTANCE_MIN).apply { setShowBadge(false) },
        NotificationChannel(URGENT, "Маршрут, қоңырау, еске салу", NotificationManager.IMPORTANCE_HIGH),
        NotificationChannel(UPDATE, "Жаңартулар", NotificationManager.IMPORTANCE_DEFAULT),
    ))

    fun manager(c: Context): NotificationManager = c.getSystemService(NotificationManager::class.java)

    fun tap(c: Context, i: Intent, code: Int = i.filterHashCode()): PendingIntent =
        PendingIntent.getActivity(c, code, i, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)

    fun build(c: Context, channel: String, title: String, text: String?, open: PendingIntent): Notification.Builder =
        Notification.Builder(c, channel).setSmallIcon(R.drawable.ic_eyes).setColor(0xFFFFB454.toInt())
            .setContentTitle(title).setContentText(text).setContentIntent(open).setAutoCancel(true)
            .apply { if (text != null && text.length > 40) style = Notification.BigTextStyle().bigText(text) }

    fun action(c: Context, title: String, i: Intent): Notification.Action = Notification.Action.Builder(null, title,
        PendingIntent.getBroadcast(c, i.filterHashCode(), i, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)).build()

    fun show(c: Context, id: Int, n: Notification) = runCatching { manager(c).notify(id, n) }
}
