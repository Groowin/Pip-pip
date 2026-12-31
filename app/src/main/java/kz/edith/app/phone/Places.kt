// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import kz.edith.app.Http
import kz.edith.app.HttpError
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.URLEncoder
import java.util.Locale

/** Names written in different ways compare equal: "Мега" and "MEGA", "Қайрат" and "Кайрат". */
object Same {
    private val LETTERS = mapOf('а' to "a", 'ә' to "a", 'б' to "b", 'в' to "v", 'г' to "g", 'ғ' to "g", 'д' to "d", 'е' to "e", 'ё' to "e", 'ж' to "j", 'з' to "z", 'и' to "i", 'й' to "i",
        'і' to "i", 'к' to "k", 'қ' to "k", 'л' to "l", 'м' to "m", 'н' to "n", 'ң' to "n", 'о' to "o", 'ө' to "o", 'п' to "p", 'р' to "r", 'с' to "s", 'т' to "t", 'у' to "u", 'ұ' to "u",
        'ү' to "u", 'ф' to "f", 'х' to "h", 'һ' to "h", 'ц' to "c", 'ч' to "ch", 'ш' to "sh", 'щ' to "sh", 'ы' to "i", 'э' to "e", 'ю' to "iu", 'я' to "ia", 'ъ' to "", 'ь' to "", 'y' to "i", 'q' to "k")

    fun fold(s: String) = java.text.Normalizer.normalize(s.lowercase(), java.text.Normalizer.Form.NFC).map { LETTERS[it] ?: it.toString() }.joinToString("")
        .let { java.text.Normalizer.normalize(it, java.text.Normalizer.Form.NFD).replace(Regex("\\p{M}"), "") }

    fun words(s: String) = fold(s).split(Regex("[^\\p{L}\\p{Nd}]+")).filter { it.isNotEmpty() }

    /** How much of what is wanted (0..1) stands in what is there. Endings may differ. */
    fun share(wanted: List<String>, there: List<String>): Double =
        if (wanted.isEmpty()) 0.0 else wanted.count { w -> there.any { t -> t == w || (w.length >= 4 && t.length >= 4 && (t.startsWith(w) || w.startsWith(t))) } }.toDouble() / wanted.size
}

