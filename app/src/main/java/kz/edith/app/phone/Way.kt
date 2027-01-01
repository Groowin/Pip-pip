// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import org.json.JSONObject
import java.util.Locale
import kotlin.math.*

data class Place(val name: String, val lat: Double, val lon: Double)

/** The whole way as the routing service gave it: its shape and its turns, each with the metres from the start. */
class Way(val lat: DoubleArray, val lon: DoubleArray, val steps: List<Step>, val metres: Double, val seconds: Double) {
    /** at: metres from the start where it is done; street: the road after it. */
    class Step(val at: Double, val action: String, val street: String)

    /** Metres along the shape up to each point, stretched to the length the service counted. */
    private val upTo = DoubleArray(lat.size).also { for (i in 1 until lat.size) it[i] = it[i - 1] + metresBetween(lat[i - 1], lon[i - 1], lat[i], lon[i]) }
    private val stretch = if (upTo.last() > 0) metres / upTo.last() else 1.0

    class Spot(val along: Double, val off: Double)

    /** The nearest spot of the way, first a little behind and ahead of where the owner was: a way may cross itself. */
    fun nearest(la: Double, lo: Double, before: Double): Spot {
        fun search(from: Double, to: Double): Spot? {
            var best: Spot? = null
            val k = cos(Math.toRadians(la)) * DEGREE
            for (i in 1 until lat.size) {
                if (upTo[i] * stretch < from || upTo[i - 1] * stretch > to) continue
                val ax = (lon[i - 1] - lo) * k; val ay = (lat[i - 1] - la) * DEGREE
                val bx = (lon[i] - lo) * k; val by = (lat[i] - la) * DEGREE
                val dx = bx - ax; val dy = by - ay
                val l2 = dx * dx + dy * dy
                // only the part of this stretch that lies between from and to: a road back runs along the road there
                val start = upTo[i - 1] * stretch
                val long = upTo[i] * stretch - start
                val low = if (long > 0) ((from - start) / long).coerceIn(0.0, 1.0) else 0.0
                val high = if (long > 0) ((to - start) / long).coerceIn(low, 1.0) else 1.0
                val t = if (l2 > 0) (-(ax * dx + ay * dy) / l2).coerceIn(low, high) else 0.0
                val off = hypot(ax + t * dx, ay + t * dy)
                if (best == null || off < best.off - .01) best = Spot((upTo[i - 1] + t * (upTo[i] - upTo[i - 1])) * stretch, off)
            }
            return best
        }
        val near = search(before - 60, before + 700)
        return if (near != null && near.off < LOST) near else search(0.0, Double.MAX_VALUE)!!
    }

    /** The spot so many metres from the start, and which way the road goes there, degrees from north. */
    fun place(along: Double): Triple<Double, Double, Double> {
        val raw = (along / stretch).coerceIn(0.0, upTo.last())
        var i = 1
        while (i < lat.size - 1 && (upTo[i] <= raw || upTo[i] == upTo[i - 1])) i++
        val l = upTo[i] - upTo[i - 1]
        val t = if (l > 0) (raw - upTo[i - 1]) / l else 0.0
        val dir = Math.toDegrees(atan2((lon[i] - lon[i - 1]) * cos(Math.toRadians(lat[i])), lat[i] - lat[i - 1]))
        return Triple(lat[i - 1] + (lat[i] - lat[i - 1]) * t, lon[i - 1] + (lon[i] - lon[i - 1]) * t, (dir + 360) % 360)
    }

    /** The points from one distance to another, both ends included. */
    fun between(from: Double, to: Double): List<Pair<Double, Double>> {
        val a = place(from); val b = place(to)
        return listOf(a.first to a.second) + lat.indices.filter { upTo[it] * stretch > from && upTo[it] * stretch < to }.map { lat[it] to lon[it] } + (b.first to b.second)
    }

    /** The shape for Edith's screen: x, y of at most MAX points, 0..255, north up, in its true proportions. */
    fun shape(): ByteArray {
        val k = cos(Math.toRadians(lat.average()))
        val x = DoubleArray(lat.size) { lon[it] * k }
        val y = DoubleArray(lat.size) { -lat[it] }
        val left = x.min(); val top = y.min()
        val side = max(x.max() - left, y.max() - top).coerceAtLeast(1e-9)
        val px = DoubleArray(x.size) { (x[it] - left) / side * 255 }
        val py = DoubleArray(y.size) { (y[it] - top) / side * 255 }
        var slack = .8
        var keep = simple(px, py, slack)
        while (keep.size > MAX) { slack *= 1.4; keep = simple(px, py, slack) }
        return ByteArray(keep.size * 2) { (if (it % 2 == 0) px[keep[it / 2]] else py[keep[it / 2]]).roundToInt().coerceIn(0, 255).toByte() }
    }

