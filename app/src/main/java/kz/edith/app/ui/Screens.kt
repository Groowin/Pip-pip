// SPDX-License-Identifier: MIT
package kz.edith.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import kz.edith.app.*
import kz.edith.app.update.Release
import kz.edith.app.update.Updater
import kz.edith.app.voice.Speaker
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter

/** One thing the owner still has to allow, in the order it makes sense. */
data class Step(val title: String, val why: String, val button: String, val hint: String? = null, val hintButton: String? = null, val onHint: () -> Unit = {}, val onClick: () -> Unit)

enum class Tab(val label: String) { HOME("Эдит"), TALK("Сөйлесу"), SETTINGS("Баптау") }

@Composable
fun Tabs(tab: Tab, onTab: (Tab) -> Unit) = Row(Modifier.fillMaxWidth().background(C.bg).navigationBarsPadding().padding(horizontal = 12.dp, vertical = 6.dp)) {
    for (t in Tab.entries) Column(
        Modifier.weight(1f).clip(RoundedCornerShape(20.dp)).clickable(role = Role.Tab) { onTab(t) }.padding(vertical = 10.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(t.label, style = T.body, color = if (t == tab) C.text else C.muted)
        Spacer(Modifier.height(4.dp))
        Box(Modifier.size(width = 20.dp, height = 3.dp).clip(CircleShape).background(if (t == tab) C.accent else C.bg))
    }
}

@Composable
private fun Page(content: @Composable ColumnScope.() -> Unit) = Column(
    Modifier.fillMaxSize().verticalScroll(rememberScrollState()).statusBarsPadding().padding(horizontal = 16.dp, vertical = 16.dp),
    verticalArrangement = Arrangement.spacedBy(12.dp), content = content,
)

// --- Эдит ---

@Composable
fun HomeScreen(
    now: Now, update: Updater.State, steps: List<Step>, reminders: List<Reminder>,
    onInstall: (Release) -> Unit, onPair: () -> Unit, onFind: () -> Unit, onFound: () -> Unit, onDropReminder: (Int) -> Unit,
) = Page {
    UpdateCard(update, onInstall)
    if (now.ringing) Do("Телефон табылды, тоқтат", Modifier.fillMaxWidth(), onClick = onFound)

    val lit = now.link == Link.READY
    Dial(now.battery, lit, if (now.thinking) "surprised" else now.face, Modifier.align(Alignment.CenterHorizontally).widthIn(max = 280.dp).fillMaxWidth(.76f),
        inside = now.turn?.let { t ->
            {
                Column(Modifier.padding(horizontal = 40.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(t.distance.ifEmpty { "Жолда" }, style = T.big, maxLines = 1)
                    Text(t.street, style = T.body, textAlign = TextAlign.Center, maxLines = 3)
                    if (t.eta.isNotEmpty()) Text(t.eta, style = T.small)
                }
            }
        })
    Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
        Text(when {
            now.listening -> "Тыңдап тұр"
            now.thinking -> "Ойланып тұр"
            lit && now.battery >= 0 -> "${now.battery}%" + if (now.charging) ", зарядталып жатыр" else ""
            lit -> "Қосулы"
            now.link == Link.UNPAIRED -> "Қайта қосу керек"
            now.link == Link.SEARCHING -> "Эдитті іздеп тұрмын"
            else -> "Эдит қосылмаған"
        }, style = T.title)
        when {
            now.link == Link.SEARCHING -> Text("Эдит қосулы және жақын жерде болсын.", style = T.small, textAlign = TextAlign.Center)
            lit && !now.voice -> Text("Эдиттің прошивкасы ескі: дауыс үшін 2.2.0 керек.", style = T.small, color = C.accent, textAlign = TextAlign.Center)
        }
    }
    // also while searching: Edith may have forgotten this phone, and then the search never ends
    if (!lit) Card {
        Text(if (now.link == Link.SEARCHING) "Өзі қосылмай жатыр ма?" else "Эдитті қос", style = T.title)
        Text("Эдитте Баптау бетінен «Телефон қосу» дегенді аш. Содан кейін осы түймені бас.", style = T.small)
        Do("Қосу", Modifier.fillMaxWidth(), onClick = onPair)
    }
    if (lit) Do("Эдитті дыбысынан тап", Modifier.fillMaxWidth(), strong = false, onClick = onFind)

    steps.firstOrNull()?.let { s ->
        Card {
            Text(if (steps.size > 1) "Тағы ${steps.size} қадам қалды" else "Соңғы қадам", style = T.small, color = C.accent)
            Text(s.title, style = T.title)
            Text(s.why, style = T.small)
            Do(s.button, Modifier.fillMaxWidth(), onClick = s.onClick)
            if (s.hint != null) Text(s.hint, style = T.small)
            if (s.hintButton != null) Do(s.hintButton, Modifier.fillMaxWidth(), strong = false, onClick = s.onHint)
        }
    }
    if (reminders.isNotEmpty()) Card {
        Text("Еске салу", style = T.title)
        for (r in reminders) Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(r.text)
                Text(WHEN.format(Instant.ofEpochMilli(r.at).atZone(ZoneId.systemDefault())), style = T.small)
            }
            Do("Өшір", strong = false) { onDropReminder(r.id) }
        }
    }
}

