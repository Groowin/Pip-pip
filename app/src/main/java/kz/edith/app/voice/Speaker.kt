// SPDX-License-Identifier: MIT
package kz.edith.app.voice

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.net.ConnectivityManager
import com.k2fsa.sherpa.onnx.*
import kotlinx.coroutines.flow.MutableStateFlow
import kz.edith.app.Edith
import kz.edith.app.Http
import kz.edith.app.Link
import kz.edith.app.link.VoiceClip
import java.io.File
import java.io.IOException
import java.security.MessageDigest
import java.util.concurrent.Executors
import java.util.zip.ZipInputStream
import kotlin.math.abs

/** Says lines aloud in Kazakh. The voice works on the phone itself; it is loaded from the project's page once. */
class Speaker(private val app: Context, private val edith: Edith) {
    sealed interface State {
        data object None : State
        data class Loading(val percent: Int) : State
        data object Ready : State
        data class Failed(val why: String) : State
    }

    val state = MutableStateFlow<State>(if (File(home(app), DONE).exists()) State.Ready else State.None)
    private val work = Executors.newSingleThreadExecutor()
    private var tts: OfflineTts? = null
    @Volatile private var turn = 0
    @Volatile private var track: AudioTrack? = null

    /** The library crashed twice on this phone: it is not tried again until the owner asks for it. */
    private val broken get() = edith.store.voiceTrying >= 2
    val able get() = edith.store.aloud && state.value == State.Ready && !broken

    /** Will Edith say it, once an answer is there? */
    fun reachesEdith() = able && edith.modern && edith.now.value.link == Link.READY

    @Volatile private var saying = 0
    /** Is a line for Edith still being made? */
    val busy: Boolean get() = saying != 0 && saying == turn

    /** Speaks through Edith's loudspeaker. She decides herself whether it is quiet time. */
    fun onEdith(line: String) {
        if (!reachesEdith() || edith.jukebox.on) return   // both would come out of one loudspeaker
        val mine = ++turn
        saying = mine
        work.execute {
            try {
                val parts = Words.sentences(Words.forSpeech(line))
                edith.link.hurry(true)
                var first = true
                for (s in parts) {
                    if (mine != turn) return@execute
                    val pcm = make(s) ?: break
                    edith.link.say(pcm, first, false)
                    first = false
                }
                if (!first && mine == turn) edith.link.say(null, first = false, end = true)
                edith.io.schedule({ if (mine == turn && !edith.jukebox.on) edith.link.hurry(false) }, 6, java.util.concurrent.TimeUnit.SECONDS)
            } finally { if (saying == mine) saying = 0 }
        }
    }

    /** Speaks through the phone's own loudspeaker. */
    fun here(line: String) {
        if (!able) return
        val mine = ++turn
        work.execute { for (s in Words.sentences(Words.forSpeech(line))) { if (mine != turn) return@execute; play(make(s) ?: return@execute, mine) } }
    }

    /** The owner speaks, or something newer is to be said. */
    fun hush() {
        turn++
        runCatching { track?.pause(); track?.flush() }
        edith.link.hush()
    }

    /** Lets the owner hear a recording: is the microphone good? */
    fun replay(pcm: ByteArray) {
        val mine = ++turn
        work.execute { play(ShortArray(pcm.size / 2) { (pcm[2 * it].toInt() and 0xFF or (pcm[2 * it + 1].toInt() shl 8)).toShort() }, mine) }
    }

    private fun play(pcm: ShortArray, mine: Int) {
        if (pcm.isEmpty()) return
        val t = runCatching {
            AudioTrack.Builder().setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ASSISTANT).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
                .setAudioFormat(AudioFormat.Builder().setSampleRate(VoiceClip.RATE).setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(VoiceClip.RATE).build()
        }.getOrNull() ?: return
        track = t
        try {
            t.play()
            var at = 0
            while (at < pcm.size && mine == turn) {
                val n = t.write(pcm, at, minOf(1600, pcm.size - at))
                if (n <= 0) break
                at += n
            }
            if (mine == turn) { t.stop(); Thread.sleep(550) }   // what is still in its buffer
        } catch (_: IllegalStateException) {
        } finally {
            track = null
            t.release()
        }
    }

