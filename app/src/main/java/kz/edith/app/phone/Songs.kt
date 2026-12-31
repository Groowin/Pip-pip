// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.Manifest
import android.content.ContentUris
import android.content.Context
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import kz.edith.app.Http
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.URLEncoder

/** A song this app can play itself: a file on the phone or a free recording on the web. */
data class Song(val title: String, val artist: String, val uri: String, val seconds: Int = 0)

object Songs {
    val PERMISSION = if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO else Manifest.permission.READ_EXTERNAL_STORAGE

    /** The owner's own files. what = "": any of them. */
    fun own(c: Context, what: String): Song? {
        if (!c.has(PERMISSION)) return null
        val all = ArrayList<Song>()
        runCatching {
            c.contentResolver.query(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI,
                arrayOf(MediaStore.Audio.Media._ID, MediaStore.Audio.Media.TITLE, MediaStore.Audio.Media.ARTIST, MediaStore.Audio.Media.DURATION),
                "${MediaStore.Audio.Media.IS_MUSIC} != 0 AND ${MediaStore.Audio.Media.DURATION} > 40000", null, null)?.use { q ->
                while (q.moveToNext()) all += Song(q.getString(1).orEmpty(), q.getString(2).orEmpty().takeIf { it != MediaStore.UNKNOWN_STRING }.orEmpty(),
                    ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, q.getLong(0)).toString(), q.getInt(3) / 1000)
            }
        }
        return if (what.isBlank()) all.randomOrNull() else best(all, what)
    }

    /** Every word that was asked for must be there: a wrong song is worse than none. The shortest name is the plainest. */
    fun best(all: List<Song>, what: String): Song? {
        val w = Same.words(what).filter { it !in FILL }
        return all.filter { Same.share(w, Same.words("${it.title} ${it.artist}")) == 1.0 }.minByOrNull { it.title.length }
    }

    /** Anybody can put a hit into the Internet Archive and call it free. So only where somebody looks after that: labels
     *  that give their music away, Musopen, Edison's old records, and the bands of the US state, whose work is free by law. */
    private const val FREE = "(collection:(netlabels OR musopen) OR (licenseurl:*publicdomain* AND (collection:78rpm OR " +
        "creator:(\"whitehouse.gov\" OR \"Coast Guard\" OR \"Marine Band\" OR \"Air Force\" OR \"Navy Band\" OR \"Army Band\"))))"

    /** Free recordings in the Internet Archive. Blocking; null when there is none or no internet. */
    fun free(what: String, http: (url: String, timeoutMs: Int) -> String = { u, ms -> Http.text(u, mapOf("User-Agent" to "EdithRobot/1.4 (Android)"), timeoutMs = ms) }): Song? = try {
        val w = what.split(Regex("[^\\p{L}\\p{Nd}]+")).filter { it.isNotEmpty() && Same.fold(it) !in FILL }
        if (w.isEmpty()) null else {
            val q = w.joinToString(" AND ") { "(title:\"$it\" OR creator:\"$it\")" } + " AND mediatype:audio AND $FREE"
            val found = http("https://archive.org/advancedsearch.php?output=json&rows=30&sort[]=downloads+desc&fl[]=identifier&fl[]=title&fl[]=creator&q=".replace("[", "%5B").replace("]", "%5D") + URLEncoder.encode(q, "UTF-8"), 7000)
            items(found, w).take(4).firstNotNullOfOrNull { (id, artist) ->
                file(http("https://archive.org/metadata/$id/files", 6000), id, artist, w)
            }
        }
    } catch (_: IOException) { null } catch (_: JSONException) { null }

    /** The items whose name holds every word: identifier and artist. */
    fun items(raw: String, wanted: List<String>): List<Pair<String, String>> {
        val a = JSONObject(raw).getJSONObject("response").getJSONArray("docs")
        val w = wanted.flatMap(Same::words)
        return (0 until a.length()).map(a::getJSONObject).map { Triple(it.getString("identifier"), it.optString("title"), text(it.opt("creator"))) }
            .filter { Same.share(w, Same.words("${it.second} ${it.third}")) == 1.0 }.sortedBy { it.second.length / 12 }.map { it.first to it.third }
    }

    private fun text(v: Any?): String = when (v) { null, JSONObject.NULL -> ""; is JSONArray -> if (v.length() > 0) v.optString(0) else ""; else -> v.toString() }

    /** Of an item's files the one that is this song, as a small MP3. */
    fun file(raw: String, id: String, artist: String, wanted: List<String>): Song? {
        val a = JSONObject(raw).optJSONArray("result") ?: return null
        val w = wanted.flatMap(Same::words)
        val songs = (0 until a.length()).map(a::getJSONObject).filter { it.optString("format").contains("MP3", true) }.map { f ->
            val name = f.getString("name")
            Song(f.optString("title").ifEmpty { name.substringAfterLast('/').substringBeforeLast('.') }.replace('_', ' '), artist,
                "https://archive.org/download/$id/" + name.split('/').joinToString("/") { Uri.encode(it) }, seconds(f.optString("length")))
        }.filter { it.seconds == 0 || it.seconds in 30..900 }
        // an album: only the song itself; a single recording: that one
        return songs.filter { Same.share(w, Same.words("${it.title} $artist")) == 1.0 }.minByOrNull { it.title.length }
            ?: songs.singleOrNull()
    }

    /** "183.4" or "3:03". */
    private fun seconds(s: String): Int = s.split(':').fold(0.0) { n, p -> n * 60 + (p.toDoubleOrNull() ?: 0.0) }.toInt()

    private val FILL = Same.words("ән әні әнін музыка музыкасы песня песню song the a by қос ойнат және").toSet()

    // --- YouTube: a page with the very video begins to play by itself, a page of search results does not ---

    fun askForVideos(what: String) = "Find the YouTube video of the song \"$what\" (the official video or audio). " +
        "Reply with nothing but up to three YouTube video ids (the 11 characters after watch?v=), separated by spaces. Only ids you really found on the web; if there are none, reply: none"

    /** The first of the ids that exists and is that song; asked from YouTube itself, so that nothing is made up. */
    fun video(said: String, what: String, http: (url: String, timeoutMs: Int) -> String = { u, ms -> Http.text(u, timeoutMs = ms) }): String? {
        val w = Same.words(what).filter { it !in FILL }
        return Regex("(?<![\\w-])[\\w-]{11}(?![\\w-])").findAll(said).map { it.value }.distinct().take(4).firstOrNull { id ->
            try {
                val o = JSONObject(http("https://www.youtube.com/oembed?format=json&url=" + URLEncoder.encode("https://www.youtube.com/watch?v=$id", "UTF-8"), 4000))
                Same.share(w, Same.words(o.optString("title") + " " + o.optString("author_name"))) >= .5
            } catch (_: IOException) { false } catch (_: JSONException) { false }
        }
    }
}