private val WHEN = DateTimeFormatter.ofPattern("dd.MM, HH:mm")

@Composable
fun UpdateCard(s: Updater.State, onInstall: (Release) -> Unit) {
    when (s) {
        is Updater.State.Found -> Card {
            Text("Жаңа нұсқа ${s.r.version}", style = T.title)
            for (n in s.r.notes) Text(n, style = T.small)
            Do("Жаңарту", Modifier.fillMaxWidth()) { onInstall(s.r) }
        }
        is Updater.State.Loading -> Card {
            Text("Жүктеліп жатыр: ${s.percent}%", style = T.title)
            LinearProgressIndicator({ s.percent / 100f }, Modifier.fillMaxWidth(), color = C.accent, trackColor = C.line)
        }
        is Updater.State.Installing -> Card {
            Text("Орнатылып жатыр", style = T.title)
            Text("Қосымша өзі жабылып, жаңарады.", style = T.small)
        }
        is Updater.State.Failed -> if (s.r != null) Card {
            Text(s.why, color = C.bad)
            Do("Қайта көру", Modifier.fillMaxWidth()) { onInstall(s.r) }
        }
        else -> {}
    }
}

// --- Сөйлесу ---

@Composable
fun TalkScreen(talk: List<Turned>, ai: Boolean, thinking: Boolean, recording: Boolean, onMic: () -> Unit, onText: (String) -> Unit, onKey: () -> Unit) =
    Column(Modifier.fillMaxSize().statusBarsPadding().imePadding().padding(horizontal = 16.dp)) {
        val list = rememberLazyListState()
        LaunchedEffect(talk.size, thinking) { if (talk.isNotEmpty()) list.scrollToItem(talk.size) }
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), list, contentPadding = PaddingValues(vertical = 16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            if (talk.isEmpty()) item {
                Text("Сұра", style = T.big)
                Spacer(Modifier.height(8.dp))
                Text("«Арбатқа апар»\n«Анама қоңырау шал»\n«Ертең тоғызда дәрі ішуді еске сал»\n" + if (ai) "«Қазақстанда қанша облыс бар?»" else "«Он минутқа таймер қой»", style = T.body, color = C.muted)
                Spacer(Modifier.height(16.dp))
                Text("Құрылғыда да солай: алдымен «Эдит» де, сосын сұра.", style = T.small)
            }
            items(talk) { t ->
                Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (t.heard.isNotEmpty()) Text(t.heard, Modifier.align(Alignment.End).padding(start = 48.dp).clip(RoundedCornerShape(20.dp)).background(C.line).padding(horizontal = 16.dp, vertical = 10.dp))
                    Text(t.line, Modifier.padding(end = 48.dp).clip(RoundedCornerShape(20.dp)).background(C.panel).padding(horizontal = 16.dp, vertical = 10.dp))
                }
            }
            item { if (thinking) Text("Ойланып тұр", style = T.small, color = C.accent) }
        }
        if (!ai) Row(Modifier.padding(bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("Кілтсіз режим: тапсырманы орындайды, басқа сұрақты Google-дан іздейді.", Modifier.weight(1f).padding(end = 12.dp), style = T.small)
            Do("ЖИ қосу", strong = false, onClick = onKey)
        }
        run {
            var text by remember { mutableStateOf("") }
            val send = { if (text.isNotBlank() && !thinking) { onText(text.trim()); text = "" } }
            Row(Modifier.padding(bottom = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Field(text, { text = it }, if (recording) "Айта бер" else "Сұрағың", Modifier.weight(1f), onDone = send)
                if (text.isBlank()) Do(if (recording) "Болды" else "Айту", enabled = !thinking, onClick = onMic)
                else Do("Жібер", enabled = !thinking, onClick = send)
            }
        }
    }

@Composable
fun Field(value: String, onChange: (String) -> Unit, hint: String, modifier: Modifier = Modifier, secret: Boolean = false, onDone: () -> Unit) = BasicTextField(
    value, onChange, modifier.heightIn(min = 48.dp).clip(RoundedCornerShape(24.dp)).background(C.line).padding(horizontal = 18.dp, vertical = 12.dp).semantics { contentDescription = hint },
    textStyle = T.body, singleLine = true, cursorBrush = SolidColor(C.accent),
    visualTransformation = if (secret) PasswordVisualTransformation() else VisualTransformation.None,
    keyboardOptions = KeyboardOptions(keyboardType = if (secret) KeyboardType.Password else KeyboardType.Text, imeAction = ImeAction.Send),
    keyboardActions = KeyboardActions { onDone() },
    decorationBox = { inner -> Box(contentAlignment = Alignment.CenterStart) { if (value.isEmpty()) Text(hint, color = C.muted, maxLines = 1); inner() } },
)

// --- Баптау ---

/** One saved AI key: which service, may it be used first. */
data class KeyShown(val name: String, val main: Boolean)

/** Everything the settings show. */
data class Settings(
    val hasKey: Boolean, val keys: List<KeyShown>, val otherFirst: Boolean, val useAi: Boolean, val keyState: String?, val speech: Boolean, val notifications: Boolean, val listening: Boolean,
    /** package, name, passed on */
    val apps: List<Triple<String, String, Boolean>>,
    val calls: Boolean, val calendar: Boolean, val way: Boolean, val songs: Boolean, val home: Boolean, val overlay: Boolean, val city: String, val facts: List<String>, val lastMap: String,
    val owner: String, val aloud: Boolean, val asks: Int, val hasClip: Boolean,
)

interface SettingsActions {
    fun saveKey(key: String)
    fun checkKey()
    fun useAi(on: Boolean)
    fun allowSpeech()
    fun dropKey(main: Boolean)
    fun otherFirst(on: Boolean)
    fun openGroqPage()
    fun owner(name: String)
    fun aloud(on: Boolean)
    fun fetchVoice()
    fun tryVoice()
    fun asks(how: Int)
    fun playClip()
    fun openKeyPage()
    fun notifications(on: Boolean)
    fun allowListening()
    fun app(pkg: String, on: Boolean)
    fun allowCalls()
    fun allowCalendar()
    fun allowOverlay()
    fun allowWay()
    fun allowSongs()
    fun iAmHome()
    fun city(name: String)
    fun forgetFacts()
    fun unpair()
    fun checkUpdate()
    fun install(r: Release)
}

@Composable
fun SettingsScreen(now: Now, s: Settings, update: Updater.State, voice: Speaker.State, version: String, a: SettingsActions) = Page {
    Text("Баптау", style = T.big)

    Card {
        Text("Сен туралы", style = T.title)
        Saved(s.owner, "Сенің атың", a::owner)
        Saved(s.city, "Қалаң", a::city)
        Text("Эдит сені атыңмен атайды. Қала ауа райы үшін керек.", style = T.small)
        if (s.way) {
            Text(if (s.home) "Үйің есімде: «Эдит, үйге апар» де." else "Үйде тұрсаң, төмендегіні бас. Сосын «Эдит, үйге апар» десең болады.", style = T.small)
            Do(if (s.home) "Үйім енді осы жерде" else "Қазір үйдемін", strong = false, onClick = a::iAmHome)
        }
    }

    Card {
        Text("Эдиттің дауысы", style = T.title)
        Toggle("Дауыстап жауап берсін", s.aloud, a::aloud)
        if (s.aloud) when (voice) {
            is Speaker.State.Ready -> Do("Тыңдап көру", strong = false, onClick = a::tryVoice)
            is Speaker.State.Loading -> {
                Text("Дауыс жүктеліп жатыр: ${voice.percent}%", style = T.small)
                LinearProgressIndicator({ voice.percent / 100f }, Modifier.fillMaxWidth(), color = C.accent, trackColor = C.line)
            }
            else -> {
                if (voice is Speaker.State.Failed) Text(voice.why, style = T.small, color = C.bad)
                Text("Қазақша дауыс бір рет жүктеледі, сосын интернетсіз сөйлейді.", style = T.small)
                Do("Жүктеу (${Speaker.MB} МБ)", onClick = a::fetchVoice)
            }
        }
        Text("Өзі сұрақ қойсын")
        Choice(listOf("Жоқ", "Сирек", "Жиі"), s.asks, a::asks)
        Text(if (s.asks == 0) "Эдит тек сұрағанда сөйлейді." else "Күндіз, ${if (s.asks == 1) "күніне екі-үш рет" else "екі сағат сайын"}. Түнде мазаламайды.", style = T.small)
        if (s.hasClip) {
            Text("Эдит сені қалай естігенін тыңда", style = T.small)
            Do("Соңғы жазба", strong = false, onClick = a::playClip)
        }
    }

    Card {
        Text("Кім жауап береді", style = T.title)
        if (s.hasKey) {
            Toggle("ЖИ (кілтпен)", s.useAi, a::useAi)
            if (s.keys.size > 1) Toggle("Алдымен ${s.keys.first { !it.main }.name} жауап берсін", s.otherFirst, a::otherFirst)
            Text(if (s.useAi) "ЖИ жауап бере алмаса, кілтсіз режим өзі қосылады." else "Кілтсіз режим: дауысты Google таниды, тапсырманы Эдит өзі орындайды, басқа сұрақты Google-дан іздейді.", style = T.small)
            Text(s.keyState ?: "Кілт қойылған. Ол тек осы телефонда, шифрланып сақталады.", style = T.small, color = if (s.keyState != null) C.accent else C.muted)
            Do("Кілтті тексеру", strong = false, onClick = a::checkKey)
            for (k in s.keys) Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text("${k.name} кілті", Modifier.weight(1f))
                Do("Өшіру", strong = false) { a.dropKey(k.main) }
            }
            if (s.keys.size < 2) {
                Text(if (s.keys.single().main) "Екінші ЖИ қоссаң, біріншінің тегін шегі біткенде сол жауап береді. Groq тегін (gsk_), ең ақылды тегін моделін қосымша өзі таңдайды. xAI Grok ақылы (xai-)." else "Google Gemini кілтін де қоссаң болады, ол тегін.", style = T.small)
                Do(if (s.keys.single().main) "Groq кілтін алатын бет" else "Кілт алатын бет", Modifier.fillMaxWidth(), strong = false, onClick = if (s.keys.single().main) a::openGroqPage else a::openKeyPage)
                KeyField(a)
            }
        } else {
            Text("Қазір кілтсіз режим: тапсырмаларды орындайды, басқа сұрақты Google-дан іздейді. Толық жауап үшін ЖИ кілтін қой, екеуі де тегін: Google Gemini не Groq. Бетті аш, «Create API key» бас, көшіріп осында қой. Модельді қосымша өзі таңдайды.", style = T.small)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Do("Gemini кілті", Modifier.weight(1f), strong = false, onClick = a::openKeyPage)
                Do("Groq кілті", Modifier.weight(1f), strong = false, onClick = a::openGroqPage)
            }
            if (s.keyState != null) Text(s.keyState, style = T.small, color = C.accent)
            KeyField(a)
        }
        Text("Сұрағың кілті бар ЖИ қызметіне барады. Тегін кілтпен жіберілгенді Google өз қызметін жақсартуға қолдана алады. Groq не Grok бірінші тұрса, даусыңды Google мәтінге айналдырады. Жауабын интернеттен іздегенде сұрақ Уикипедияға да барады. Маршрут сұрағанда тұрған жерің мен баратын жерің карта қызметтеріне барады (photon.komoot.io, routing.openstreetmap.de, телефонның өз мекенжай іздеуі), ал әннің аты archive.org пен YouTube-ке. Хабарлама, күнтізбе және көше аты ешқайда жіберілмейді.", style = T.small)
    }

    Card {
        Text("Хабарламалар", style = T.title)
        if (!s.listening) {
            Text("Эдит хабарламаны, картаны және музыканы көруі үшін рұқсат керек.", style = T.small)
            Do("Рұқсат беру", onClick = a::allowListening)
        } else {
            Toggle("Эдитке жіберу", s.notifications, a::notifications)
            if (s.notifications) for ((pkg, name, on) in s.apps) Toggle(name, on) { a.app(pkg, it) }
        }
    }

    Card {
        Text("Рұқсаттар", style = T.title)
        Permit("Дауысты тану", "Кілтсіз сұрау үшін. Даусыңды мәтінге Google айналдырады", s.speech, a::allowSpeech)
        Permit("Қоңырау", "Кім соғып жатқаны, жауап беру", s.calls, a::allowCalls)
        Permit("Күнтізбе", "Алдағы 14 күн", s.calendar, a::allowCalendar)
        Permit("Орналасу", "Эдит жолды өзі тауып, экранында көрсетеді", s.way, a::allowWay)
        Permit("Телефондағы әндер", "Эдит оларды өз динамигінен ойнатады", s.songs, a::allowSongs)
        Permit("Өзі ашсын", "Музыка қосымшасы мен карта телефонға тимей-ақ ашылады", s.overlay, a::allowOverlay)
    }

    if (s.facts.isNotEmpty()) Card {
        Text("Эдиттің есінде", style = T.title)
        for (f in s.facts) Text(f, style = T.small)
        Do("Бәрін ұмыт", strong = false, onClick = a::forgetFacts)
    }

    Card {
        Text("Қосымша", style = T.title)
        Text("Нұсқасы $version" + if (now.firmware.isNotEmpty()) ", Эдит ${now.firmware}" else "", style = T.small)
        when (update) {
            is Updater.State.Found -> Do("${update.r.version} нұсқасына жаңарту", Modifier.fillMaxWidth()) { a.install(update.r) }
            is Updater.State.Loading -> Text("Жүктеліп жатыр: ${update.percent}%", color = C.accent)
            is Updater.State.Installing -> Text("Орнатылып жатыр", color = C.accent)
            is Updater.State.Checking -> Text("Тексеріп жатырмын", color = C.accent)
            else -> {
                if (update is Updater.State.Latest) Text("Ең соңғы нұсқа тұр.", color = C.accent)
                if (update is Updater.State.Failed) Text(update.why, color = C.bad)
                Do("Жаңарту бар ма?", strong = false, onClick = a::checkUpdate)
            }
        }
        if (now.link != Link.NONE) Do("Эдитті ажырату", strong = false, onClick = a::unpair)
        if (s.lastMap.isNotEmpty()) Text("Картаның соңғы хабары: ${s.lastMap}", style = T.small)
    }
}

