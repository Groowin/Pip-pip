// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import kz.edith.app.Http
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.URLEncoder
import java.util.Locale
import kotlin.math.*

/** The ground around where a trip began, in metres to the east and the north. */
class Flat(private val lat: Double, private val lon: Double) {
    private val k = cos(Math.toRadians(lat)) * DEGREE
    fun of(la: Double, lo: Double) = (lo - lon) * k to (la - lat) * DEGREE
    private companion object { const val DEGREE = 111_195.0 }
}

/** A street in those metres. kind: nm_kind_t of firmware/main/core/navmap.h. limit: km/h in the direction of its points, back: against it; 0: no word of it. */
class Road(val kind: Int, val x: FloatArray, val y: FloatArray, val limit: Int, val back: Int, val drive: Boolean)

/** What lies around the way: the streets and their speed limits from OpenStreetMap, asked for part by part, and the
 *  piece of it that Edith's screen holds. Without an answer the way alone is shown. Nothing is kept. */
class Streets(
    private val way: Way, private val flat: Flat, private val walk: Boolean,
    /** server: 0, 1, ...; another one each time the last did not answer. */
    private val ask: (server: Int, query: String) -> String = { n, q ->
        Http.text("https://${SERVERS[n % SERVERS.size]}/api/interpreter", mapOf("User-Agent" to "EdithRobot/1.5 (Android)", "Content-Type" to "application/x-www-form-urlencoded"),
            ("data=" + URLEncoder.encode(q, "UTF-8")).toByteArray(), 25_000)
    },
) {
    private val reach = if (walk) 350.0 else 650.0
    private val ahead = if (walk) 80.0 else 250.0
    private val part = if (walk) 1500.0 else 4000.0

    @Volatile private var roads: List<List<Road>> = emptyList()
    @Volatile private var known = 0.0            // metres of the way whose streets are here
    @Volatile private var quiet = 0L             // no question before that time
    @Volatile private var fresh = false
    private var failed = 0
    private var server = 0
    private var tx = Double.NaN
    private var ty = 0.0

    fun add(r: List<Road>) {
        roads = (roads + listOf(r)).takeLast(3)
        fresh = true
    }

    /** Edith forgot her piece. */
    fun again() { fresh = true }

    /** Time to ask for the next part? */
    fun hungry(along: Double, now: Long) = now >= quiet && known < way.metres && along > known - part * .35

    /** Blocking. false: the service did not answer, later again. */
    fun fetch(along: Double, now: Long): Boolean {
        val from = max(known, along - 200).coerceIn(0.0, way.metres)
        val to = min(max(along, known) + part, way.metres)
        quiet = now + 60_000
        return try {
            add(parse(ask(server, query(way, from, to, walk)), flat))
            known = to
            failed = 0
            quiet = now
            true
        } catch (e: Exception) {
            if (e !is IOException && e !is org.json.JSONException) throw e
            server++
            failed++
            // "busy" is often over in seconds: three times each server soon, then they are left alone for longer and longer
            quiet = now + if (failed < SERVERS.size * 3) 4_000L else 60_000L shl (failed - SERVERS.size * 3).coerceAtMost(3)
            false
        }
    }

    /** Does Edith need another piece of the map here? */
    fun stale(x: Double, y: Double) = fresh || tx.isNaN() || hypot(x - tx, y - ty) > if (walk) 100 else 180

    /** The way and the streets around (x, y), more of them towards dir: a tile of core/navmap.h. at: metres of the way behind. */
    fun tile(x: Double, y: Double, dir: Double, at: Double): ByteArray {
        fresh = false
        tx = x; ty = y
        val ox = x.roundToInt(); val oy = y.roundToInt()
        val out = ByteArrayOutputStream()
        fun n32(v: Int) { for (s in 0..24 step 8) out.write(v shr s) }
        fun n16(v: Int) { out.write(v); out.write(v shr 8) }
        fun line(kind: Int, px: FloatArray, py: FloatArray): Boolean {
            if (out.size() + 2 + px.size * 4 > FULL || px.size > 255) return false
            out.write(kind)
            out.write(px.size)
            for (i in px.indices) { n16((px[i] - ox).roundToInt().coerceIn(-32000, 32000)); n16((py[i] - oy).roundToInt().coerceIn(-32000, 32000)) }
            return true
        }
        n32(ox); n32(oy)
        val to = min(at + reach * 1.5, way.metres)
        val p = way.between(max(at - 250, 0.0), to).map { flat.of(it.first, it.second) }
        var slack = 1.5
        var w = thin(FloatArray(p.size) { p[it].first.toFloat() }, FloatArray(p.size) { p[it].second.toFloat() }, slack)
        while (w.first.size > 120) { slack *= 1.5; w = thin(w.first, w.second, slack) }
        line(0, w.first, w.second)
        if (to >= way.metres) { val e = flat.of(way.lat.last(), way.lon.last()); line(4, floatArrayOf(e.first.toFloat()), floatArrayOf(e.second.toFloat())) }

        val cx = x + sin(Math.toRadians(dir)) * ahead; val cy = y + cos(Math.toRadians(dir)) * ahead
        val near = ArrayList<Pair<Double, Road>>()
        for (r in roads.flatten()) for ((a, b) in inside(r, cx, cy)) {
            val (px, py) = thin(r.x.copyOfRange(a, b + 1), r.y.copyOfRange(a, b + 1), 3.0)
            val piece = Road(r.kind, px, py, 0, 0, r.drive)
            // the wide roads first, then what is nearest
            near += (1 until px.size).minOf { off(piece, it, x, y).first } * (if (r.kind == 1) .3 else 1.0) to piece
        }
        near.sortBy { it.first }
        for ((_, r) in near) if (!line(r.kind, r.x, r.y) && out.size() > FULL - 12) break
        return out.toByteArray()
    }

    /** The parts of a street within reach, as first and last point; a stretch that only passes through counts, too. */
    private fun inside(r: Road, cx: Double, cy: Double): List<Pair<Int, Int>> {
        val out = ArrayList<Pair<Int, Int>>()
        var from = -1
        for (i in 1 until r.x.size) {
            val seen = off(r, i, cx, cy).first < reach
            if (seen && from < 0) from = i - 1
            if (!seen && from >= 0) { out += from to i - 1; from = -1 }
            else if (from >= 0 && i - from >= 200) { out += from to i; from = i }
        }
        if (from >= 0 && from < r.x.size - 1) out += from to r.x.size - 1
        return out
    }

    /** How far (x, y) is from the stretch that ends at point i, and the direction of it, degrees. */
    private fun off(r: Road, i: Int, x: Double, y: Double): Pair<Double, Double> {
        val ax = r.x[i - 1] - x; val ay = r.y[i - 1] - y
        val dx = (r.x[i] - r.x[i - 1]).toDouble(); val dy = (r.y[i] - r.y[i - 1]).toDouble()
        val l2 = dx * dx + dy * dy
        val t = if (l2 > 0) (-(ax * dx + ay * dy) / l2).coerceIn(0.0, 1.0) else 0.0
        return hypot(ax + t * dx, ay + t * dy) to Math.toDegrees(atan2(dx, dy))
    }

    /** km/h allowed on the road one goes along here; 0: nobody wrote it down. */
    fun limit(x: Double, y: Double, dir: Double): Int {
        if (walk) return 0
        var best = 18.0
        var limit = 0
        for (part in roads) for (r in part) if (r.drive) for (i in 1 until r.x.size) {
            if (min(r.x[i - 1], r.x[i]) > x + best || max(r.x[i - 1], r.x[i]) < x - best || min(r.y[i - 1], r.y[i]) > y + best || max(r.y[i - 1], r.y[i]) < y - best) continue
            val (d, way) = off(r, i, x, y)
            val turn = abs((way - dir + 540).mod(360.0) - 180)
            if (d < best && (turn < 35 || turn > 145)) { best = d; limit = if (turn < 90) r.limit else r.back }
        }
        return limit
    }

    companion object {
        private val SERVERS = listOf("overpass-api.de", "overpass.private.coffee")
        private const val FULL = 1960               // NM_BYTES, 2047, with some air; less to send

        private fun thin(x: FloatArray, y: FloatArray, slack: Double): Pair<FloatArray, FloatArray> {
            val keep = Way.simple(DoubleArray(x.size) { x[it].toDouble() }, DoubleArray(y.size) { y[it].toDouble() }, slack)
            return FloatArray(keep.size) { x[keep[it]] } to FloatArray(keep.size) { y[keep[it]] }
        }

        private val WIDE = setOf("motorway", "trunk", "primary", "secondary")
        private val NARROW = setOf("footway", "path", "pedestrian", "steps", "cycleway")

        /** Overpass QL: the streets along the way from one distance to another. */
        fun query(way: Way, from: Double, to: Double, walk: Boolean): String {
            val p = way.between(from, to)
            val la = DoubleArray(p.size) { p[it].first }; val lo = DoubleArray(p.size) { p[it].second }
            var slack = 3e-4                          // about 30 m: the band is ten times as wide
            var keep = Way.simple(lo, la, slack)
            while (keep.size > 60) { slack *= 1.5; keep = Way.simple(lo, la, slack) }
            val line = keep.joinToString(",") { String.format(Locale.ROOT, "%.5f,%.5f", la[it], lo[it]) }
            val kinds = "(motorway|trunk|primary|secondary|tertiary)(_link)?|unclassified|residential|living_street" + if (walk) "|pedestrian|footway|path|steps" else ""
            return "[out:json][timeout:20];way(around:${if (walk) 200 else 320},$line)[highway~\"^($kinds)$\"];out geom qt;"
        }

        fun parse(raw: String, flat: Flat): List<Road> {
            val all = JSONObject(raw).getJSONArray("elements")
            return (0 until all.length()).mapNotNull { n ->
                val e = all.getJSONObject(n)
                val g = e.optJSONArray("geometry") ?: return@mapNotNull null
                val p = (0 until g.length()).mapNotNull { i -> g.optJSONObject(i)?.let { flat.of(it.getDouble("lat"), it.getDouble("lon")) } }
                if (p.size < 2) return@mapNotNull null
                val t = e.optJSONObject("tags") ?: JSONObject()
                val kind = t.optString("highway").removeSuffix("_link")
                val both = speed(t.optString("maxspeed"))
                Road(if (kind in WIDE) 1 else if (kind in NARROW) 3 else 2, FloatArray(p.size) { p[it].first.toFloat() }, FloatArray(p.size) { p[it].second.toFloat() },
                    speed(t.optString("maxspeed:forward")).takeIf { it > 0 } ?: both, speed(t.optString("maxspeed:backward")).takeIf { it > 0 } ?: both, kind !in NARROW)
            }
        }

        /** "60", "40 mph", "KZ:urban" -> km/h; 0 when it is no number. */
        fun speed(s: String): Int {
            val n = Regex("^\\d{1,3}").find(s)?.value?.toInt()
            return when {
                n != null -> if ("mph" in s) (n * 1.609).roundToInt() else n
                s.endsWith(":urban") -> 60        // Kazakhstan and its neighbours
                s.endsWith(":rural") -> 90
                s.endsWith(":living_street") -> 20
                else -> 0
            }
        }
    }
}

/** Is it too fast? Red at once, a word only when it lasts, and not again within a minute. */
class Pace {
    class Verdict(val over: Boolean, val say: String?)

    private var since = -1L
    private var said = -60_000L
    private var told = false

    fun at(kmh: Int, limit: Int, now: Long): Verdict {
        val over = limit > 0 && kmh > if (since >= 0) limit else limit + 3
        if (!over) { since = -1; told = false; return Verdict(false, null) }
        if (since < 0) since = now
        val say = !told && now - since >= 2500 && now - said >= 60_000
        if (say) { told = true; said = now }
        return Verdict(true, if (say) "Баяула, мұнда шектеу $limit." else null)
    }
}
