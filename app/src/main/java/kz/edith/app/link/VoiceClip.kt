// SPDX-License-Identifier: MIT
package kz.edith.app.link

import java.io.ByteArrayOutputStream

/** One question, collected block by block. A lost block becomes silence, so the words stay in their places. */
class VoiceClip {
    private val pcm = ByteArrayOutputStream()
    private var next = 0
    private var last = 0

    val samples: Int get() = pcm.size() / 2

    fun add(block: ByteArray) {
        val s = Adpcm.decode(block) ?: return
        val lost = (Adpcm.tag(block) - next) and 0xFF
        if (lost in 1..MAX_LOST && last > 0) write(ShortArray(lost * last))
        next = (Adpcm.tag(block) + 1) and 0xFF
        last = s.size
        if (samples < MAX_SAMPLES) write(s)
    }

    /** Sound from the phone's own microphone. */
    fun write(s: ShortArray, n: Int = s.size) {
        for (i in 0 until n) {
            val v = s[i]
            pcm.write(v.toInt() and 0xFF)
            pcm.write(v.toInt() shr 8)
        }
    }

    /** As a WAV file, the words as loud as if they were said close by. */
    fun wav(): ByteArray {
        val data = louder(pcm.toByteArray())
        val out = ByteArrayOutputStream(44 + data.size)
        fun str(s: String) = out.write(s.toByteArray(Charsets.US_ASCII))
        fun le(v: Int, bytes: Int) = repeat(bytes) { out.write(v shr (8 * it)) }
        str("RIFF"); le(36 + data.size, 4); str("WAVE")
        str("fmt "); le(16, 4); le(1, 2); le(1, 2); le(RATE, 4); le(RATE * 2, 4); le(2, 2); le(16, 2)
        str("data"); le(data.size, 4)
        out.write(data)
        return out.toByteArray()
    }

    companion object {
        const val RATE = 16000

        /** A far voice is quiet and sits on a constant offset: both make words hard to recognise. */
        fun louder(d: ByteArray): ByteArray {
            val n = d.size / 2
            if (n == 0) return d
            fun at(i: Int) = (d[2 * i].toInt() and 0xFF) or (d[2 * i + 1].toInt() shl 8)
            var sum = 0L
            for (i in 0 until n) sum += at(i)
            val mean = (sum / n).toInt()
            // the loudest 0.1% are clicks
            val sizes = IntArray(n) { kotlin.math.abs(at(it) - mean) }.apply { sort() }
            val peak = sizes[(n - 1) - n / 1000]
            if (peak < 40) return d   // nothing in it
            val gain = (22000f / peak).coerceIn(1f, 12f)
            val out = ByteArray(d.size)
            for (i in 0 until n) {
                val v = ((at(i) - mean) * gain).toInt().coerceIn(-32768, 32767)
                out[2 * i] = v.toByte()
                out[2 * i + 1] = (v shr 8).toByte()
            }
            return out
        }

        private const val MAX_LOST = 50
        private const val MAX_SAMPLES = RATE * 15
    }
}