/** A text that is kept: the button is there only when something changed. */
@Composable
private fun Saved(value: String, hint: String, onSave: (String) -> Unit) = Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
    var t by remember(value) { mutableStateOf(value) }
    Field(t, { t = it }, hint, Modifier.weight(1f)) { onSave(t.trim()) }
    if (t.trim() != value) Do("Сақтау") { onSave(t.trim()) }
}

@Composable
private fun KeyField(a: SettingsActions) {
    var key by remember { mutableStateOf("") }
    Field(key, { key = it }, "Кілтті осында қой", Modifier.fillMaxWidth(), secret = true) { if (key.isNotBlank()) a.saveKey(key.trim()) }
    Do("Сақтау", Modifier.fillMaxWidth(), enabled = key.isNotBlank()) { a.saveKey(key.trim()) }
}

@Composable
private fun Choice(names: List<String>, at: Int, onPick: (Int) -> Unit) = Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(24.dp)).background(C.line)) {
    for ((i, n) in names.withIndex()) Box(
        Modifier.weight(1f).heightIn(min = 48.dp).clip(RoundedCornerShape(24.dp)).background(if (i == at) C.accent else C.line).clickable(role = Role.RadioButton) { onPick(i) },
        contentAlignment = Alignment.Center,
    ) { Text(n, color = if (i == at) C.ink else C.text) }
}

@Composable
private fun Permit(title: String, why: String, on: Boolean, onClick: () -> Unit) = Row(Modifier.fillMaxWidth().heightIn(min = 52.dp), verticalAlignment = Alignment.CenterVertically) {
    Column(Modifier.weight(1f).padding(end = 12.dp)) { Text(title); Text(why, style = T.small) }
    if (on) Text("Қосулы", style = T.body, color = C.accent) else Do("Қосу", strong = false, onClick = onClick)
}
