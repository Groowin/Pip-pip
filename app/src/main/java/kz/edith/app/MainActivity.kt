// SPDX-License-Identifier: MIT
package kz.edith.app

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanResult
import android.companion.AssociationInfo
import android.companion.AssociationRequest
import android.companion.BluetoothLeDeviceFilter
import android.companion.CompanionDeviceManager
import android.content.ActivityNotFoundException
import android.content.ComponentName
import android.content.Intent
import android.content.IntentSender
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import kz.edith.app.ai.Brain
import kz.edith.app.ai.Compat
import kz.edith.app.ai.Gemini
import kz.edith.app.link.ToEdith
import kz.edith.app.link.VoiceClip
import kz.edith.app.phone.*
import kz.edith.app.ui.*
import kz.edith.app.update.Release
import kz.edith.app.update.Updater
import java.util.regex.Pattern

class MainActivity : ComponentActivity() {
    private val edith by lazy { Edith.of(this) }
    /** Grows when the owner comes back: a permission may have changed meanwhile. */
    private val visits = mutableIntStateOf(0)
    private val tab = mutableStateOf(Tab.HOME)
    private val keyState = mutableStateOf<String?>(null)
    private val recording = mutableStateOf(false)
    private var wanted: Release? = null

    private val grant: androidx.activity.result.ActivityResultLauncher<Array<String>> = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { got ->
        visits.intValue++
        if (got[Manifest.permission.READ_CALENDAR] == true) CalendarSync.poke(edith)
        if (got[Manifest.permission.BLUETOOTH_CONNECT] == true || (Build.VERSION.SDK_INT < 31 && pairing)) pair()
        else if (got[Manifest.permission.BLUETOOTH_CONNECT] == false) say("Bluetooth рұқсатынсыз Эдит қосылмайды.")
        if (got[Manifest.permission.RECORD_AUDIO] == true) {
            edith.sendAi()
            EdithService.start(this)
            if (talking) record()
        }
        talking = false
        if (got[Manifest.permission.ACCESS_FINE_LOCATION] == true || got[Manifest.permission.ACCESS_COARSE_LOCATION] == true) {
            EdithService.start(this)
            if (moreWay) { moreWay = false; actions.allowWay() }
        }
        // refused for good: Android does not ask any more, so show where it is switched on
        if (got.isNotEmpty() && got.values.none { it } && got.keys.none { shouldShowRequestPermissionRationale(it) } && Manifest.permission.ACCESS_BACKGROUND_LOCATION !in got && got.keys != setOf(Manifest.permission.POST_NOTIFICATIONS))
            appPage("Рұқсатты осы жерден аш: Рұқсаттар.")
    }
    private var pairing = false
    private var talking = false
    private var moreWay = false
    private val chosen = registerForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) { r ->
        val a = if (r.resultCode == Activity.RESULT_OK) r.data?.let(::address) else null
        if (a != null) use(a) else if (r.resultCode != Activity.RESULT_OK) goBack(null)
    }
    private val blueOn = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) { r ->
        if (r.resultCode == Activity.RESULT_OK) pair()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge(SystemBarStyle.dark(0), SystemBarStyle.dark(0))
        setContent { EdithTheme { Screen() } }
        opened(intent)
    }

    override fun onNewIntent(intent: Intent) { super.onNewIntent(intent); opened(intent) }

    private fun opened(i: Intent) {
        if (i.getBooleanExtra("found", false)) edith.finder.stop()
        val update = i.getBooleanExtra("update", false)
        i.removeExtra("update")
        i.removeExtra("found")
        edith.speaker.fetchIfFree()
        edith.io.execute {
            Updater.check(applicationContext, quiet = true, tell = false)
            // the owner tapped "new version" in the notification: that was the yes
            if (update) (Updater.state.value as? Updater.State.Found)?.let { f -> runOnUiThread { install(f.r) } }
        }
    }

    override fun onResume() {
        super.onResume()
        visible = true
        visits.intValue++
        EdithService.start(this)
        val w = wanted
        wanted = null
        if (w != null && Updater.mayInstall(this)) install(w)
    }

    override fun onPause() { visible = false; enough(); super.onPause() }

    @Composable
    private fun Screen() {
        val now by edith.now.collectAsState()
        val update by Updater.state.collectAsState()
        val voice by edith.speaker.state.collectAsState()
        val visit = visits.intValue
        Column(Modifier.fillMaxSize().background(C.bg)) {
            Box(Modifier.weight(1f)) {
                when (tab.value) {
                    Tab.HOME -> HomeScreen(now, update, remember(visit, now.stored, now.link) { steps(now) }, remember(now.stored) { edith.store.reminders },
                        ::install, ::pair, { edith.send(ToEdith.find(true)) }, { edith.finder.stop() }, { Reminders.remove(this@MainActivity, it) })
                    Tab.TALK -> TalkScreen(remember(now.stored) { edith.store.talk }, remember(now.stored) { edith.store.aiOn }, now.thinking, recording.value,
                        ::mic, { edith.askHere(null, listOf(it)) }, { tab.value = Tab.SETTINGS })
                    Tab.SETTINGS -> SettingsScreen(now, remember(visit, now.stored, keyState.value) { settings() }, update, voice, BuildConfig.VERSION_NAME, actions)
                }
            }
            Tabs(tab.value) { tab.value = it }
        }
    }

    // --- what is still missing ---

    private fun steps(now: Now): List<Step> = buildList {
        if (now.link == Link.NONE) return@buildList   // first Edith herself
        if (edith.store.owner.isBlank()) add(Step("Танысайық", "Атыңды жаз: Эдит сені атыңмен атайды.", "Атымды жазу") { tab.value = Tab.SETTINGS })
        if (!Listener.allowed(this@MainActivity)) add(Step("Хабарламаны көрсету", "Хабарлама, карта бағыты және музыка Эдит экранына шығады. Тізімнен «Эдит» дегенді қос.",
            "Рұқсат беру", if (Build.VERSION.SDK_INT >= 33) "«Шектеулі параметр» деп шықса: төмендегі бетті аш, оң жақ жоғарғы ⋮ белгісінен «Шектеулі параметрлерге рұқсат беру» дегенді бас, сосын қайта кел." else null,
            if (Build.VERSION.SDK_INT >= 33) "Қосымша беті" else null, { appPage(null) }) { actions.allowListening() })
        if (!Guide.allowed(this@MainActivity)) add(Step("Жолды Эдит көрсетсін", "«Эдит, Арбатқа апар» десең, жолды өзі тауып, сызбасы мен бұрылыстарын экранында көрсетеді. Орналасуға «Әрқашан» рұқсат бер.", "Рұқсат беру") { actions.allowWay() })
        if (!has(Songs.PERMISSION)) add(Step("Телефондағы әндер", "Эдит телефоныңдағы әндерді өз динамигінен ойнатады.", "Рұқсат беру") { actions.allowSongs() })
        if (!Settings.canDrawOverlays(this@MainActivity)) add(Step("Өзі ашсын", "Музыка қосымшасы телефонға тимей-ақ ашылады. Тізімнен «Эдит» дегенді қос.", "Рұқсат беру") { actions.allowOverlay() })
        if (!has(Manifest.permission.RECORD_AUDIO) && Speech.available(this@MainActivity)) add(Step("Дауысты тану", "Кілтсіз де сұрай аласың: маршрут, қоңырау, таймер, музыка, еске салу. Дауысты Google таниды.", "Рұқсат беру") { actions.allowSpeech() })
        if (!edith.store.hasKey) add(Step("ЖИ кілтін қою", "Кез келген сұраққа толық жауап алу үшін. Кілт тегін, міндетті емес.", "Кілт қою") { tab.value = Tab.SETTINGS })
        if (!has(Manifest.permission.READ_CALL_LOG)) add(Step("Қоңырауды көрсету", "Кім соғып жатқаны Эдитте шығады, сол жерден жауап бересің.", "Рұқсат беру") { actions.allowCalls() })
        if (!has(Manifest.permission.READ_CALENDAR)) add(Step("Күнтізбені қосу", "Алдағы кездесулер Эдитке өзі келеді.", "Рұқсат беру") { actions.allowCalendar() })
        if (getSystemService(PowerManager::class.java)?.isIgnoringBatteryOptimizations(packageName) == false)
            add(Step("Байланыс үзілмесін", "Телефон ұйықтағанда да Эдит қосулы тұруы үшін батарея шектеуін алып таста.", "Рұқсат беру") { ignoreBattery() })
    }

    private fun settings(): kz.edith.app.ui.Settings {
        val s = edith.store
        val keys = listOfNotNull(if (s.hasMain) KeyShown("Gemini", true) else null, s.otherKey?.let { KeyShown(Brain.name(it), false) })
        return Settings(keys.isNotEmpty(), keys, s.otherFirst, s.useAi, keyState.value, has(Manifest.permission.RECORD_AUDIO), s.notifications, Listener.allowed(this),
            s.apps().map { (p, on) -> Triple(p, Listener.appName(this, p), on) }.sortedBy { it.second.lowercase() },
            has(Manifest.permission.READ_CALL_LOG), has(Manifest.permission.READ_CALENDAR), Guide.always(this), has(Songs.PERMISSION), s.placeOf("үй") != null, Settings.canDrawOverlays(this), s.city, s.facts, Listener.lastMap,
            s.owner, s.aloud, s.asks, edith.lastClip != null)
    }

    private val actions = object : SettingsActions {
        override fun saveKey(key: String) {
            keyState.value = "Тексеріп жатырмын"
            edith.io.execute {
                val wrong = Brain.of(key).check()
                // no internet or a used up limit is not the key's fault: keep it
                if (wrong !in Gemini.KEY_FAULTS) { if (Brain.isOther(key)) edith.store.otherKey = key else edith.store.aiKey = key }
                edith.sendAi()
                runOnUiThread { keyState.value = wrong ?: "Кілт жұмыс істейді."; edith.changed() }
            }
        }
        override fun checkKey() {
            keyState.value = "Тексеріп жатырмын"
            edith.io.execute {
                val all = edith.store.aiKeys
                val said = if (all.isEmpty()) Gemini.BAD_KEY else all.joinToString("\n") { k -> "${Brain.name(k)}: " + (Brain.of(k).check() ?: ("жұмыс істейді." + if (k.startsWith("gsk_")) " Модель: ${Compat.used.substringAfter('/')}." else "")) }
                runOnUiThread { keyState.value = said }
            }
        }
        override fun useAi(on: Boolean) { edith.store.useAi = on; edith.sendAi(); edith.changed() }
        override fun allowSpeech() = grant.launch(arrayOf(Manifest.permission.RECORD_AUDIO))
        override fun dropKey(main: Boolean) { if (main) edith.store.aiKey = null else edith.store.otherKey = null; keyState.value = null; edith.sendAi(); edith.changed() }
        override fun otherFirst(on: Boolean) { edith.store.otherFirst = on; edith.changed() }
        override fun openGroqPage() = go(Intent(Intent.ACTION_VIEW, Uri.parse("https://console.groq.com/keys")))
        override fun owner(name: String) = edith.named(name)
        override fun aloud(on: Boolean) { edith.store.aloud = on; if (!on) edith.speaker.hush() else edith.speaker.fetchIfFree(); edith.changed() }
        override fun fetchVoice() = edith.speaker.fetch()
        override fun tryVoice() {
            val line = "Сәлем" + (if (edith.store.owner.isBlank()) "" else ", ${edith.store.owner}") + "! Мен Эдитпін. Енді дауыстап сөйлеймін."
            if (edith.speaker.reachesEdith()) edith.speaker.onEdith(line) else edith.speaker.here(line)
        }
        override fun asks(how: Int) { edith.store.asks = how; edith.changed() }
        override fun playClip() { edith.lastClip?.let { edith.speaker.replay(it.copyOfRange(44, it.size)) } }
        override fun openKeyPage() = go(Intent(Intent.ACTION_VIEW, Uri.parse("https://aistudio.google.com/apikey")))
        override fun notifications(on: Boolean) { edith.store.notifications = on; edith.changed() }
        override fun allowListening() {
            val me = ComponentName(this@MainActivity, Listener::class.java).flattenToString()
            if (Build.VERSION.SDK_INT >= 30 && runCatching {
                    startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_DETAIL_SETTINGS).putExtra(Settings.EXTRA_NOTIFICATION_LISTENER_COMPONENT_NAME, me))
                }.isSuccess) return
            go(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
        }
        override fun app(pkg: String, on: Boolean) { edith.store.setApp(pkg, on); edith.changed() }
        override fun allowCalls() = grant.launch(Calls.PERMISSIONS)
        override fun allowCalendar() = grant.launch(arrayOf(Manifest.permission.READ_CALENDAR))
        override fun allowOverlay() = go(Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:$packageName")))
        override fun allowWay() {
            // Android takes "always" only as a second question, on a page of its own
            if (!Guide.allowed(this@MainActivity)) { moreWay = true; grant.launch(arrayOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)) }
            else { say("«Әрқашан рұқсат ету» дегенді таңда: сонда жол телефон қалтада жатқанда да шығады."); grant.launch(arrayOf(Manifest.permission.ACCESS_BACKGROUND_LOCATION)) }
        }
        override fun allowSongs() = grant.launch(arrayOf(Songs.PERMISSION))
        override fun iAmHome() {
            say("Қай жерде екеніңді анықтап жатырмын")
            edith.io.execute { val ok = edith.guide.keepHere("үй"); runOnUiThread { say(if (ok) "Үйің есімде." else "Орныңды таппадым. GPS қосулы ма?"); edith.changed() } }
        }
        override fun city(name: String) {
            edith.store.city = name.trim()
            edith.changed()
            if (name.isNotBlank()) edith.io.execute {
                Weather.send(edith)
                if (edith.store.place == null) runOnUiThread { say("«${name.trim()}» табылмады. Атын тексер.") }
            }
        }
        override fun forgetFacts() { edith.store.forgetAll(); edith.changed() }
        override fun unpair() { edith.forget(); stopService(Intent(this@MainActivity, EdithService::class.java)) }
        override fun checkUpdate() { edith.io.execute { Updater.check(applicationContext, quiet = false, tell = false) } }
        override fun install(r: Release) = this@MainActivity.install(r)
    }

    private fun install(r: Release) {
        if (!Updater.mayInstall(this)) {
            wanted = r   // goes on by itself when the owner comes back
            say("«Эдитке» қосымша орнатуға рұқсат бер. Бұл бір-ақ рет.")
            go(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:$packageName")))
            return
        }
        edith.io.execute { Updater.install(applicationContext, r) }
    }

    @SuppressLint("BatteryLife")
    private fun ignoreBattery() = go(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName")))

    private fun appPage(why: String?) {
        if (why != null) say(why)
        go(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:$packageName")))
    }

    private fun go(i: Intent) {
        try { startActivity(i) } catch (_: ActivityNotFoundException) { say("Бұл телефонда ондай бет жоқ.") }
    }

    private fun say(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()

    // --- pairing: Android's own list of devices near by, so no location permission is needed ---

    private fun pair() {
        pairing = true
        val need = buildList {
            if (Build.VERSION.SDK_INT >= 31) add(Manifest.permission.BLUETOOTH_CONNECT)
            if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
        }
        if (!EdithService.mayConnect(this)) { grant.launch(need.toTypedArray()); return }
        val a = getSystemService(BluetoothManager::class.java)?.adapter
        if (a == null) { say("Бұл телефонда Bluetooth жоқ."); return }
        if (!a.isEnabled) { blueOn.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE)); return }
        val m = getSystemService(CompanionDeviceManager::class.java)
        if (m == null) { say("Бұл телефон құрылғы қосуды қолдамайды."); return }
        edith.lookAround()
        val req = AssociationRequest.Builder()
            .addDeviceFilter(BluetoothLeDeviceFilter.Builder().setNamePattern(Pattern.compile(".*Edith.*")).build()).build()
        m.associate(req, object : CompanionDeviceManager.Callback() {
            @Deprecated("for Android 12 and older")
            @Suppress("OVERRIDE_DEPRECATION")
            override fun onDeviceFound(s: IntentSender) = show(s)
            override fun onAssociationPending(s: IntentSender) = show(s)
            override fun onAssociationCreated(i: AssociationInfo) { if (Build.VERSION.SDK_INT >= 33) i.deviceMacAddress?.let { use(it.toString()) } }
            override fun onFailure(e: CharSequence?) = goBack(NOT_FOUND)
            private fun show(s: IntentSender) { edith.main.removeCallbacks(tooLong); chosen.launch(IntentSenderRequest.Builder(s).build()) }
        }, edith.main)
        edith.main.removeCallbacks(tooLong)
        edith.main.postDelayed(tooLong, 40_000)   // some phones never tell that nothing was found
        say("Эдитті іздеп жатырмын")
    }

    private val tooLong = Runnable { goBack(NOT_FOUND) }

    /** The search ended without a choice: wait for the Edith from before again. */
    private fun goBack(why: String?) {
        edith.main.removeCallbacks(tooLong)
        pairing = false
        edith.connect()
        if (why != null && !isDestroyed) say(why)
    }

    @Suppress("DEPRECATION")
    private fun address(i: Intent): String? {
        if (Build.VERSION.SDK_INT >= 33) i.getParcelableExtra(CompanionDeviceManager.EXTRA_ASSOCIATION, AssociationInfo::class.java)?.deviceMacAddress?.let { return it.toString() }
        return when (val d = i.getParcelableExtra<android.os.Parcelable>(CompanionDeviceManager.EXTRA_DEVICE)) {
            is ScanResult -> d.device.address
            is BluetoothDevice -> d.address
            else -> null
        }
    }

    private var usedLast = ""
    private var usedAt = 0L

    private fun use(address: String) {
        pairing = false
        edith.main.removeCallbacks(tooLong)
        val a = address.uppercase()   // Android's Bluetooth accepts capitals only
        val t = Edith.uptime()
        if (a == usedLast && t - usedAt < 10_000) return   // both ways of telling came
        usedLast = a
        usedAt = t
        edith.store.device = a
        edith.connect(pair = true)
        edith.changed()
        EdithService.start(this)
    }

    // --- the phone's own microphone ---

    private fun mic() {
        if (recording.value) { enough(); return }
        if (!has(Manifest.permission.RECORD_AUDIO)) { talking = true; grant.launch(arrayOf(Manifest.permission.RECORD_AUDIO)) } else record()
    }

    private fun enough() {
        if (recording.value) Speech.stop()
        recording.value = false
    }

    /** Without the AI the phone's recogniser listens itself, and stops itself when the owner falls silent. */
    private fun listen() {
        recording.value = true
        edith.io.execute {
            val h = Speech.hear(applicationContext, null, 15000)
            runOnUiThread { recording.value = false }
            if (h.texts.isEmpty()) edith.tell("", h.why) else edith.askHere(null, h.texts, aloud = true)
        }
    }

    @SuppressLint("MissingPermission")
    private fun record() {
        if (recording.value) return
        edith.speaker.hush()
        if (!edith.store.aiOn) { listen(); return }
        recording.value = true
        edith.io.execute {
            val clip = VoiceClip()
            val buf = ShortArray(1600)
            val r = runCatching {
                AudioRecord(MediaRecorder.AudioSource.VOICE_RECOGNITION, VoiceClip.RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    maxOf(6400, AudioRecord.getMinBufferSize(VoiceClip.RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)))
            }.getOrNull()
            try {
                if (r == null || r.state != AudioRecord.STATE_INITIALIZED) { runOnUiThread { say("Микрофон ашылмады.") }; return@execute }
                r.startRecording()
                while (recording.value && clip.samples < VoiceClip.RATE * 14) {
                    val n = r.read(buf, 0, buf.size)
                    if (n <= 0) break
                    clip.write(buf, n)
                }
            } finally {
                runCatching { r?.stop() }
                r?.release()
                runOnUiThread { recording.value = false }
            }
            if (clip.samples > VoiceClip.RATE / 3) edith.askHere(clip.wav(), null, aloud = true)
        }
    }

    companion object {
        private const val NOT_FOUND = "Эдит табылмады. Экранында «Телефон қосу» ашық тұрсын. Онда «Bluetooth істемей тұр» деп жазылса, Эдитті қайта қос."
        @Volatile var visible = false
            private set
    }
}
