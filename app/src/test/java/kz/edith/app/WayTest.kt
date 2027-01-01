package kz.edith.app

import kz.edith.app.phone.*
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

/** From a map service's answer to what Edith shows, fix by fix. The answers have the form the services document. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class WayTest {
    private fun encode(p: List<Pair<Double, Double>>): String {
        val s = StringBuilder()
        var a = 0; var o = 0
        fun put(d: Int) { var v = if (d < 0) (d shl 1).inv() else d shl 1; while (v >= 32) { s.append(((v and 31 or 32) + 63).toChar()); v = v shr 5 }; s.append((v + 63).toChar()) }
        for ((la, lo) in p) { val x = Math.round(la * 1e5).toInt(); val y = Math.round(lo * 1e5).toInt(); put(x - a); put(y - o); a = x; o = y }
        return s.toString()
    }
    private fun step(type: String, side: String?, name: String, metres: Double, more: JSONObject.() -> Unit = {}) =
        JSONObject().put("name", name).put("distance", metres).put("maneuver", JSONObject().put("type", type).apply { if (side != null) put("modifier", side) }.apply(more))

    // Almaty: 800 m to the north, then 500 m to the west
    private val a = 43.2400 to 76.9400
    private val b = 43.24719 to 76.9400
    private val c = 43.24719 to 76.93383
    private fun answer(vararg s: JSONObject) = JSONObject().put("code", "Ok").put("routes", JSONArray().put(JSONObject().put("distance", 1300.0).put("duration", 260.0)
        .put("geometry", encode(listOf(a, 43.2436 to 76.9400, b, c))).put("legs", JSONArray().put(JSONObject().put("steps", JSONArray(s.toList())))))).toString()
    private val way = Way.parse(answer(step("depart", null, "Абай даңғылы", 800.0), step("turn", "left", "Сәтбаев көшесі", 500.0), step("arrive", "right", "", 0.0)), "Арбат")!!

    @Test fun readsTheKnownPolyline() {
        // the example of Google's own description of the format
        val (la, lo) = Way.points("_p~iF~ps|U_ulLnnqC_mqNvxq`@")
        assertArrayEquals(doubleArrayOf(38.5, 40.7, 43.252), la, 1e-9); assertArrayEquals(doubleArrayOf(-120.2, -120.95, -126.453), lo, 1e-9)
    }

    @Test fun theWayHasItsTurns() {
        assertEquals(listOf("left" to 800.0, "finish" to 1300.0), way.steps.map { it.action to it.at })
        assertEquals("Арбат", way.steps.last().street)
        assertNull(Way.parse("{\"code\":\"NoRoute\"}", "x"))
        // a roundabout: third exit, out to the left of where one came from; the road is named after it
        val r = Way.parse(answer(step("depart", null, "А", 400.0), step("roundabout", "right", "", 60.0) { put("exit", 3); put("bearing_before", 0) },
            step("exit roundabout", "right", "Достық", 300.0) { put("bearing_after", 270) }, step("new name", "straight", "Б", 40.0), step("fork", "slight left", "В", 500.0), step("arrive", null, "", 0.0)), "Х")!!
        assertEquals(listOf("roundabout_left", "keep_left", "finish"), r.steps.map { it.action })
        assertEquals("3-шығу, Достық", r.steps[0].street)
    }

    /** What the service really answers to "Абай" in Oral: two villages first, then the avenue in town. */
    @Test fun inOralAbaiIsTheAvenueNotTheVillage() {
        fun f(name: String, city: String, lon: Double, lat: Double) = JSONObject().put("properties", JSONObject().put("name", name).put("city", city).put("state", "Батыс Қазақстан облысы"))
            .put("geometry", JSONObject().put("coordinates", JSONArray(listOf(lon, lat))))
        val raw = JSONObject().put("features", JSONArray(listOf(f("Абай", "Ақжайық ауылдық округі", 51.2416888, 50.8549393), f("Абай", "", 51.0271275, 51.3232974),
            f("Абай даңғылы", "Орал", 51.3701201, 51.2155293), f("Абай даңғылы", "Орал", 51.4075049, 51.2243515)))).toString()
        for (said in listOf("Абай", "Абай даңғылы", "Абай көшесі")) assertEquals(said, 51.3701201, Places.best(said, Places.read(raw), 51.204, 51.365)!!.lon, 1e-6)
    }

    @Test fun theShapeFitsTheScreen() {
        val s = way.shape().map { it.toInt() and 0xFF }.chunked(2)
        assertEquals(listOf(listOf(159, 255), listOf(159, 0), listOf(0, 0)), s.map { (x, y) -> listOf(if (x in 156..162) 159 else x, y) })   // north is up, 5 : 8
        val n = 4000
        val la = DoubleArray(n) { 43.0 + it * 1e-4 }; val lo = DoubleArray(n) { 76.0 + Math.sin(it / 20.0) * .01 }
        val big = Way(la, lo, listOf(Way.Step(1.0, "finish", "x")), 50000.0, 3000.0).shape()
        assertTrue(big.size in 40..Way.MAX * 2)
        assertEquals(255, big[1].toInt() and 0xFF)
        // a way of one spot must not divide by nothing
        assertTrue(Way(doubleArrayOf(43.0, 43.0), doubleArrayOf(76.0, 76.0), listOf(Way.Step(0.0, "finish", "x")), 0.0, 0.0).let { Trip(it, true).at(43.0, 76.0, 5.0, 0).there && it.shape().size == 4 })
    }

    @Test fun followsTheOwner() {
        val t = Trip(way, false)
        val s0 = t.at(a.first, a.second, 8.0, 0)
        assertEquals("800 м", s0.turn.distance); assertEquals("left", s0.turn.action); assertEquals("Сәтбаев көшесі", s0.turn.street); assertEquals(0, s0.along); assertNull(s0.say)
        val near = t.at(43.2458, 76.94002, 8.0, 0)   // 154 m before the turn
        assertEquals("150 м", near.turn.distance); assertEquals("150 метрден кейін солға бұрыл: Сәтбаев көшесі.", near.say)
        assertNull("said only once", t.at(43.2460, 76.94, 8.0, 0).say)
        val after = t.at(43.24719, 76.9385, 8.0, 0)
        assertEquals("finish", after.turn.action); assertEquals("Арбат", after.turn.street); assertTrue(after.along in 680..720)
        val end = t.at(43.24719, 76.9340, 8.0, 0)
        assertEquals("Жеттік: Арбат.", end.say); assertTrue(end.there); assertTrue(end.along > 980)
    }

    @Test fun aWrongTurnIsNoticedButABadFixIsNot() {
        val t = Trip(way, false)
        t.at(a.first, a.second, 8.0, 0)
        assertFalse(t.at(43.2420, 76.9410, 90.0, 0).lost)   // 81 m off, but the phone itself is not sure
        repeat(3) { assertFalse(t.at(43.2430, 76.9420, 8.0, 0).lost) }
        assertTrue(t.at(43.2430, 76.9425, 8.0, 0).lost)
        assertFalse(t.at(43.2430, 76.9400, 8.0, 0).lost)
    }

    /** There and back on the same road: the owner is not taken for being at the end already. */
    @Test fun aWayThatComesBackIsFollowedInOrder() {
        val w = Way(doubleArrayOf(43.0, 43.02, 43.0), doubleArrayOf(76.0, 76.0, 76.0), listOf(Way.Step(2224.0, "uturn_left", ""), Way.Step(4448.0, "finish", "x")), 4448.0, 400.0)
        val t = Trip(w, false)
        assertEquals("uturn_left", t.at(43.001, 76.0, 5.0, 0).turn.action)
        assertEquals("uturn_left", t.at(43.005, 76.0, 5.0, 0).turn.action)
        for (i in 6..20) t.at(43.0 + i * .001, 76.0, 5.0, 0)
        for (i in 19 downTo 15) t.at(43.0 + i * .001, 76.0, 5.0, 0)
        assertEquals("finish", t.at(43.014, 76.0, 5.0, 0).turn.action)
    }

    @Test fun numbersAreSteadyAndShort() {
        assertEquals(listOf("0 м", "40 м", "350 м", "1 км", "4,6 км", "120 км"), listOf(3.0, 42.0, 361.0, 990.0, 4630.0, 120400.0).map(Trip::distance))
        assertEquals(listOf("1 мин", "13 мин", "1 сағ", "2 сағ 5 мин"), listOf(10.0, 780.0, 3600.0, 7500.0).map(Trip::time))
    }

    // --- places ---

    private fun photon(vararg p: Triple<String, Double, Double>, city: String = "Алматы") = JSONObject().put("features", JSONArray(p.map { (n, la, lo) ->
        JSONObject().put("geometry", JSONObject().put("coordinates", JSONArray(listOf(lo, la)))).put("properties", JSONObject().put("name", n).put("city", city)) })).toString()

    @Test fun findsThePlaceThatWasMeant() {
        val asked = ArrayList<String>()
        fun find(what: String, raw: String) = Places { u, _ -> asked += u; raw }.find(what, 43.2400, 76.9400)
        // the near one of the same name; written in other letters
        assertEquals(43.26, find("Арбат", photon(Triple("Арбат", 55.75, 37.59), Triple("Арбат", 43.26, 76.94)))!!.lat, 0.0)
        assertEquals("MEGA Alma-Ata", find("Мега", photon(Triple("Магнум", 43.24, 76.94), Triple("MEGA Alma-Ata", 43.20, 76.89)))!!.name)
        assertEquals("Абай даңғылы", find("Абай даңғылы", photon(Triple("Абая", 43.0, 76.0), Triple("Абай даңғылы", 43.24, 76.92)))!!.name)
        assertEquals("another city was named", 51.1, find("Арбат, Астана", JSONObject(photon(Triple("Арбат", 43.26, 76.94))).apply { getJSONArray("features").put(JSONObject(photon(Triple("Арбат", 51.1, 71.4), city = "Астана")).getJSONArray("features").get(0)) }.toString())!!.lat, 0.0)
        assertNull(find("Хогвартс", photon(Triple("Арбат", 43.26, 76.94)))); assertNull(find("Арбат", photon()))
        assertTrue(asked.all { "lat=43.2400&lon=76.9400" in it && it.startsWith("https://photon.komoot.io/api/?") })
    }

    /** What the service really answered for "Арбат" in Almaty: the street, a shop of the same name a little nearer, and far ones. */
    @Test fun theStreetComesBeforeTheShop() {
        var n = 0
        val p = Places { _, _ -> if (n++ == 0) throw java.net.SocketException("Connection reset") else photon(Triple("Арбат", 43.2616915, 76.9416447), Triple("Арбат", 43.2600, 76.9410), Triple("Арбат", 55.751199, 37.5898715)) }
        assertEquals(43.2616915, p.find("Арбат", 43.2389, 76.8897)!!.lat, 0.0); assertEquals("a second try", 2, n)
    }

    @Test fun thePhonesOwnSearchStandsIn() {
        val own = listOf(Place("Абай даңғылы 150", 43.24, 76.88) to Same.words("Абай даңғылы 150 Алматы"))
        assertEquals("Абай даңғылы 150", Places({ _, _, _ -> own }) { _, _ -> throw java.io.IOException() }.find("Абай даңғылы 150", 43.24, 76.94)!!.name)
        assertEquals("the exact address first", "Абай даңғылы 150", Places({ _, _, _ -> own }) { _, _ -> photon(Triple("Абай даңғылы", 43.24, 76.94)) }.find("Абай даңғылы 150", 43.24, 76.94)!!.name)
        try { Places { _, _ -> throw java.io.IOException() }.find("Арбат", 43.24, 76.94); fail() } catch (_: java.io.IOException) {}
    }

    @Test fun anyNearPharmacyWillDo() {
        assertEquals("amenity:pharmacy", Places.kind("жақын дәріхана")); assertEquals("amenity:pharmacy", Places.kind("Дәріхана")); assertEquals("amenity:pharmacy", Places.kind("ең жақын аптека"))
        assertEquals("shop:supermarket", Places.kind("жақын супермаркетке")); assertNull(Places.kind("Банк ЦентрКредит")); assertNull(Places.kind("Арбат")); assertNull(Places.kind("Паркент"))
        val p = Places { u, _ -> assertTrue(u, "/reverse?" in u && "osm_tag=amenity%3Apharmacy" in u); photon(Triple("Алыс", 43.30, 76.94), Triple("Жақын", 43.241, 76.94)) }
        assertEquals("Жақын", p.find("жақын дәріхана", 43.24, 76.94)!!.name)
    }

    @Test fun asksForTheWay() {
        val p = Places { u, _ ->
            assertEquals("https://routing.openstreetmap.de/routed-foot/route/v1/driving/76.94000,43.24000;76.93383,43.24719?overview=full&geometries=polyline&steps=true", u)
            answer(step("depart", null, "А", 1300.0), step("arrive", null, "", 0.0))
        }
        assertEquals("finish", p.way(43.24, 76.94, Place("Арбат", 43.24719, 76.93383), true)!!.steps.single().action)
    }

    // --- songs ---

    @Test fun onlyTheRightSongPlays() {
        val all = listOf(Song("Jingle Bell Rock", "Bobby", "1"), Song("Jingle Bells (live)", "Choir", "2"), Song("Jingle Bells", "Choir", "3"), Song("Самал тау", "Димаш Құдайберген", "4"))
        assertEquals("3", Songs.best(all, "Jingle Bells")!!.uri); assertEquals("4", Songs.best(all, "Димаш")!!.uri); assertEquals("4", Songs.best(all, "Кудайберген Самал тау")!!.uri)
        assertNull(Songs.best(all, "Shape of You")); assertNull(Songs.best(all, ""))
    }

    @Test fun findsAFreeRecording() {
        val asked = ArrayList<String>()
        val s = Songs.free("Jingle Bells") { u, _ ->
            asked += u
            if ("advancedsearch" in u) "{\"response\":{\"docs\":[{\"identifier\":\"other\",\"title\":\"Bells\"},{\"identifier\":\"jb_1\",\"title\":\"Jingle Bells\",\"creator\":[\"Kevin\"]}]}}"
            else "{\"result\":[{\"name\":\"a.jpg\",\"format\":\"JPEG\"},{\"name\":\"cd 1/Jingle Bells.mp3\",\"format\":\"VBR MP3\",\"title\":\"Jingle Bells\",\"length\":\"02:15\"},{\"name\":\"x.mp3\",\"format\":\"VBR MP3\",\"title\":\"Silent Night\",\"length\":\"200\"}]}"
        }!!
        assertEquals(Song("Jingle Bells", "Kevin", "https://archive.org/download/jb_1/cd%201/Jingle%20Bells.mp3", 135), s)
        assertEquals("https://archive.org/metadata/jb_1/files", asked[1])
        assertTrue("only from where it is surely free", "netlabels" in asked[0] && "publicdomain" in asked[0]); assertFalse(' ' in asked[0] || '[' in asked[0])
        assertNull(Songs.free("Shape of You") { _, _ -> throw java.io.IOException() }); assertNull(Songs.free("Shape of You") { _, _ -> "<html>" }); assertNull(Songs.free("ән") { _, _ -> fail(); "" })
    }

    @Test fun anInventedVideoIsNotOpened() {
        val real = "dQw4w9WgXcQ"
        val http = { u: String, _: Int -> if (real in u) "{\"title\":\"Rick Astley - Never Gonna Give You Up\",\"author_name\":\"Rick Astley\"}" else throw HttpError(404, "") }
        assertEquals(real, Songs.video("aaaaaaaaaaa $real", "Never Gonna Give You Up", http))
        assertNull(Songs.video("aaaaaaaaaaa none", "Never Gonna Give You Up", http)); assertNull("another song", Songs.video(real, "Jingle Bells", http))
    }

    /** What the firmware is told, for tests/app_lines.c. */
    @Test fun theShapeGoesOutInOneLine() {
        val l = kz.edith.app.link.ToEdith.path("Арбат", "1,3 км", "4 мин", java.util.Base64.getEncoder().encodeToString(way.shape()))
        assertTrue(l.contains("\"t\":\"path\""))
    }
}
