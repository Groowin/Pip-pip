// SPDX-License-Identifier: MIT
package kz.edith.app

import android.Manifest
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kz.edith.app.phone.Guide
import kz.edith.app.phone.Reminders
import kz.edith.app.phone.Speech
import kz.edith.app.phone.Weather
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/** Keeps the app alive while Edith is paired, so that the link and the notifications work with the screen off. */
class EdithService : Service() {
    private val scope = MainScope()
    private var hears = false
    private var sees = false
    private var hourly: ScheduledFuture<*>? = null
    private var curious: ScheduledFuture<*>? = null
    private val clock = object : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) = Edith.of(c).sendTime()
    }

    override fun onBind(i: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        val e = Edith.of(this)
        sees = Guide.always(this)
        front(e.now.value)
        registerReceiver(clock, IntentFilter(Intent.ACTION_TIME_CHANGED).apply { addAction(Intent.ACTION_TIMEZONE_CHANGED) })
        scope.launch {
            e.now.map { it.link to it.battery / 5 }.distinctUntilChanged().collect { front(e.now.value) }
        }
        hourly = e.io.scheduleWithFixedDelay({
            if (e.now.value.link == Link.READY) { e.sendTime(); runCatching { Weather.send(e) } }
        }, 60, 60, TimeUnit.MINUTES)
        curious = e.io.scheduleWithFixedDelay({ runCatching { e.wonder() } }, 5, 5, TimeUnit.MINUTES)
        e.connect()
    }

    override fun onStartCommand(i: Intent?, flags: Int, id: Int): Int {
        if (Edith.of(this).store.device == null) { stopSelf(); return START_NOT_STICKY }
        // Android lets the phone's speech recognition work for a hidden app only with the microphone type, and that type
        // may be taken only while the app is open. Nothing here ever listens to the phone's microphone.
        val hear = hears || (MainActivity.visible && Speech.hearsEdith(this))
        // the same with where the phone is, unless the owner allowed it always
        val see = sees || Guide.always(this) || (MainActivity.visible && Guide.allowed(this))
        if (hear != hears || see != sees) { hears = hear; sees = see; front(Edith.of(this).now.value) }
        return START_STICKY
    }

    private fun front(s: Now) {
        val text = when (s.link) {
            Link.READY -> if (s.battery >= 0) "Қосулы, заряды ${s.battery}%" else "Қосулы"
            Link.UNPAIRED -> "Қайта қосу керек"
            else -> "Эдитті іздеп тұр"
        }
        val n = Notes.build(this, Notes.LINK, "Эдит", text, Notes.tap(this, Edith.openApp(this))).setOngoing(true).build()
        try {
            startForeground(Notes.ID_LINK, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE or
                (if (hears) ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE else 0) or (if (sees) ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION else 0))
        } catch (_: Exception) {
            if (sees) { sees = false; return front(s) }
            if (hears) { hears = false; return front(s) }   // the link matters more than the microphone type
            stopSelf()   // not allowed right now: the next opening of the app starts it again
        }
    }

    override fun onDestroy() {
        scope.cancel()
        hourly?.cancel(false)
        curious?.cancel(false)
        runCatching { unregisterReceiver(clock) }
        super.onDestroy()
    }

    companion object {
        fun mayConnect(c: Context) = Build.VERSION.SDK_INT < 31 ||
            c.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

        fun start(c: Context) {
            if (Edith.of(c).store.device == null || !mayConnect(c)) return
            runCatching { c.startForegroundService(Intent(c, EdithService::class.java)) }
        }
    }
}

/** After a restart of the phone or an update of the app: everything runs again without opening it. */
class BootReceiver : BroadcastReceiver() {
    override fun onReceive(c: Context, i: Intent) {
        Reminders.scheduleAll(c)
        EdithService.start(c)
        if (i.action == Intent.ACTION_MY_PACKAGE_REPLACED) {
            Notes.manager(c).cancel(Notes.ID_UPDATE)
            Notes.show(c, Notes.ID_UPDATE, Notes.build(c, Notes.UPDATE, "Эдит жаңарды", "Нұсқасы ${BuildConfig.VERSION_NAME}", Notes.tap(c, Edith.openApp(c))).build())
        }
    }
}
