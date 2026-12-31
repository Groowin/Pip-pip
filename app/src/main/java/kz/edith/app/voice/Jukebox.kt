// SPDX-License-Identifier: MIT
package kz.edith.app.voice

import android.content.Context
import android.media.*
import android.net.Uri
import android.os.PowerManager
import kz.edith.app.Edith
import kz.edith.app.Link
import kz.edith.app.link.ToEdith
import kz.edith.app.link.VoiceClip
import kz.edith.app.phone.Song
import java.nio.ByteOrder
import java.util.concurrent.CompletableFuture
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Plays a song itself: through Edith's own loudspeaker, or the phone's. No other app is needed for it. */
class Jukebox(private val app: Context, private val edith: Edith) {
    private val work = Executors.newSingleThreadExecutor()
    @Volatile private var turn = 0
    @Volatile var held = false
        private set
    @Volatile var song: Song? = null
        private set
    val on: Boolean get() = song != null && !held

    /** false: no sound came of it. Blocking, until the first sound. */
    fun play(s: Song, onEdith: Boolean): Boolean {
        val mine = ++turn
        held = false
        val begun = CompletableFuture<Boolean>()
        work.execute {
            var lock: PowerManager.WakeLock? = null
            try {
                if (mine != turn) throw java.util.concurrent.CancellationException()
                song = s
                lock = runCatching { app.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "edith:song").apply { acquire(20 * 60_000L) } }.getOrNull()
                if (onEdith) edith.main.post { edith.music.quiet() }
                val out = if (onEdith) Edithwards(mine) else Phonewards(mine)
                try { decode(s, mine) { pcm -> if (out.take(pcm)) { if (!begun.isDone) { begun.complete(true); tell(s, true) }; true } else false } } finally { out.end() }
            } catch (_: Exception) {   // no internet, a file nobody can read
            } finally {
                begun.complete(false)
                if (onEdith) edith.link.hurry(false)
                runCatching { lock?.release() }
                if (mine == turn) { song = null; held = false }
                edith.main.post { if (song == null) edith.music.resend(ended = true) }
            }
        }
        return runCatching { begun.get(28, TimeUnit.SECONDS) }.getOrDefault(false).also { if (!it && mine == turn) stop() }
    }

    fun stop() { turn++; song = null; held = false }

    fun hold() { if (song != null && !held) { held = true; edith.link.hush(); song?.let { tell(it, false) } } }

    fun go() { if (held) { held = false; song?.let { tell(it, true) } } }

    /** Edith's music page, whose buttons work for this song too. */
    fun tell(s: Song? = song, playing: Boolean = on) {
        if (s == null) return
        edith.send(ToEdith.musicInfo(s.artist, s.title, s.seconds))
        edith.send(ToEdith.musicState(playing))
    }

    private interface Out { fun take(pcm: ShortArray): Boolean; fun end() }

    /** Waits while the song is held. false: it is over. */
    private fun wait(mine: Int): Boolean {
        var ms = 0
        while (held && mine == turn && ms < 600_000) { Thread.sleep(100); ms += 100 }
        return mine == turn && !held
    }

    private inner class Edithwards(val mine: Int) : Out {
        private var first = true
        override fun take(pcm: ShortArray): Boolean {
            if (held) { first = true; if (!wait(mine)) return false }
            if (first) {   // her own words come first
                var ms = 0
                while ((edith.speaker.busy || edith.link.soundPlaying) && ms < 12_000) { if (mine != turn) return false; Thread.sleep(50); ms += 50 }
                if (held) return take(pcm)
                edith.link.hurry(true)
            }
            while (edith.link.soundWaiting > 3000) { if (mine != turn) return false; if (held) return take(pcm); Thread.sleep(60) }
            if (mine != turn || edith.now.value.link != Link.READY) return false
            edith.link.say(pcm, first, false, music = true)
            first = false
            return true
        }
        override fun end() { if (mine == turn && !first) edith.link.say(null, first = false, end = true) else if (!first) edith.link.hush() }
    }

    private inner class Phonewards(val mine: Int) : Out {
        private val sounds = app.getSystemService(AudioManager::class.java)
        private val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setOnAudioFocusChangeListener({ if (it == AudioManager.AUDIOFOCUS_LOSS || it == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) hold() }, edith.main).build()
            .also { sounds.requestAudioFocus(it) }
        private val t = AudioTrack.Builder().setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(VoiceClip.RATE).setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
            .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(VoiceClip.RATE).build().apply { play() }
        override fun take(pcm: ShortArray): Boolean {
            if (held) { t.pause(); if (!wait(mine)) return false; t.play() }
            var at = 0
            while (at < pcm.size) {
                if (mine != turn) return false
                val n = t.write(pcm, at, minOf(1600, pcm.size - at))
                if (n <= 0) return false
                at += n
            }
            return true
        }
        override fun end() { runCatching { if (mine == turn) { t.stop(); Thread.sleep(500) } }; t.release(); sounds.abandonAudioFocusRequest(focus) }
    }

    /** Reads the song piece by piece as 16 kHz mono. to: false ends it. */
    private fun decode(s: Song, mine: Int, to: (ShortArray) -> Boolean) {
        val x = MediaExtractor()
        var codec: MediaCodec? = null
        try {
            if (s.uri.startsWith("https://")) x.setDataSource(s.uri) else x.setDataSource(app, Uri.parse(s.uri), null)
            val i = (0 until x.trackCount).first { x.getTrackFormat(it).getString(MediaFormat.KEY_MIME)!!.startsWith("audio/") }
            x.selectTrack(i)
            val f = x.getTrackFormat(i)
            codec = MediaCodec.createDecoderByType(f.getString(MediaFormat.KEY_MIME)!!).apply { configure(f, null, null, 0); start() }
            var slim = Slim(f.getInteger(MediaFormat.KEY_SAMPLE_RATE), f.getInteger(MediaFormat.KEY_CHANNEL_COUNT))
            val info = MediaCodec.BufferInfo()
            var fed = false
            while (mine == turn) {
                if (!fed) codec.dequeueInputBuffer(10_000).takeIf { it >= 0 }?.let { b ->
                    val n = x.readSampleData(codec.getInputBuffer(b)!!, 0)
                    if (n < 0) { codec.queueInputBuffer(b, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); fed = true }
                    else { codec.queueInputBuffer(b, 0, n, x.sampleTime, 0); x.advance() }
                }
                val b = codec.dequeueOutputBuffer(info, 10_000)
                if (b == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) codec.outputFormat.let { slim = Slim(it.getInteger(MediaFormat.KEY_SAMPLE_RATE), it.getInteger(MediaFormat.KEY_CHANNEL_COUNT)) }
                else if (b >= 0) {
                    val raw = ShortArray(info.size / 2)
                    codec.getOutputBuffer(b)!!.apply { position(info.offset); limit(info.offset + info.size) }.order(ByteOrder.nativeOrder()).asShortBuffer().get(raw)
                    codec.releaseOutputBuffer(b, false)
                    slim.feed(raw)
                    // tenths of a second: whole blocks for Edith, and a stop is heard at once
                    while (slim.ready >= PIECE) if (!to(slim.take(PIECE))) return
                    if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) { if (slim.ready > 1) to(slim.take(slim.ready)); return }
                }
            }
        } finally {
            runCatching { codec?.stop() }
            codec?.release()
            x.release()
        }
    }

    companion object {
        const val PIECE = VoiceClip.RATE / 10
    }
}

