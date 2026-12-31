// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.Manifest
import android.annotation.SuppressLint
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.media.AudioFormat
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.speech.RecognitionListener
import android.speech.RecognitionService
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import kz.edith.app.link.VoiceClip
import java.io.FileOutputStream
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread

/** Turns speech into text with the phone's own recogniser (Google's): free and without a key. */
object Speech {
    /** What was said, the likeliest first; or why nothing came. */
    class Heard(val texts: List<String>, val why: String)

    private val main = Handler(Looper.getMainLooper())
    @Volatile private var live: SpeechRecognizer? = null

    fun available(c: Context) = service(c) != null || SpeechRecognizer.isRecognitionAvailable(c)

    /** A recording from Edith needs Android 13: older ones only listen to the phone's own microphone. */
    fun hearsEdith(c: Context) = Build.VERSION.SDK_INT >= 33 && c.has(Manifest.permission.RECORD_AUDIO) && available(c)

    /** Google's own, which knows Kazakh; null: the phone's default one. */
    private fun service(c: Context): ComponentName? = c.packageManager.queryIntentServices(Intent(RecognitionService.SERVICE_INTERFACE), 0)
        .firstOrNull { it.serviceInfo?.packageName == GOOGLE }?.serviceInfo?.let { ComponentName(it.packageName, it.name) }

    /** Ends listening to the microphone: what was said so far counts. */
    fun stop() { main.post { live?.runCatching { stopListening() } } }

    /** pcm: 16 kHz mono from Edith, or null to listen to the phone's microphone. Blocking: never from the main thread. */
    fun hear(c: Context, pcm: ByteArray?, timeoutMs: Long): Heard {
        if (!c.has(Manifest.permission.RECORD_AUDIO)) return Heard(emptyList(), "Микрофонға рұқсат керек. Қосымшаның баптауынан аш.")
        if (!available(c)) return Heard(emptyList(), "Бұл телефонда Google дауыс тануы жоқ.")
        if (pcm != null && Build.VERSION.SDK_INT < 33) return Heard(emptyList(), "Кілтсіз дауыс үшін Android 13 керек.")
        val end = System.currentTimeMillis() + timeoutMs
        val first = once(c, pcm, "kk-KZ", timeoutMs)
        // the recogniser does not know Kazakh: the phone's own language is better than nothing
        return if (first.second in NO_LANGUAGE && end - System.currentTimeMillis() > 1500) once(c, pcm, null, end - System.currentTimeMillis()).first else first.first
    }

    @SuppressLint("InlinedApi")
    private fun once(c: Context, pcm: ByteArray?, language: String?, timeoutMs: Long): Pair<Heard, Int> {
        val done = CountDownLatch(1)
        var texts = emptyList<String>()
        var error = 0
        val pipe = if (pcm != null) ParcelFileDescriptor.createPipe() else null
        val i = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            .putExtra(RecognizerIntent.EXTRA_MAX_RESULTS, 5)
            .putExtra(RecognizerIntent.EXTRA_CALLING_PACKAGE, c.packageName)
        if (language != null) i.putExtra(RecognizerIntent.EXTRA_LANGUAGE, language).putExtra(RecognizerIntent.EXTRA_LANGUAGE_PREFERENCE, language)
        if (pipe != null) i.putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE, pipe[0])
            .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_CHANNEL_COUNT, 1)
            .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_ENCODING, AudioFormat.ENCODING_PCM_16BIT)
            .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_SAMPLING_RATE, VoiceClip.RATE)
        val l = object : RecognitionListener {
            override fun onResults(b: Bundle?) { texts = b?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION).orEmpty().filter { it.isNotBlank() }; done.countDown() }
            override fun onError(e: Int) { error = e; done.countDown() }
            override fun onReadyForSpeech(b: Bundle?) {}
            override fun onBeginningOfSpeech() {}
            override fun onRmsChanged(v: Float) {}
            override fun onBufferReceived(b: ByteArray?) {}
            override fun onEndOfSpeech() {}
            override fun onPartialResults(b: Bundle?) {}
            override fun onEvent(t: Int, b: Bundle?) {}
        }
        var r: SpeechRecognizer? = null
        main.post {
            try {
                r = service(c)?.let { SpeechRecognizer.createSpeechRecognizer(c, it) } ?: SpeechRecognizer.createSpeechRecognizer(c)
                r!!.setRecognitionListener(l)
                r!!.startListening(i)
                if (pcm == null) live = r
            } catch (_: Exception) {
                error = SpeechRecognizer.ERROR_CLIENT
                done.countDown()
            }
        }
        // the silence at the end tells it that the question is over
        if (pipe != null) thread(name = "edith-speech") {
            runCatching { FileOutputStream(pipe[1].fileDescriptor).run { write(pcm!!); write(ByteArray(VoiceClip.RATE * 2)) } }
            runCatching { pipe[1].close() }
        }
        val came = done.await(timeoutMs, TimeUnit.MILLISECONDS)
        main.post { live = null; r?.runCatching { cancel(); destroy() } }
        if (pipe != null) runCatching { pipe[0].close() }   // a writer still waiting stops here
        return Heard(texts, if (texts.isNotEmpty()) "" else if (!came) "Google дауысты уақытында танымады. Қайта айтшы." else words(error)) to error
    }

    fun words(e: Int) = when (e) {
        0, SpeechRecognizer.ERROR_NO_MATCH, SpeechRecognizer.ERROR_SPEECH_TIMEOUT -> "Естімей қалдым. Қайта айтшы."
        SpeechRecognizer.ERROR_NETWORK, SpeechRecognizer.ERROR_NETWORK_TIMEOUT -> "Дауысты тану үшін интернет керек."
        SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS -> "Телефонда Эдит қосымшасын бір ашып, қайта сұра."
        SpeechRecognizer.ERROR_RECOGNIZER_BUSY -> "Телефонның дауыс тануы бос емес. Қайта айтшы."
        else -> "Дауысты тану істемеді (код $e)."
    }

    private const val GOOGLE = "com.google.android.googlequicksearchbox"
    private val NO_LANGUAGE = setOf(12, 13)   // ERROR_LANGUAGE_NOT_SUPPORTED, ERROR_LANGUAGE_UNAVAILABLE
}
