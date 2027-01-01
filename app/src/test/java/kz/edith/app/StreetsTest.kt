package kz.edith.app

import kz.edith.app.phone.*
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The live map: what goes to Edith's screen for each fix, and how fast one may go there. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class StreetsTest {
    private val la0 = 43.24; private val lo0 = 76.94
    private val flat = Flat(la0, lo0)
    private fun la(north: Double) = la0 + north / 111_195.0
    private fun lo(east: Double) = lo0 + east / (111_195.0 * Math.cos(Math.toRadians(la0)))
    /** 800 m to the north, then 500 m to the west. */
    private val way = Way(doubleArrayOf(la(0.0), la(800.0), la(800.0)), doubleArrayOf(lo(0.0), lo(0.0), lo(-500.0)),
        listOf(Way.Step(800.0, "left", "Сәтбаев көшесі"), Way.Step(1300.0, "finish", "Арбат")), 1300.0, 130.0)

    private fun osm(kind: String, vararg p: Pair<Double, Double>, tags: Map<String, String> = emptyMap()) = JSONObject().put("type", "way").put("id", 1)
        .put("tags", JSONObject(tags + ("highway" to kind)))
        .put("geometry", JSONArray(p.map { (x, y) -> JSONObject().put("lat", la(y)).put("lon", lo(x)) }))
    private fun answer(vararg w: JSONObject) = JSONObject().put("version", 0.6).put("elements", JSONArray(w.toList())).toString()

    private class Line(val kind: Int, val points: List<Pair<Int, Int>>)
    /** As the firmware reads it (core/navmap.c). */
    private fun read(t: ByteArray): List<Line> {
        assertTrue("${t.size} bytes", t.size in 15..2047)
        val b = ByteBuffer.wrap(t).order(ByteOrder.LITTLE_ENDIAN)
        val x = b.int; val y = b.int
        val out = ArrayList<Line>()
        while (b.hasRemaining()) { val k = b.get().toInt(); val n = b.get().toInt() and 255; assertTrue(n > 0); out += Line(k, List(n) { b.short + x to b.short + y }) }
        return out
    }

    @Test fun readsTheStreets() {
        val r = Streets.parse(answer(
            osm("primary", 0.0 to 0.0, 0.0 to 900.0, tags = mapOf("maxspeed" to "60", "name" to "Абай")), osm("residential", -50.0 to 400.0, 300.0 to 400.0),
            osm("footway", 5.0 to 0.0, 5.0 to 90.0), osm("motorway", 0.0 to 0.0, 9.0 to 9.0, tags = mapOf("maxspeed" to "KZ:rural", "maxspeed:backward" to "40 mph")),
            JSONObject().put("type", "node").put("id", 4), osm("primary", 1.0 to 1.0)), flat)
        assertEquals(listOf(1, 2, 3, 1), r.map { it.kind })
        assertEquals(listOf(60, 0, 0, 90), r.map { it.limit }); assertEquals(64, r[3].back)
        assertEquals(900f, r[0].y[1], 1f)
        assertEquals(listOf(0, 0, 60, 0, 5, 20), listOf("none", "signals", "RU:urban", "walk?", "5", "20;30").map(Streets::speed))
    }

    @Test fun asksOnlyForTheStreetsAlongTheWay() {
        val q = Streets.query(way, 0.0, 600.0, false)
        assertTrue(q, "around:" in q && "43.24000,76.94000" in q && "out geom" in q && "footway" !in q)
        assertTrue("43.24540," in q)                  // as far as the 600 m, not to the next corner
        assertTrue("footway" in Streets.query(way, 0.0, 600.0, true))
        // a long winding way: still a short question
        val n = 5000
        val long = Way(DoubleArray(n) { la(it * 2.0) }, DoubleArray(n) { lo(Math.sin(it / 9.0) * 60) }, listOf(Way.Step(1.0, "finish", "x")), 20000.0, 3000.0)
        assertTrue(Streets.query(long, 0.0, 4000.0, false).length < 3000)
    }

    @Test fun theTileHoldsTheWayAndTheNearestStreets() {
        val s = Streets(way, flat, false)
        var t = read(s.tile(0.0, 0.0, 0.0, 0.0))
        assertEquals(listOf(0), t.map { it.kind })     // the way alone works as well
        assertEquals(listOf(0 to 0, 0 to 800), t[0].points.take(2).map { (x, y) -> Math.round(x / 10f) * 10 to Math.round(y / 10f) * 10 })
        s.add(Streets.parse(answer(osm("primary", -3000.0 to 200.0, -400.0 to 200.0, 400.0 to 200.0, 3000.0 to 200.0), osm("residential", 9000.0 to 0.0, 9000.0 to 90.0), osm("residential", 50.0 to 0.0, 50.0 to 90.0)), flat))
        t = read(s.tile(0.0, 0.0, 0.0, 0.0))
        assertEquals(listOf(0, 2, 1), t.map { it.kind }.let { k -> listOf(k[0]) + k.drop(1).sortedDescending() })   // not the one 9 km away
        t = read(s.tile(0.0, 800.0, 270.0, 900.0))
        // the end is near: its mark
        assertEquals(-500 to 800, t.first { it.kind == 4 }.points.single().let { (x, y) -> Math.round(x / 10f) * 10 to Math.round(y / 10f) * 10 })
        // a dense town far from where the trip began: never more than fits
        val far = Streets(way, flat, false)
        far.add(List(3000) { i -> Road(2, FloatArray(9) { 100_000f + i % 60 * 20 + it }, FloatArray(9) { -90_000f + i / 60 * 20 + it * it }, 0, 0, true) })
        t = read(far.tile(100_500.0, -89_500.0, 0.0, 0.0))
        assertTrue(t.size > 30 && t.drop(1).all { l -> l.points.all { (x, y) -> Math.abs(x - 100_500) < 3000 && Math.abs(y + 89_500) < 3000 } })
    }

    @Test fun theLimitIsThatOfTheRoadOneIsOn() {
        val s = Streets(way, flat, false)
        assertEquals(0, s.limit(0.0, 100.0, 0.0))
        s.add(listOf(Road(1, floatArrayOf(0f, 0f), floatArrayOf(0f, 900f), 60, 40, true), Road(2, floatArrayOf(-90f, 90f), floatArrayOf(100f, 100f), 20, 20, true), Road(3, floatArrayOf(2f, 2f), floatArrayOf(0f, 900f), 5, 5, false)))
        assertEquals(60, s.limit(3.0, 100.0, 5.0))       // the street across does not count, nor the footpath beside
        assertEquals(40, s.limit(3.0, 100.0, 180.0))
        assertEquals(20, s.limit(40.0, 101.0, 92.0))
        assertEquals(0, s.limit(300.0, 500.0, 0.0))
        assertEquals(0, Streets(way, flat, true).apply { add(listOf(Road(1, floatArrayOf(0f, 0f), floatArrayOf(0f, 900f), 60, 60, true))) }.limit(0.0, 100.0, 0.0))   // on foot
    }

    @Test fun theMapFollowsAndAsksAgainInTime() {
        val asked = ArrayList<String>()
        var fail = true
        val s = Streets(way, flat, false) { n, q -> asked += "$n$q"; if (fail) throw IOException("busy") else answer(osm("primary", 0.0 to 0.0, 0.0 to 900.0, tags = mapOf("maxspeed" to "60"))) }
        assertTrue(s.stale(0.0, 0.0))
        s.tile(0.0, 0.0, 0.0, 0.0)
        assertFalse(s.stale(0.0, 90.0)); assertTrue(s.stale(0.0, 250.0))
        assertTrue(s.hungry(0.0, 1000)); assertFalse(s.fetch(0.0, 1000))
        assertFalse(s.hungry(0.0, 2_000))
        for (t in listOf(5_000L, 9_000L, 13_000L, 17_000L, 21_000L)) { assertTrue(s.hungry(0.0, t)); assertFalse(s.fetch(0.0, t)) }   // each server three times
        assertFalse(s.hungry(0.0, 60_000)); assertTrue(s.hungry(0.0, 130_000))   // busy free services are left alone for a while
        fail = false
        assertTrue(s.fetch(0.0, 130_000)); assertEquals(('0'..'6').toList(), asked.map { it[0] })
        assertTrue(s.stale(0.0, 0.0))             // new streets: a new tile
        assertFalse(s.hungry(1200.0, 200_000))         // the whole way is known
        assertEquals(60, s.limit(0.0, 100.0, 0.0))
    }

    @Test fun aLongWayIsAskedForInParts() {
        val long = Way(doubleArrayOf(la(0.0), la(30_000.0)), doubleArrayOf(lo(0.0), lo(0.0)), listOf(Way.Step(30_000.0, "finish", "x")), 30_000.0, 1800.0)
        val asked = ArrayList<String>()
        val s = Streets(long, flat, false) { _, q -> asked += q; answer() }
        var t = 0L
        var at = 0.0
        while (at < 30_000) { if (s.hungry(at, t)) s.fetch(at, t); at += 20; t += 1000 }
        assertTrue("${asked.size}", asked.size in 7..12)
    }

    @Test fun tooFastIsSaidOnce() {
        val p = Pace()
        var said = 0
        for (t in 0L..20_000L step 1000) p.at(62, 60, t).let { assertFalse(it.over); assertNull(it.say) }     // a needle's width over
        for (t in 21_000L..60_000L step 1000) p.at(74, 60, t).let { assertTrue(it.over); if (it.say != null) { said++; assertTrue(it.say, "60" in it.say!!); assertTrue(t >= 23_000) } }
        assertEquals(1, said)
        assertTrue(p.at(62, 60, 61_000).over)            // no flicker on the edge
        assertFalse(p.at(59, 60, 62_000).over)
        p.at(80, 60, 63_000); assertNull(p.at(80, 60, 67_000).say)                 // again so soon: red, but silent
        p.at(50, 60, 68_000); p.at(80, 60, 100_000); assertNotNull(p.at(80, 60, 104_000).say)
        assertFalse(p.at(200, 0, 200_000).over)          // no sign known
        assertFalse(p.at(-1, 60, 201_000).over)
    }

    @Test fun theMarkerStaysOnTheWay() {
        val t = Trip(way, false)
        val s = t.at(la(300.0), lo(12.0), 8.0, 0)        // 12 m beside the road: the satellites, not the owner
        val (x, y) = flat.of(s.lat, s.lon)
        assertEquals(0.0, x, 1.0); assertEquals(300.0, y, 2.0); assertEquals(0.0, s.dir!!, 1.0); assertEquals(300.0, s.at, 2.0)
        val u = t.at(la(803.0), lo(-200.0), 8.0, 0)
        assertEquals(270.0, u.dir!!, 1.0)
        val off = t.at(la(700.0), lo(-200.0), 8.0, 0)    // really off it
        assertEquals(-200.0, flat.of(off.lat, off.lon).first, 1.0); assertNull(off.dir)
    }
}
