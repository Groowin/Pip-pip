// SPDX-License-Identifier: MIT
package kz.edith.app.link

import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.util.Locale

/** What Edith tells the phone: JSON lines, see gb_fmt_* in firmware/main/core/gb_proto.c. */
sealed interface FromEdith {
    data class Version(val firmware: String) : FromEdith
    data class Battery(val percent: Int, val charging: Boolean) : FromEdith
    data class Steps(val more: Int) : FromEdith
    data class Music(val command: String) : FromEdith
    data class Call(val accept: Boolean) : FromEdith
    data class Dismiss(val id: Long) : FromEdith
    data class FindPhone(val on: Boolean) : FromEdith
    data class CalendarIds(val ids: List<Long>) : FromEdith
    data object VoiceStart : FromEdith
    data object VoiceCancel : FromEdith
    /** All of the question was sent: so many samples, and how Edith is doing (a JSON object). */
    data class VoiceEnd(val samples: Int, val state: String) : FromEdith

    companion object {
        fun parse(line: String): FromEdith? = try {
            val o = JSONObject(line)
            val n = o.optString("n")
            when (o.optString("t")) {
                "ver" -> Version(o.optString("fw"))
                "status" -> Battery(o.optInt("bat", -1), o.optInt("chg") == 1)
                "act" -> Steps(o.optInt("stp"))
                "music" -> Music(n)
                "call" -> Call(n == "accept")
                "notify" -> if (n == "dismiss") Dismiss(o.optLong("id")) else null
                "findPhone" -> FindPhone(o.optBoolean("n"))
                "force_calendar_sync" -> {
                    val a = o.optJSONArray("ids") ?: JSONArray()
                    CalendarIds(List(a.length()) { a.getLong(it) })
                }
                "voice" -> when (n) {
                    "start" -> VoiceStart
                    "cancel" -> VoiceCancel
                    "end" -> VoiceEnd(o.optInt("samples"), (o.optJSONObject("st") ?: JSONObject()).toString())
                    else -> null
                }
                else -> null
            }
        } catch (_: JSONException) {
            null
        }
    }
}

/** Puts notifications of any size back together into lines. */
class LineReader(private val onLine: (String) -> Unit) {
    private val buf = java.io.ByteArrayOutputStream()

    fun feed(data: ByteArray) {
        for (b in data) {
            if (b == '\n'.code.toByte() || b == '\r'.code.toByte()) {
                if (buf.size() > 0) onLine(buf.toString("UTF-8"))
                buf.reset()
            } else if (buf.size() < 8192) {
                buf.write(b.toInt())
            }
        }
    }

    fun reset() = buf.reset()
}

/** What the phone tells Edith. The texts are cut to what her screen and buffers hold. */
object ToEdith {
    /** Bytes above 127 mean Latin-1 in this protocol, so every other letter goes as \\uXXXX. */
    private fun ascii(json: String) = buildString(json.length * 2) {
        for (c in json) if (c.code < 0x7F) append(c) else append("\\u").append(c.code.toString(16).padStart(4, '0'))
    }

    private fun gb(vararg f: Pair<String, Any?>): String {
        val o = JSONObject()
        for ((k, v) in f) if (v != null) o.put(k, v)
        return "\u0010GB(${ascii(o.toString())})\n"
    }

    fun time(epochS: Long, offsetMin: Int): String =
        "\u0010setTime($epochS);E.setTimeZone(${String.format(Locale.ROOT, "%.4f", offsetMin / 60.0)});\n"

    /** owner: how Edith calls the owner; "" when not told. */
    fun hello(ai: Boolean, owner: String = "") = gb("t" to "edith", "ai" to ai, "owner" to owner.fit(23).ifEmpty { null })
    fun calendarSync() = gb("t" to "force_calendar_sync_start")

    /** max: bytes of text, 500 for firmware before 2.3.0. */
    fun notify(id: Long, app: String, title: String, body: String, sender: String? = null, max: Int = 500) =
        gb("t" to "notify", "id" to id, "src" to app.fit(31), "title" to title.fit(95), "sender" to sender?.fit(63), "body" to body.fit(max))

    fun notifyGone(id: Long) = gb("t" to "notify-", "id" to id)

    fun call(state: String, name: String, number: String) =
        gb("t" to "call", "cmd" to state, "name" to name.fit(95), "number" to number.fit(63))