    companion object {
        const val MAX = 72            // GB_PATH_MAX in firmware/main/core/gb_proto.h
        const val LOST = 45.0
        private const val DEGREE = 111_195.0

        fun metresBetween(la1: Double, lo1: Double, la2: Double, lo2: Double) =
            hypot((lo2 - lo1) * cos(Math.toRadians((la1 + la2) / 2)), la2 - la1) * DEGREE

        /** Douglas and Peucker: the points without which the line would be off by more than slack. */
        fun simple(x: DoubleArray, y: DoubleArray, slack: Double): List<Int> {
            val keep = BooleanArray(x.size)
            keep[0] = true
            keep[x.size - 1] = true
            val todo = ArrayDeque(listOf(0 to x.size - 1))
            while (todo.isNotEmpty()) {
                val (a, b) = todo.removeLast()
                val dx = x[b] - x[a]; val dy = y[b] - y[a]
                val l = hypot(dx, dy)
                var far = slack
                var at = -1
                for (i in a + 1 until b) {
                    val d = if (l > 0) abs((x[i] - x[a]) * dy - (y[i] - y[a]) * dx) / l else hypot(x[i] - x[a], y[i] - y[a])
                    if (d > far) { far = d; at = i }
                }
                if (at > 0) { keep[at] = true; todo.addLast(a to at); todo.addLast(at to b) }
            }
            return x.indices.filter { keep[it] }
        }

        /** Google's "encoded polyline", 5 decimals. */
        fun points(s: String): Pair<DoubleArray, DoubleArray> {
            val la = ArrayList<Double>(); val lo = ArrayList<Double>()
            var i = 0; var a = 0; var o = 0
            fun next(): Int {
                var shift = 0; var r = 0
                while (true) {
                    val c = s[i++].code - 63
                    r = r or ((c and 31) shl shift)
                    shift += 5
                    if (c < 32) return if (r and 1 != 0) (r shr 1).inv() else r shr 1
                }
            }
            while (i < s.length) { a += next(); o += next(); la += a / 1e5; lo += o / 1e5 }
            return la.toDoubleArray() to lo.toDoubleArray()
        }

        /** The answer of an OSRM server, or null when there is no way. */
        fun parse(raw: String, to: String): Way? {
            val o = JSONObject(raw)
            if (o.optString("code") != "Ok") return null
            val r = o.getJSONArray("routes").getJSONObject(0)
            val (la, lo) = points(r.getString("geometry"))
            if (la.size < 2) return null
            val legs = r.getJSONArray("legs")
            val all = (0 until legs.length()).flatMap { l -> legs.getJSONObject(l).getJSONArray("steps").let { s -> (0 until s.length()).map(s::getJSONObject) } }
            val out = ArrayList<Step>()
            var at = 0.0
            for ((i, s) in all.withIndex()) {
                val m = s.getJSONObject("maneuver")
                action(m, all.getOrNull(i + 1)?.optJSONObject("maneuver"))?.let { act ->
                    val exit = m.optInt("exit")
                    // on a roundabout the road comes after the step that leaves it
                    val street = (if (act.startsWith("roundabout")) all.getOrNull(i + 1)?.let(::road).orEmpty().ifEmpty { road(s) } else road(s))
                    out += Step(at, act, if (act == "finish") to else if (exit > 0) listOf("$exit-шығу", street).filter { it.isNotEmpty() }.joinToString(", ") else street)
                }
                at += s.optDouble("distance", 0.0)
            }
            if (out.lastOrNull()?.action != "finish") out += Step(r.getDouble("distance"), "finish", to)
            return Way(la, lo, out, r.getDouble("distance"), r.getDouble("duration"))
        }

        private fun road(s: JSONObject) = s.optString("name").ifEmpty { s.optString("ref") }

        /** In the words of Gadgetbridge (NAV_WORDS in gb_proto.c); null: nothing to do there. */
        private fun action(m: JSONObject, next: JSONObject?): String? {
            val side = m.optString("modifier")
            val plain = when (side) {
                "left" -> "left"; "slight left" -> "left_slight"; "sharp left" -> "left_sharp"
                "right" -> "right"; "slight right" -> "right_slight"; "sharp right" -> "right_sharp"
                "uturn" -> "uturn_left"
                else -> null
            }
            return when (m.optString("type")) {
                "depart", "new name", "notification", "exit roundabout", "exit rotary" -> null
                "arrive" -> "finish"
                "fork", "merge", "on ramp", "off ramp" -> if ("left" in side) "keep_left" else if ("right" in side) "keep_right" else null
                "roundabout", "rotary" -> {
                    val from = m.optInt("bearing_before", -1)
                    val to = next?.optInt("bearing_after", -1) ?: -1
                    if (from < 0 || to < 0) "roundabout_straight" else when (val d = (to - from + 540) % 360 - 180) {
                        in -45..45 -> "roundabout_straight"
                        in 46..150 -> "roundabout_right"
                        in -150..-46 -> "roundabout_left"
                        else -> if (abs(d) > 150) "roundabout_uturn" else "roundabout_straight"
                    }
                }
                else -> plain
            }
        }
    }
}

