package kz.edith.app

import android.Manifest
import android.app.Notification
import android.content.Intent
import android.os.Looper
import android.os.Process
import android.service.notification.StatusBarNotification
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.test.core.app.ApplicationProvider
import kz.edith.app.ai.Action
import kz.edith.app.phone.*
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowSettings
import java.time.LocalDateTime

/** The whole app as it starts on a phone: the real Application, activity and services. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [29, 34], qualifiers = "w393dp-h852dp-xhdpi")
class AppTest {
    @get:Rule val rule = createAndroidComposeRule<MainActivity>()
    private val app get() = ApplicationProvider.getApplicationContext<App>()

    @Test fun startsAndEveryTabOpens() {
        rule.onNodeWithText("Эдит қосылмаған").assertExists()
        rule.onNodeWithText("Сөйлесу").performClick(); rule.onNodeWithText("ЖИ қосу").assertExists().performClick()
        rule.onNodeWithText("Gemini кілті").assertExists()
        rule.onNodeWithText("Рұқсаттар").performScrollTo()
    }

    @Test fun theServiceRunsOnceEdithIsPaired() {
        shadowOf(app).grantPermissions(Manifest.permission.BLUETOOTH_CONNECT)
        app.edith.store.device = "AA:BB:CC:DD:EE:FF"
        val s = Robolectric.buildService(EdithService::class.java).create().startCommand(0, 1).get()
        assertNotNull(shadowOf(s).lastForegroundNotification)
        assertEquals(Link.SEARCHING, app.edith.now.value.link)
        app.edith.onReady(true); app.edith.onLine("{\"t\":\"status\",\"bat\":61,\"chg\":1}")
        assertEquals(61, app.edith.now.value.battery)
        app.edith.onLine("{\"t\":\"voice\",\"n\":\"start\"}"); assertTrue(app.edith.now.value.listening)
        app.edith.onLine("{\"t\":\"voice\",\"n\":\"end\",\"samples\":5,\"st\":{}}"); assertFalse(app.edith.now.value.listening)
        app.edith.onLost(); assertEquals(Link.SEARCHING, app.edith.now.value.link)
    }

    /** A drive with a slow street, a wrong turn and a phone that runs empty: what reaches Edith. */
    @Test fun theLiveMapGoesAlong() {
        val e = app.edith
        val out = ArrayList<org.json.JSONObject>()
        val way = Way(doubleArrayOf(43.24, 43.26), doubleArrayOf(76.94, 76.94), listOf(Way.Step(2224.0, "finish", "Арбат")), 2224.0, 200.0)
        val asked = ArrayList<String>()
        var net = false
        val g = Guide(app, e, { l -> out += org.json.JSONObject(l.substringAfter("GB(").substringBeforeLast(")")) }, { w, f, walk ->
            Streets(w, f, walk) { _, q -> asked += q; """{"elements":[{"type":"way","tags":{"highway":"primary","maxspeed":"40"},"geometry":[{"lat":43.24,"lon":76.94},{"lat":43.26,"lon":76.94}]}]}""" }
        }) { _, _, _, _ -> if (net) way else throw java.io.IOException("no net") }
        fun fix(metres: Int, east: Double = 0.0, kmh: Float = 54f) = android.location.Location("gps").apply {
            latitude = 43.24 + metres / 111_195.0; longitude = 76.94 + east; accuracy = 5f; speed = kmh / 3.6f; bearing = 90f
        }
        fun kinds() = out.map { it.getString("t") }.filter { it != "nav" }
        fun go(l: android.location.Location) { out.clear(); g.moved(l); Thread.sleep(60); shadowOf(Looper.getMainLooper()).idle() }
        e.now.value = e.now.value.copy(firmware = "2.5.0")
        g.begin(Place("Арбат", 43.26, 76.94), Trip(way, false), fix(0)); go(fix(15))
        assertTrue(out.none { it.getString("t") in setOf("map", "pos") } && asked.isEmpty())       // her firmware knows no map
        e.now.value = e.now.value.copy(firmware = "2.6.0")
        go(fix(30)); assertEquals(listOf("map", "pos"), kinds())
        go(fix(45)); assertEquals(listOf("map", "pos"), kinds())    // the streets came
        val p = out.last()
        assertEquals(1, asked.size); assertEquals(54, p.getInt("kmh")); assertEquals(40, p.getInt("limit")); assertTrue(p.getBoolean("over")); assertEquals(0, p.getInt("dir"))
        assertFalse(p.has("low"))
        shadowOf(app.getSystemService(android.os.BatteryManager::class.java)).setIntProperty(android.os.BatteryManager.BATTERY_PROPERTY_CAPACITY, 9)
        go(fix(60, kmh = 30f)); assertEquals(listOf("pos"), kinds())
        assertEquals(9, out.last().getInt("low")); assertFalse(out.last().has("over"))
        repeat(5) { go(fix(60, .003)) }                       // the wrong street: she still knows where and how fast
        assertEquals(90, out.last().getInt("dir")); assertTrue(out.last().getDouble("x") > 200)
        assertTrue(kinds() == listOf("pos"))
        net = true; shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofSeconds(16))
        go(fix(60, .003)); go(fix(75))                        // another way: another number, with its own streets
        assertEquals(2, out.last().getInt("id")); assertEquals(listOf("map", "pos"), kinds())
        g.resend(); go(fix(75)); assertTrue(out.any { it.getString("t") == "map" })
        g.stop(); shadowOf(Looper.getMainLooper()).idle(); assertFalse(g.on)
        out.clear(); g.moved(fix(90)); assertTrue(out.isEmpty())
    }

    private fun posted(pkg: String, id: Int, ongoing: Boolean, title: String, text: String, sub: String) = StatusBarNotification(pkg, pkg, id, null, 1, 1, 0,
        Notification.Builder(app, "x").setSmallIcon(R.drawable.ic_eyes).setContentTitle(title).setContentText(text).setSubText(sub).setOngoing(ongoing).build(), Process.myUserHandle(), 0)

    @Test fun aMapBecomesATurnAndGoesAway() {
        val l = Robolectric.buildService(Listener::class.java).create().get()
        val n = posted("com.google.android.apps.maps", 1, true, "150 м", "Абай даңғылы", "13 мин · 4,6 км · 11:55")
        l.onNotificationPosted(n)
        assertEquals(Turn("150 м", "Абай даңғылы", "11:55"), app.edith.now.value.turn)
        l.onNotificationRemoved(n)
        shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofSeconds(5))
        assertNull(app.edith.now.value.turn)
        l.onNotificationPosted(posted("org.telegram", 2, false, "Әлия", "Сәлем", ""))
        assertEquals(mapOf("org.telegram" to true), app.edith.store.apps())
    }

    @Test fun remindersRingOnceAndOldOnesAreRefused() {
        val d = Doer(app, app.edith)
        assertNotNull(d.run(Action.Reminder("2020-01-01T10:00", "ескі")))
        assertNull(d.run(Action.Reminder(LocalDateTime.now().plusHours(1).withSecond(0).withNano(0).toString(), "Дәрі ішу")))
        val r = app.edith.store.reminders.single()
        Reminders.Alarm().onReceive(app, Intent().putExtra("id", r.id))
        assertTrue(app.edith.store.reminders.isEmpty())
        assertNotNull(shadowOf(Notes.manager(app)).getNotification(Notes.ID_REMINDER + r.id))
    }

    @Test fun aRouteOpensOrWaitsInANotification() {
        ShadowSettings.setCanDrawOverlays(true)
        assertNull(Doer(app, app.edith).run(Action.Route("Арбат, Алматы")))
        until { shadowOf(app).peekNextStartedActivity() != null }
        val i = shadowOf(app).nextStartedActivity
        assertTrue(i.dataString!!.contains("%D0%90%D1%80%D0%B1%D0%B0%D1%82"))
        rule.activityRule.scenario.moveToState(androidx.lifecycle.Lifecycle.State.CREATED)
        ShadowSettings.setCanDrawOverlays(false)
        assertNull(Doer(app, app.edith).run(Action.Route("Арбат")))
        until { app.edith.store.talk.lastOrNull()?.line?.contains("Өзі ашсын") == true }
        assertNotNull(shadowOf(Notes.manager(app)).getNotification(Notes.ID_ACTION))
    }

    /** Without a key: a recording goes to the phone's recogniser, its words to Rules, and the timer starts. */
    @Test fun aRecordingIsAnsweredWithoutAKey() {
        shadowOf(app).grantPermissions(Manifest.permission.RECORD_AUDIO)
        val google = android.content.ComponentName("com.google.android.googlequicksearchbox", "Recogniser")
        shadowOf(app.packageManager).addServiceIfNotPresent(google)
        shadowOf(app.packageManager).addIntentFilterForService(google, android.content.IntentFilter(android.speech.RecognitionService.SERVICE_INTERFACE))
        assertEquals(android.os.Build.VERSION.SDK_INT >= 33, Speech.hearsEdith(app))
        app.edith.askHere(ByteArray(44 + 32000), null)
        if (android.os.Build.VERSION.SDK_INT >= 33) {
            until { org.robolectric.shadows.ShadowSpeechRecognizer.getLatestSpeechRecognizer() != null }
            val r = shadowOf(org.robolectric.shadows.ShadowSpeechRecognizer.getLatestSpeechRecognizer())
            until { r.lastRecognizerIntent != null }
            assertEquals("kk-KZ", r.lastRecognizerIntent.getStringExtra(android.speech.RecognizerIntent.EXTRA_LANGUAGE))
            assertTrue(r.lastRecognizerIntent.hasExtra(android.speech.RecognizerIntent.EXTRA_AUDIO_SOURCE))
            r.triggerOnResults(android.os.Bundle().apply { putStringArrayList(android.speech.SpeechRecognizer.RESULTS_RECOGNITION, arrayListOf("5 минутқа таймер қой")) })
        }
        until { !app.edith.now.value.thinking && app.edith.store.talk.isNotEmpty() }
        val t = app.edith.store.talk.last()
        if (android.os.Build.VERSION.SDK_INT >= 33) { assertEquals("5 минутқа таймер қой", t.heard); assertTrue(t.line.contains("5 минут")) }
        else assertTrue(t.line, t.line.contains("Android 13"))
    }

    /** The answer to a question that was overtaken by another one is thrown away. */
    @Test @Config(sdk = [34]) fun aLateAnswerIsNotGivenToTheNextQuestion() {
        shadowOf(app).grantPermissions(Manifest.permission.RECORD_AUDIO)
        val google = android.content.ComponentName("com.google.android.googlequicksearchbox", "Recogniser")
        shadowOf(app.packageManager).addServiceIfNotPresent(google)
        shadowOf(app.packageManager).addIntentFilterForService(google, android.content.IntentFilter(android.speech.RecognitionService.SERVICE_INTERFACE))
        app.edith.askHere(ByteArray(44 + 32000), null)
        until { org.robolectric.shadows.ShadowSpeechRecognizer.getLatestSpeechRecognizer()?.let { shadowOf(it).lastRecognizerIntent } != null }
        app.edith.askHere(null, listOf("10 минутқа таймер қой"))
        until { app.edith.store.talk.isNotEmpty() }
        shadowOf(org.robolectric.shadows.ShadowSpeechRecognizer.getLatestSpeechRecognizer())
            .triggerOnResults(android.os.Bundle().apply { putStringArrayList(android.speech.SpeechRecognizer.RESULTS_RECOGNITION, arrayListOf("5 минутқа таймер қой")) })
        val end = System.currentTimeMillis() + 700
        until { System.currentTimeMillis() > end }
        assertEquals(listOf("10 минутқа таймер қой"), app.edith.store.talk.map { it.heard })
    }

    /** "Үй" is kept on the phone and found again however it is said. */
    @Test fun namedPlacesAreKept() {
        val s = app.edith.store
        s.keepPlace(Place("үй", 43.24, 76.94)); s.keepPlace(Place("үй", 43.25, 76.95)); s.keepPlace(Place("жұмыс", 43.2, 76.9))
        assertEquals(43.25, s.placeOf("Үйім")!!.lat, 0.0); assertEquals("жұмыс", s.placeOf("жұмысқа")!!.name); assertNull(s.placeOf("Арбат")); assertNull(s.placeOf("үйдің жанындағы дүкен"))
    }

    private fun until(ok: () -> Boolean) {
        val end = System.currentTimeMillis() + 8000
        while (!ok()) { assertTrue("too long", System.currentTimeMillis() < end); shadowOf(Looper.getMainLooper()).idle(); Thread.sleep(20) }
    }

    /** The installer's answers, as they come back to the app. */
    @Test fun anUpdateGoesToAndroidsInstaller() {
        val f = java.io.File.createTempFile("edith", ".apk").apply { writeBytes(ByteArray(5000)) }
        val inst = app.packageManager.packageInstaller
        val id = kz.edith.app.update.Updater.commit(app, f)
        val r = kz.edith.app.update.Release(2, "1.0.1", "edith-1.0.1.apk", "0".repeat(64), 5000, emptyList())
        val u = kz.edith.app.update.Updater
        assertTrue(id > 0 && inst.getSessionInfo(id)?.appPackageName.let { it == null || it == app.packageName })
        fun back(status: Int, ask: Intent? = null) = kz.edith.app.update.Updater.Result().onReceive(app, Intent().putExtra(android.content.pm.PackageInstaller.EXTRA_STATUS, status).putExtra(Intent.EXTRA_INTENT, ask))
        u.state.value = kz.edith.app.update.Updater.State.Installing(r)
        back(android.content.pm.PackageInstaller.STATUS_PENDING_USER_ACTION, Intent("confirm"))
        assertEquals("confirm", shadowOf(app).nextStartedActivity.action)
        back(android.content.pm.PackageInstaller.STATUS_FAILURE_ABORTED)
        assertEquals(kz.edith.app.update.Updater.State.Found(r), u.state.value)
        rule.onNodeWithText("Жаңа нұсқа 1.0.1").assertExists()
        BootReceiver().onReceive(app, Intent(Intent.ACTION_MY_PACKAGE_REPLACED))
        assertNotNull(shadowOf(Notes.manager(app)).getNotification(Notes.ID_UPDATE))
        u.state.value = kz.edith.app.update.Updater.State.Idle
    }

    /** A song begins in the music app without a question which app, and a paired Edith is leave enough to open it. */
    @Test fun aSongOpensInThePlayerItself() {
        assertEquals("com.spotify.music", Doer.choose(listOf("a.b", "com.spotify.music", "com.google.android.apps.youtube.music"), "com.spotify.music"))
        assertEquals("com.google.android.apps.youtube.music", Doer.choose(listOf("a.b", "com.google.android.youtube", "com.google.android.apps.youtube.music"), null))
        assertEquals("a.b", Doer.choose(listOf("a.b"), "gone")); assertNull(Doer.choose(emptyList(), null))
        val yt = android.content.ComponentName("com.google.android.apps.youtube.music", "Search")
        shadowOf(app.packageManager).addActivityIfNotPresent(yt)
        shadowOf(app.packageManager).addIntentFilterForActivity(yt, android.content.IntentFilter(android.provider.MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH).apply { addCategory(Intent.CATEGORY_DEFAULT) })
        ShadowSettings.setCanDrawOverlays(true)
        assertNull(offMain { Doer(app, app.edith).run(Action.Music("Jingle Bells")) })
        until { shadowOf(app).peekNextStartedActivity() != null }
        val i = shadowOf(app).nextStartedActivity
        assertEquals("com.google.android.apps.youtube.music", i.`package`); assertEquals("Jingle Bells", i.getStringExtra(android.app.SearchManager.QUERY))
    }

    /** As in the app, where an answer is carried out away from the main thread. */
    private fun offMain(f: () -> String?): String? {
        val r = java.util.concurrent.CompletableFuture<String?>()
        kotlin.concurrent.thread { r.complete(f()) }
        until { r.isDone }
        return r.get()
    }

    @Test fun aLockedPhoneAsksForTheUnlocking() {
        shadowOf(app.getSystemService(android.app.KeyguardManager::class.java)).setKeyguardLocked(true)
        ShadowSettings.setCanDrawOverlays(true)
        assertNull(Doer(app, app.edith).run(Action.Route("Арбат")))
        until { shadowOf(app).peekNextStartedActivity() != null && shadowOf(Notes.manager(app)).getNotification(Notes.ID_ACTION) != null }
        val i = shadowOf(app).nextStartedActivity
        assertEquals("kz.edith.app.phone.UnlockActivity", i.component!!.className)
        assertNotNull(shadowOf(Notes.manager(app)).getNotification(Notes.ID_ACTION))
    }
}
