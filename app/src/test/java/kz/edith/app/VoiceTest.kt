package kz.edith.app

import kz.edith.app.link.Adpcm
import kz.edith.app.link.VoiceClip
import kz.edith.app.voice.*
import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.security.MessageDigest
import kotlin.math.*

class VoiceTest {
    private fun said(expect: String, line: String) = assertEquals(expect, Words.forSpeech(line))

    @Test fun numbersAreSaidInKazakh() {
        assertEquals("мың тоғыз жүз тоқсан бір", Words.number(1991)); assertEquals("екі мың жиырма жеті", Words.number(2027))
        assertEquals("жүз", Words.number(100)); assertEquals("бір миллион екі жүз мың", Words.number(1_200_000)); assertEquals("нөл", Words.number(0))
    }

    @Test fun timesDatesAndSigns() {
        said("он төрт отызда еске саламын.", "14:30-де еске саламын.")
        said("Сағат тоғызда.", "Сағат 9:00-де.")
        said("жеті нөл бесте тұр.", "07:05-те тұр.")
        said("Алматыда минус жеті градус.", "Алматыда -7°.")
        said("елу пайыз", "50%"); said("бес километр қалды", "5 км қалды"); said("бес мың теңге", "5 000 ₸")
        said("екі бүтін бес килограмм", "2,5 кг")
        said("отыз бір желтоқсан", "31.12"); said("екі мың жиырма жетінші жылғы бір қаңтар", "01.01.2027")
        said("он жетінші қабат", "17-ші қабат"); said("онға дейін", "10-ға дейін"); said("үштен", "3-тен")
        said("бес минутқа таймер", "5 минутқа таймер")
    }

    @Test fun onlyWhatTheVoiceKnowsGoesIn() {
        said("айфон, уайфай және гугл", "iPhone, Wi-Fi & Google")
        said("Жарайды!", "Жарайды! 🚗🎉"); said("", "漢字 ✓"); said("Сәлем.", "  «Сәлем»…")
        val odd = "aZ09 .,!?-–—:;°%+№\u00A0қә\n\uD83D\uDE00\"'()/\\@#".toList()
        val r = kotlin.random.Random(1)
        repeat(3000) {
            val t = Words.forSpeech(List(r.nextInt(40)) { odd.random(r) }.joinToString(""))
            assertTrue(t, t.all { c -> c.isLetter() && c !in 'a'..'z' && c !in 'A'..'Z' || c in " .,!?-" || c.isDigit() })
        }
    }

    @Test fun sentencesComeOneByOne() {
        assertEquals(listOf("Сәлем! Бүгін күн ашық.", "Далаға шығып серуендесең болады."), Words.sentences("Сәлем! Бүгін күн ашық. Далаға шығып серуендесең болады."))
        assertTrue(Words.sentences("").isEmpty()); assertTrue(Words.sentences("...").isEmpty())
    }

    private fun tone(n: Int, size: Double) = ShortArray(n) { (sin(it * .2) * size).roundToInt().toShort() }

    @Test fun soundSurvivesTheWayToEdith() {
        val x = tone(4800, 12000.0)
        val e = Adpcm.Encoder()
        val y = (0 until x.size step 478).flatMap { at -> Adpcm.decode(e.block(x, at, minOf(478, x.size - at) and 1.inv(), 1).copyOfRange(1, 1 + 4 + (minOf(478, x.size - at) and 1.inv()) / 2))!!.toList() }
        assertEquals(x.size, y.size)
        val err = sqrt(x.indices.drop(200).sumOf { (x[it] - y[it]).toDouble().pow(2) } / x.size)
        assertTrue("$err", err < 700)
    }

    @Test fun aQuietRecordingBecomesLoud() {
        val c = VoiceClip()
        c.write(ShortArray(16000) { (300 + sin(it * .2) * 900).toInt().toShort() })
        val w = c.wav()
        val s = (44 until w.size step 2).map { (w[it].toInt() and 0xFF or (w[it + 1].toInt() shl 8)) }
        assertTrue(s.max() in 9000..12000 && abs(s.average()) < 60)
        val silent = VoiceClip().apply { write(ShortArray(1000) { 3 }) }.wav()
        assertTrue(silent.drop(44).chunked(2).all { it[0].toInt() == 3 })
    }

