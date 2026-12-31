// SPDX-License-Identifier: MIT
package kz.edith.app.phone

/** The next turn, read from the notification a map shows while it leads the way. */
data class Turn(val distance: String, val street: String, val eta: String, val action: String = "continue")

object Nav {
    const val ICON = 44
    private val MAPS = setOf(
        "com.google.android.apps.maps", "net.osmand", "net.osmand.plus", "ru.yandex.yandexnavi", "ru.yandex.yandexmaps",
        "ru.dublgis.dgismobile", "com.waze",
    )

    fun isMap(pkg: String) = pkg in MAPS

    private const val UNITS = "м|m|км|km|mi|ft|yd|миль|фут|ш\\."
    private val DISTANCE = Regex("(\\d+(?:[.,\\u00A0 ]\\d+)*)\\s*($UNITS)(?![\\p{L}\\d])", RegexOption.IGNORE_CASE)
    private val CLOCK = Regex("(\\d{1,2}[:.]\\d{2})(\\s?[AaPp]\\.?[Mm]\\.?)?")

    /** Google Maps: title "150 m", text the street or instruction, subText "13 min · 4.6 km · 11:55". */
    fun parse(title: String, text: String, sub: String): Turn? {
        val t = title.trim()
        val inTitle = DISTANCE.find(t)
        // "150 m - Абай даңғылы": older maps put both in the title
        val rest = inTitle?.let { t.removeRange(it.range).trim(' ', '-', '–', '—', '·', ',', ':') } ?: t
        val inText = if (inTitle == null) DISTANCE.find(text) else null
        val distance = (inTitle ?: inText)?.let { it.groupValues[1].replace('\u00A0', ' ') + " " + it.groupValues[2] } ?: ""
        val street = listOf(rest, text.trim()).firstOrNull { it.isNotEmpty() && !it.equals(distance, true) } ?: ""
        val eta = CLOCK.findAll(sub).lastOrNull()?.value?.trim() ?: CLOCK.findAll(text).lastOrNull()?.value?.trim() ?: ""
        if (distance.isEmpty() && eta.isEmpty()) return null   // "searching for GPS", an offer to rate the app
        return Turn(distance, street, eta)
    }

    /** Packs the arrow (cover 0..255 for each pixel) for Edith: 2 bits a pixel, the first in the high bits. */
    fun pack(alpha: IntArray): ByteArray {
        require(alpha.size == ICON * ICON)
        val out = ByteArray(alpha.size / 4)
        for (i in alpha.indices) {
            val v = (alpha[i].coerceIn(0, 255) * 3 + 127) / 255
            out[i / 4] = (out[i / 4].toInt() or (v shl (6 - 2 * (i % 4)))).toByte()
        }
        return out
    }
}