    /** One sentence as 16 kHz sound. */
    private fun make(sentence: String): ShortArray? {
        val fresh = tts == null
        try {
            if (fresh) edith.store.voiceTrying++   // stays when the library takes the whole app down
            val v = tts ?: load().also { tts = it }
            val a = v.generate(sentence, 0, 1.0f)
            if (fresh) edith.store.voiceTrying = 0
            return level(a.samples)
        } catch (_: Throwable) {   // also UnsatisfiedLinkError
            state.value = State.Failed("Бұл телефонда дауыс ашылмады.")
            return null
        }
    }

    private fun load(): OfflineTts {
        val d = home(app)
        val vits = OfflineTtsVitsModelConfig(model = "$d/voice.onnx", tokens = "$d/tokens.txt", dataDir = "$d/espeak-ng-data")
        return OfflineTts(null, OfflineTtsConfig(model = OfflineTtsModelConfig(vits = vits, numThreads = 2)))
    }

    /** Does the voice have to be fetched, and may that happen without asking? Only on a network that costs nothing. */
    fun fetchIfFree() {
        if (!edith.store.aloud || state.value !is State.None) return
        val c = app.getSystemService(ConnectivityManager::class.java) ?: return
        if (c.activeNetwork == null || c.isActiveNetworkMetered) return
        fetch()
    }

    fun fetch() {
        if (state.value is State.Loading || File(home(app), DONE).exists()) {
            if (state.value !is State.Loading) { edith.store.voiceTrying = 0; state.value = State.Ready }
            return
        }
        state.value = State.Loading(0)
        edith.io.execute {
            state.value = try {
                val zip = File(app.cacheDir, "voice.zip")
                Http.open(URL, timeoutMs = 30000) { s, _ ->
                    val sha = MessageDigest.getInstance("SHA-256")
                    var got = 0L
                    zip.outputStream().use { o ->
                        val b = ByteArray(65536)
                        while (true) {
                            val n = s.read(b)
                            if (n < 0) break
                            got += n
                            if (got > SIZE) break
                            sha.update(b, 0, n)
                            o.write(b, 0, n)
                            state.value = State.Loading((got * 100 / SIZE).toInt())
                        }
                    }
                    if (got != SIZE || sha.digest().joinToString("") { "%02x".format(it) } != SHA256) throw IOException("bad file")
                }
                unpack(zip, home(app))
                zip.delete()
                edith.store.voiceTrying = 0
                State.Ready
            } catch (e: IOException) {
                State.Failed(if (e.message == "bad file") "Дауыс файлы бүлінген. Қайта жүкте." else Http.why(e))
            }
        }
    }

    companion object {
        const val DONE = "done"
        const val MB = 18
        private const val URL = "https://raw.githubusercontent.com/Groowin/Pip-pip/main/docs/voice/raya-1.zip"
        const val SIZE = 19149626L
        const val SHA256 = "ec48fb5a5d41e0e7316856bbb7be0540ca43ec19ed7c43db502946e70294ea74"

        fun home(c: Context) = File(c.filesDir, "voice/raya-1")

        /** The mark is written last: a half unpacked voice does not count. */
        fun unpack(zip: File, to: File) {
            to.deleteRecursively()
            to.mkdirs()
            ZipInputStream(zip.inputStream().buffered()).use { z ->
                while (true) {
                    val e = z.nextEntry ?: break
                    val f = File(to, e.name)
                    if (!f.canonicalPath.startsWith(to.canonicalPath + File.separator)) throw IOException("bad file")
                    if (e.isDirectory) f.mkdirs() else { f.parentFile!!.mkdirs(); f.outputStream().use { z.copyTo(it) } }
                }
            }
            File(to, DONE).writeText("")
        }

        /** The voice comes quiet, and Edith's loudspeaker is small. */
        fun level(x: FloatArray): ShortArray {
            if (x.isEmpty()) return ShortArray(0)
            val sizes = FloatArray(x.size) { abs(x[it]) }.apply { sort() }
            val loud = sizes[(x.size - 1) * 995 / 1000].coerceAtLeast(.01f)
            val gain = .6f / loud
            return ShortArray(x.size) {
                val v = x[it] * gain
                // the few peaks above are bent, not cut
                val s = if (abs(v) <= .7f) v else (if (v > 0) 1 else -1) * (.7f + .28f * (1 - 1 / (1 + (abs(v) - .7f) / .28f)))
                (s * 32767).toInt().toShort()
            }
        }
    }
}