    fun musicInfo(artist: String, track: String, seconds: Int) =
        gb("t" to "musicinfo", "artist" to artist.fit(63), "track" to track.fit(95), "dur" to seconds)

    fun musicState(playing: Boolean) = gb("t" to "musicstate", "state" to if (playing) "play" else "pause")

    fun weather(place: String, sky: String, temp: Int, high: Int, low: Int, humidity: Int, rain: Int, code: Int) =
        gb("t" to "weather", "temp" to temp + 273, "hi" to high + 273, "lo" to low + 273, "hum" to humidity,
            "rain" to rain, "code" to code, "txt" to sky.fit(63), "loc" to place.fit(47))

    fun find(on: Boolean) = gb("t" to "find", "n" to on)

    fun calendar(id: Long, startS: Long, seconds: Long, title: String, allDay: Boolean) =
        gb("t" to "calendar", "id" to id, "type" to 0, "timestamp" to startS, "durationInSeconds" to seconds,
            "title" to title.fit(95), "allDay" to allDay)

    fun calendarGone(id: Long) = gb("t" to "calendar-", "id" to id)

    /** icon: GB_ICON x GB_ICON pixels, 2 bits each (see Nav.icon). */
    fun nav(street: String, distance: String, eta: String, action: String, iconBase64: String?, along: Int? = null) =
        gb("t" to "nav", "instr" to street.fit(95), "distance" to distance.fit(31), "action" to action,
            "eta" to eta.fit(15), "icon" to iconBase64, "along" to along)

    /** The whole way before it begins, firmware 2.5.0 and later: shapeBase64 = x, y of each point (Way.shape). */
    fun path(to: String, distance: String, time: String, shapeBase64: String) =
        gb("t" to "path", "instr" to to.fit(95), "distance" to distance.fit(31), "eta" to time.fit(31), "icon" to shapeBase64)

    /** Firmware 2.6.0 and later. The streets around: Streets.tile. trip: another number has another origin. */
    fun map(trip: Int, tileBase64: String) = gb("t" to "map", "id" to trip, "icon" to tileBase64)

    /** Where the owner is on it: metres from the origin, degrees, km/h (-1: not known), the limit there and the phone's low battery (0: none). */
    fun pos(trip: Int, x: Double, y: Double, dir: Double?, kmh: Int, limit: Int, over: Boolean, low: Int) =
        gb("t" to "pos", "id" to trip, "x" to Math.round(x * 10) / 10.0, "y" to Math.round(y * 10) / 10.0, "dir" to dir?.toInt(), "kmh" to kmh,
            "limit" to limit.takeIf { it > 0 }, "over" to over.orNull(), "low" to low.takeIf { it > 0 })

    fun navEnd() = gb("t" to "nav")

    /** actionMax: bytes her firmware takes, 23 before 2.4.0, 159 since. asks: nobody asked, she speaks first. more: she listens for an answer. voice: say() and sound follow. */
    fun answer(ok: Boolean, face: String, line: String, heard: String, action: String, max: Int = 400, asks: Boolean = false, more: Boolean = false, voice: Boolean = false, actionMax: Int = 23) =
        gb("t" to "ai", "ok" to ok, "face" to face, "line" to line.fit(max), "heard" to heard.fit(95), "action" to action.takeIf { it.length <= actionMax }.orEmpty(),
            "asks" to asks.orNull(), "more" to more.orNull(), "voice" to voice.orNull())

    private fun Boolean.orNull() = if (this) true else null

    /** music: a song the owner asked for; it plays at night, too (firmware 2.5.0). */
    fun say(on: Boolean, music: Boolean = false) = gb("t" to "say", "n" to on, "music" to music.orNull())
    /** The first byte of a write that holds a block of sound: GB_SOUND in firmware/main/core/gb_proto.h. */
    const val SOUND: Byte = 1
}

/** The longest beginning that takes at most max bytes as UTF-8, without half a letter. */
fun String.fit(max: Int): String {
    var bytes = 0
    var i = 0
    while (i < length) {
        val c = codePointAt(i)
        bytes += when { c < 0x80 -> 1; c < 0x800 -> 2; c < 0x10000 -> 3; else -> 4 }
        if (bytes > max) return substring(0, i)
        i += Character.charCount(c)
    }
    return this
}