/** Any PCM to 16 kHz mono: what the small loudspeaker cannot play is filtered out first, else it would come back as noise. */
class Slim(rate: Int, private val channels: Int) {
    private val step = rate.toDouble() / VoiceClip.RATE
    private val taps = FloatArray(if (step > 1) 31 else 1).also { h ->
        if (h.size == 1) h[0] = 1f else {
            val cut = .45 / step
            val mid = h.size / 2
            for (i in h.indices) {
                val n = i - mid
                val sinc = if (n == 0) 2 * cut else kotlin.math.sin(2 * Math.PI * cut * n) / (Math.PI * n)
                h[i] = (sinc * (.54 - .46 * kotlin.math.cos(2 * Math.PI * i / (h.size - 1)))).toFloat()
            }
            val sum = h.sum()
            for (i in h.indices) h[i] = h[i] / sum
        }
    }
    private var had = FloatArray(taps.size)   // the end of what came before
    private var pos = taps.size.toDouble()
    private var out = ShortArray(8192)
    var ready = 0
        private set

    fun feed(pcm: ShortArray) {
        val n = pcm.size / channels
        val x = had.copyOf(had.size + n)
        for (i in 0 until n) { var s = 0; for (k in 0 until channels) s += pcm[i * channels + k]; x[had.size + i] = s.toFloat() / channels }
        // pos: the newest of the samples the next output is made of
        while (pos + 1 < x.size) {
            val i = pos.toInt()
            val part = (pos - i).toFloat()
            var a = 0f; var b = 0f
            for (t in taps.indices) { a += taps[t] * x[i - t]; b += taps[t] * x[i + 1 - t] }
            if (ready == out.size) out = out.copyOf(out.size * 2)
            out[ready++] = (a + (b - a) * part).toInt().coerceIn(-32768, 32767).toShort()
            pos += step
        }
        val keep = taps.size
        had = x.copyOfRange(x.size - keep - 1, x.size)
        pos -= (x.size - keep - 1).toDouble()
    }

    fun take(n: Int): ShortArray {
        val r = out.copyOf(n)
        System.arraycopy(out, n, out, 0, ready - n)
        ready -= n
        return r
    }
}