/** Follows the owner along a way: what to show for each fix. No Android in it. */
class Trip(val way: Way, val walk: Boolean) {
    /** turn: for the screen; along: 0..1000 of the way is behind; say: a sentence for now, or null.
     *  lat, lon: where to draw the owner, on the way when they are on it; dir: which way it goes there; at: metres behind. */
    class Sight(val turn: Turn, val along: Int, val say: String?, val lost: Boolean = false, val there: Boolean = false,
                val lat: Double = 0.0, val lon: Double = 0.0, val dir: Double? = null, val at: Double = 0.0)

    private var behind = 0.0
    private var strayed = 0
    private var told = -1
    private var arrived = false

    fun at(lat: Double, lon: Double, accuracy: Double, nowMs: Long): Sight {
        val s = way.nearest(lat, lon, behind)
        // a poor fix is not a wrong turn
        strayed = if (s.off > Way.LOST + accuracy.coerceIn(0.0, 60.0)) strayed + 1 else 0
        if (strayed == 0) behind = s.along
        val left = (way.metres - behind).coerceAtLeast(0.0)
        val i = way.steps.indexOfFirst { it.at > behind + (if (walk) 4 else 8) }.let { if (it < 0) way.steps.lastIndex else it }
        val step = way.steps[i]
        val off = (step.at - behind).coerceAtLeast(0.0)
        val there = strayed == 0 && left < if (walk) 20 else 35
        val say = if (there && !arrived) { arrived = true; told = i; words(step, off, true) } else if (told != i && strayed == 0 && off <= if (walk) 35 else 220) { told = i; words(step, off, there) } else null
        val eta = java.time.Instant.ofEpochMilli(nowMs + (way.seconds * left / way.metres.coerceAtLeast(1.0) * 1000).toLong()).atZone(java.time.ZoneId.systemDefault())
        val on = if (strayed == 0 && s.off < Way.LOST) way.place(behind) else null
        return Sight(Turn(distance(off), step.street.ifEmpty { WORDS[step.action].orEmpty() }, String.format(Locale.ROOT, "%02d:%02d", eta.hour, eta.minute), step.action),
            (behind * 1000 / way.metres.coerceAtLeast(1.0)).toInt().coerceIn(0, 1000), say, strayed >= 4, there,
            on?.first ?: lat, on?.second ?: lon, on?.third, behind)
    }

    private fun words(s: Way.Step, off: Double, there: Boolean): String = when {
        s.action == "finish" -> if (there) "Жеттік: ${s.street}." else "Жақындап қалдық."
        else -> (if (off > 25) "${distance(off).replace(" м", " метрден")} кейін " else "Енді ") + (WORDS[s.action] ?: "тура").replaceFirstChar { it.lowercase() } +
            (if (s.street.isEmpty()) "." else ": ${s.street}.")
    }

    companion object {
        private val WORDS = mapOf("left" to "Солға бұрыл", "left_slight" to "Сәл солға", "left_sharp" to "Кілт солға бұрыл", "right" to "Оңға бұрыл", "right_slight" to "Сәл оңға",
            "right_sharp" to "Кілт оңға бұрыл", "keep_left" to "Сол жақпен жүр", "keep_right" to "Оң жақпен жүр", "uturn_left" to "Кері бұрыл", "roundabout_straight" to "Айналмадан тура өт",
            "roundabout_left" to "Айналмадан солға", "roundabout_right" to "Айналмадан оңға", "roundabout_uturn" to "Айналмадан кері қайт")

        /** Steady numbers: the last digits would only flicker. */
        fun distance(m: Double): String = when {
            m < 95 -> "${(m / 10).roundToInt() * 10} м"
            m < 975 -> "${(m / 50).roundToInt() * 50} м"
            m < 99_500 -> String.format(Locale.ROOT, "%.1f", m / 1000).removeSuffix(".0").replace('.', ',') + " км"
            else -> "${(m / 1000).roundToInt()} км"
        }

        fun time(s: Double): String {
            val m = (s / 60).roundToInt().coerceAtLeast(1)
            return if (m < 60) "$m мин" else "${m / 60} сағ" + if (m % 60 > 0) " ${m % 60} мин" else ""
        }
    }
}
