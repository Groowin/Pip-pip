// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import kz.edith.app.Edith
import kz.edith.app.Http
import kz.edith.app.link.ToEdith
import org.json.JSONObject
import java.net.URLEncoder
import kotlin.math.roundToInt

/** The weather of the city the owner typed in, from open-meteo.com (free, no key; it learns only the place). */
object Weather {
    fun send(e: Edith) { runCatching { fetch(e, 15000)?.let { (name, json) -> line(name, json) } }.getOrNull()?.let(e::send) }

    /** The weather in a sentence, when the owner asks; null without a city or an answer. */
    fun spoken(e: Edith): String? = if (e.store.city.isBlank()) null
        else runCatching { fetch(e, 5000)?.let { (name, json) -> sentence(name, json) } }.getOrNull() ?: "Ауа райын біле алмадым. Кейінірек сұра."

    private fun fetch(e: Edith, timeoutMs: Int): Pair<String, String>? {
        val city = e.store.city.trim()
        if (city.isEmpty()) return null
        val place = e.store.place ?: find(city)?.also { e.store.place = it } ?: return null
        val (lat, lon, name) = place.split(',', limit = 3)
        return name to Http.text("https://api.open-meteo.com/v1/forecast?latitude=$lat&longitude=$lon&timezone=auto&forecast_days=1" +
            "&current=temperature_2m,relative_humidity_2m,weather_code&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max", timeoutMs = timeoutMs)
    }

    fun sentence(name: String, json: String): String {
        val o = JSONObject(json)
        val cur = o.getJSONObject("current")
        fun t(v: Double) = v.roundToInt().let { if (it > 0) "+$it°" else "$it°" }
        fun d(k: String) = t(o.getJSONObject("daily").getJSONArray(k).optDouble(0, 0.0))
        return "$name: ${t(cur.getDouble("temperature_2m"))}, ${sky(cur.optInt("weather_code")).lowercase()}. Күндіз ${d("temperature_2m_max")}, түнде ${d("temperature_2m_min")}."
    }

    /** "lat,lon,name", or null when there is no such place. */
    fun find(city: String): String? {
        val q = URLEncoder.encode(city, "UTF-8")
        // the service knows Kazakhstan's towns by their Russian names
        val r = JSONObject(Http.text("https://geocoding-api.open-meteo.com/v1/search?count=1&language=ru&name=$q")).optJSONArray("results")?.optJSONObject(0) ?: return null
        return "${r.getDouble("latitude")},${r.getDouble("longitude")},$city"
    }

    fun line(name: String, json: String): String {
        val o = JSONObject(json)
        val cur = o.getJSONObject("current")
        val day = o.getJSONObject("daily")
        fun d(k: String) = day.getJSONArray(k).optDouble(0, 0.0).roundToInt()
        val code = cur.optInt("weather_code")
        return ToEdith.weather(name, sky(code), cur.getDouble("temperature_2m").roundToInt(), d("temperature_2m_max"), d("temperature_2m_min"),
            cur.optInt("relative_humidity_2m"), d("precipitation_probability_max"), code)
    }

    fun sky(wmo: Int) = when (wmo) {
        0 -> "Ашық"
        1, 2 -> "Аздап бұлтты"
        3 -> "Бұлтты"
        45, 48 -> "Тұман"
        in 51..57 -> "Сіркіреме"
        in 61..67, in 80..82 -> "Жаңбыр"
        in 71..77, 85, 86 -> "Қар"
        in 95..99 -> "Найзағай"
        else -> "Белгісіз"
    }
}