    @Test fun theVoiceIsLoudButNotCut() {
        val x = Speaker.level(FloatArray(16000) { (sin(it * .1) * .12).toFloat() })
        assertTrue(x.max() in 18000..23000)
        assertEquals(0, Speaker.level(FloatArray(0)).size); assertTrue(Speaker.level(FloatArray(100)).all { it == 0.toShort() })
    }

    /** The file in the repository is the one the app expects, and it unpacks. */
    @Test fun theVoiceFileFits() {
        val f = File("../docs/voice/raya-1.zip")
        assertEquals(Speaker.SIZE, f.length())
        assertEquals(Speaker.SHA256, MessageDigest.getInstance("SHA-256").digest(f.readBytes()).joinToString("") { "%02x".format(it) })
        val to = File("build/voice-test")
        Speaker.unpack(f, to)
        for (n in listOf("voice.onnx", "tokens.txt", "espeak-ng-data/kk_dict", "espeak-ng-data/en_dict", "espeak-ng-data/lang/trk/kk", Speaker.DONE)) assertTrue(n, File(to, n).exists())
        to.deleteRecursively()
    }

    @Test fun edithAsksAtTheRightTime() {
        val h = 3600_000L
        val t = 100 * h
        assertTrue(Curious.due(1, 12, t, t - 6 * h, t - 2 * h))
        assertFalse(Curious.due(0, 12, t, 0, 0)); assertFalse(Curious.due(2, 22, t, 0, 0)); assertFalse(Curious.due(2, 7, t, 0, 0))
        assertFalse(Curious.due(1, 12, t, t - 3 * h, 0)); assertTrue(Curious.due(2, 12, t, t - 3 * h, 0))
        assertFalse("in the middle of a talk", Curious.due(2, 12, t, 0, t - h / 4))
        val first = Curious.plain(8, emptyList(), 0)
        assertNotEquals(first, Curious.plain(8, listOf(first), 0)); assertTrue(first.endsWith("?"))
        assertTrue(Trips.isPlace("Абай 10, Алматы")); assertFalse(Trips.isPlace("https://zoom.us/j/1")); assertFalse(Trips.isPlace("Google Meet: meet.google.com")); assertFalse(Trips.isPlace(""))
        assertTrue(Edith.atLeast("2.3.0", 2, 3)); assertTrue(Edith.atLeast("3.0", 2, 3)); assertFalse(Edith.atLeast("2.2.1", 2, 3)); assertFalse(Edith.atLeast("", 2, 3))
    }

    /** A song of 44.1 kHz stereo becomes 16 kHz mono: the same tone, the same length, and nothing of what is too high. */
    @Test fun aSongBecomesWhatEdithCanPlay() {
        fun run(hz: Double, rate: Int, channels: Int): ShortArray {
            val s = kz.edith.app.voice.Slim(rate, channels)
            val all = ShortArray(rate * channels) { (Math.sin(2 * Math.PI * hz * (it / channels) / rate) * 10000).toInt().toShort() }
            all.toList().chunked(1152 * channels).forEach { s.feed(it.toShortArray()) }
            return s.take(s.ready)
        }
        fun loud(x: ShortArray) = Math.sqrt(x.drop(200).sumOf { it.toDouble() * it } / (x.size - 200))
        for ((rate, ch) in listOf(44100 to 2, 48000 to 2, 22050 to 1, 16000 to 1, 8000 to 1)) {
            val x = run(440.0, rate, ch)
            assertEquals("$rate", 16000.0, x.size.toDouble(), 8.0); assertEquals("$rate", 7071.0, loud(x), 250.0)
            assertEquals("$rate", 440.0, (1 until x.size).count { x[it - 1] < 0 && x[it] >= 0 }.toDouble(), 2.0)
        }
        assertTrue(loud(run(11000.0, 44100, 2)) < 200)
    }
}