/** Finds places and ways with free services on OpenStreetMap's data, without a key. Blocking. */
class Places(
    /** The phone's own search for addresses: it knows house numbers, and stands in when the map service is silent. */
    private val phone: (what: String, lat: Double, lon: Double) -> List<Pair<Place, List<String>>> = { _, _, _ -> emptyList() },
    private val http: (url: String, timeoutMs: Int) -> String = { u, ms -> Http.text(u, mapOf("User-Agent" to "EdithRobot/1.4 (Android)"), timeoutMs = ms) },
) {
    /** The place the owner most likely means: its name fits, and of those the near one. */
    fun find(what: String, lat: Double, lon: Double): Place? {
        val at = String.format(Locale.ROOT, "lat=%.4f&lon=%.4f", lat, lon)   // ten metres are near enough
        val kind = kind(what)
        if (kind != null) {
            val all = read(get("https://photon.komoot.io/reverse?$at&radius=15&limit=10&osm_tag=" + URLEncoder.encode(kind, "UTF-8")))
            return all.map { it.first }.minByOrNull { Way.metresBetween(lat, lon, it.lat, it.lon) }?.let { if (it.name.isBlank()) it.copy(name = what) else it }
        }
        var silent: IOException? = null
        val map = try { read(get("https://photon.komoot.io/api/?limit=15&$at&q=" + URLEncoder.encode(what, "UTF-8"))) } catch (e: IOException) { silent = e; emptyList() }
        val own = phone(what, lat, lon)
        if (own.isEmpty() && silent != null) throw silent
        return best(what, map + own, lat, lon)
    }

    /** The way there, or null when the service knows none. */
    fun way(fromLat: Double, fromLon: Double, to: Place, walk: Boolean): Way? {
        val how = if (walk) "foot" else "car"
        val raw = get(String.format(Locale.ROOT, "https://routing.openstreetmap.de/routed-%s/route/v1/driving/%.5f,%.5f;%.5f,%.5f?overview=full&geometries=polyline&steps=true", how, fromLon, fromLat, to.lon, to.lat), 12000)
        return Way.parse(raw, to.name)
    }

    /** Free services drop a connection now and then; a second try mostly gets through. */
    private fun get(url: String, ms: Int = 8000): String {
        val from = System.nanoTime()
        return try { http(url, ms) } catch (e: IOException) {
            if (e is HttpError || System.nanoTime() - from > 3_000_000_000) throw e
            Thread.sleep(600)
            http(url, ms)
        }
    }

    companion object {
        /** Each place with all the words it is known by. */
        fun read(raw: String): List<Pair<Place, List<String>>> = try {
            val a = JSONObject(raw).getJSONArray("features")
            (0 until a.length()).mapNotNull { i ->
                val f = a.getJSONObject(i)
                val p = f.getJSONObject("properties")
                val c = f.getJSONObject("geometry").getJSONArray("coordinates")
                val street = listOf(p.optString("street"), p.optString("housenumber")).filter { it.isNotEmpty() }.joinToString(" ")
                val name = p.optString("name").ifEmpty { street }
                Place(name, c.getDouble(1), c.getDouble(0)) to Same.words("$name $street " + listOf("city", "district", "locality", "state", "country").joinToString(" ") { p.optString(it) })
            }
        } catch (e: JSONException) {
            throw IOException(e)
        }

        fun best(what: String, all: List<Pair<Place, List<String>>>, lat: Double, lon: Double): Place? {
            val wanted = Same.words(what).filter { it !in KINDS_OF_ROAD }.ifEmpty { Same.words(what) }
            // the service puts the better known place first: a street before the shop that is named after it
            return all.withIndex().map { (i, x) -> val (p, w) = x; Triple(p, Same.share(wanted, w) - i * .005, Way.metresBetween(lat, lon, p.lat, p.lon) / 1000) }
                .filter { it.second >= .5 && it.first.name.isNotEmpty() }
                .maxByOrNull { (p, fits, km) -> fits + Same.share(wanted, Same.words(p.name)) * .3 - (km / 60).coerceAtMost(.4) }?.first
        }

        private val KINDS_OF_ROAD = Same.words("көшесі көше даңғылы даңғыл улица ул проспект пр город қала қаласы сауда орталығы үйі үй дом").toSet()
        private val NEAR = Same.words("ең жақын жақындағы жақыннан маңдағы маңайдағы ближайший ближайшая ближайшее ближайшую nearest near closest бір").toSet()
        private val ENDINGS = Same.words("ға ге қа ке на не ды ді ты ті ны ні да де та те дан ден тан тен нан нен сы сі сына сіне лар лер дар дер тар тер").toSet()
        private val KINDS = mapOf("amenity:pharmacy" to "дәріхана аптека pharmacy", "shop:supermarket" to "супермаркет supermarket", "shop:convenience" to "дүкен азық магазин shop",
            "amenity:hospital" to "аурухана больница hospital", "amenity:clinic" to "емхана поликлиника клиника", "amenity:fuel" to "жанармай заправка азс бензин", "amenity:atm" to "банкомат atm",
            "amenity:bank" to "банк bank", "amenity:cafe" to "кафе кофе кофейня cafe", "amenity:restaurant" to "мейрамхана ресторан асхана", "amenity:place_of_worship" to "мешіт мечеть",
            "leisure:park" to "саябақ парк park", "highway:bus_stop" to "аялдама остановка", "amenity:parking" to "тұрақ автотұрақ парковка паркинг", "tourism:hotel" to "қонақүй отель hotel гостиница",
            "amenity:toilets" to "дәретхана туалет").flatMap { (tag, w) -> Same.words(w).map { it to tag } }.toMap()

        /** "ең жақын дәріхана": any of its kind will do. */
        fun kind(what: String): String? {
            return Same.words(what).filter { it !in NEAR }.singleOrNull()?.let { r -> KINDS[r] ?: KINDS.entries.firstOrNull { it.key.length >= 4 && r.startsWith(it.key) && r.drop(it.key.length) in ENDINGS }?.value }
        }
    }
}
