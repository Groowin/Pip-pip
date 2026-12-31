// SPDX-License-Identifier: MIT
package kz.edith.app

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import kz.edith.app.phone.Place
import kz.edith.app.phone.Same
import org.json.JSONArray
import org.json.JSONObject
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

data class Turned(val heard: String, val line: String, val at: Long)
data class Reminder(val id: Int, val at: Long, val text: String)

/** Everything the app keeps. It stays on this phone (no backup, see the manifest). */
class Store(ctx: Context) {
    private val p = ctx.getSharedPreferences("edith", Context.MODE_PRIVATE)

    var device: String?
        get() = p.getString("device", null)
        set(v) = p.edit().putString("device", v).apply()
    var city: String
        get() = p.getString("city", "") ?: ""
        set(v) = p.edit().putString("city", v).remove("place").apply()
    /** "lat,lon,name" of the city, once it was found. */
    var place: String?
        get() = p.getString("place", null)
        set(v) = p.edit().putString("place", v).apply()
    /** Places the owner gave a name: "үй", "жұмыс". They never leave the phone but as the end of a way. */
    val places: List<Place>
        get() = JSONObject(p.getString("places", "{}")!!).let { o -> o.keys().asSequence().map { n -> o.getJSONArray(n).let { Place(n, it.getDouble(0), it.getDouble(1)) } }.toList() }
    fun placeOf(name: String): Place? {
        val w = Same.words(name).singleOrNull() ?: return null
        return places.firstOrNull { x -> Same.fold(x.name).let { it == w || (w.startsWith(it) && w.length - it.length <= 3) } }
    }
    fun keepPlace(x: Place) {
        val o = JSONObject(p.getString("places", "{}")!!).put(x.name, JSONArray().put(x.lat).put(x.lon))
        p.edit().putString("places", o.toString()).apply()
    }
    /** The owner's own name, as they typed it. */
    var owner: String
        get() = p.getString("owner", "") ?: ""
        set(v) = p.edit().putString("owner", v.trim().take(30)).apply()
    /** Are answers said aloud? */
    var aloud: Boolean
        get() = p.getBoolean("aloud", true)
        set(v) = p.edit().putBoolean("aloud", v).apply()
    /** How often Edith speaks first: 0 never, 1 now and then, 2 often. */
    var asks: Int
        get() = p.getInt("asks", 1)
        set(v) = p.edit().putInt("asks", v).apply()
    var askedAt: Long
        get() = p.getLong("asked_at", 0)
        set(v) = p.edit().putLong("asked_at", v).apply()
    /** The calendar event a way was prepared for. */
    var tripFor: Long
        get() = p.getLong("trip_for", 0)
        set(v) = p.edit().putLong("trip_for", v).apply()
    /** The voice was being loaded and never finished: the library crashed on this phone. */
    var voiceTrying: Int
        get() = p.getInt("voice_trying", 0)
        @android.annotation.SuppressLint("ApplySharedPref")
        set(v) { p.edit().putInt("voice_trying", v).commit() }   // must be on disk before the attempt
    var notifications: Boolean
        get() = p.getBoolean("notifications", true)
        set(v) = p.edit().putBoolean("notifications", v).apply()
    /** With a key: does the AI answer? Off: the phone's own speech recognition and rules, as without a key. */
    var useAi: Boolean
        get() = p.getBoolean("use_ai", true)
        set(v) = p.edit().putBoolean("use_ai", v).apply()
    val aiOn: Boolean get() = useAi && hasKey
    var updateSeen: Int
        get() = p.getInt("update_seen", 0)
        set(v) = p.edit().putInt("update_seen", v).apply()

    /** Apps that sent a notification: package to "is it passed on". */
    fun apps(): Map<String, Boolean> {
        val o = JSONObject(p.getString("apps", "{}")!!)
        return o.keys().asSequence().associateWith { o.getBoolean(it) }
    }

    fun setApp(pkg: String, on: Boolean) {
        val o = JSONObject(p.getString("apps", "{}")!!).put(pkg, on)
        p.edit().putString("apps", o.toString()).apply()
    }

    // --- Edith's memory ---

    val facts: List<String> get() = JSONArray(p.getString("facts", "[]")!!).let { a -> List(a.length()) { a.getString(it) } }

    fun remember(fact: String) {
        if (fact.isBlank() || fact in facts) return
        p.edit().putString("facts", JSONArray((facts + fact).takeLast(24)).toString()).apply()
    }

    fun forgetAll() = p.edit().remove("facts").remove("talk").remove("places").apply()

    val talk: List<Turned>
        get() = JSONArray(p.getString("talk", "[]")!!).let { a ->
            List(a.length()) { a.getJSONObject(it).run { Turned(getString("heard"), getString("line"), getLong("at")) } }
        }

    fun addTalk(t: Turned) {
        val a = JSONArray()
        for (x in (talk + t).takeLast(50)) a.put(JSONObject().put("heard", x.heard).put("line", x.line).put("at", x.at))
        p.edit().putString("talk", a.toString()).apply()
    }

    // --- reminders ---

    var reminders: List<Reminder>
        get() = JSONArray(p.getString("reminders", "[]")!!).let { a ->
            List(a.length()) { a.getJSONObject(it).run { Reminder(getInt("id"), getLong("at"), getString("text")) } }
        }
        set(v) {
            val a = JSONArray()
            for (x in v) a.put(JSONObject().put("id", x.id).put("at", x.at).put("text", x.text))
            p.edit().putString("reminders", a.toString()).apply()
        }

    // --- the AI key: encrypted with a key that never leaves the phone's key store ---

    /** Google's key, and beside it one of another service (Groq, xAI). */
    val hasKey: Boolean get() = p.contains(MAIN) || p.contains(OTHER)
    val hasMain: Boolean get() = p.contains(MAIN)
    val hasOther: Boolean get() = p.contains(OTHER)
    var otherFirst: Boolean
        get() = p.getBoolean("other_first", false)
        set(v) = p.edit().putBoolean("other_first", v).apply()

    /** The keys in the order they are asked. */
    val aiKeys: List<String> get() = listOfNotNull(aiKey, otherKey).let { if (otherFirst) it.reversed() else it }

    var aiKey: String?
        get() = read(MAIN)
        set(v) = write(MAIN, v)
    var otherKey: String?
        get() = read(OTHER)
        set(v) = write(OTHER, v)

    private fun read(name: String): String? = try {
        p.getString(name, null)?.let { s ->
            val b = Base64.decode(s, Base64.NO_WRAP)
            val c = Cipher.getInstance(AES)
            c.init(Cipher.DECRYPT_MODE, secret(), GCMParameterSpec(128, b, 0, 12))
            String(c.doFinal(b, 12, b.size - 12))
        }
    } catch (_: Exception) {
        null   // the key store was cleared: the owner enters the key again
    }

    private fun write(name: String, v: String?) {
        if (v.isNullOrBlank()) {
            p.edit().remove(name).apply()
            return
        }
        val c = Cipher.getInstance(AES)
        c.init(Cipher.ENCRYPT_MODE, secret())
        p.edit().putString(name, Base64.encodeToString(c.iv + c.doFinal(v.trim().toByteArray()), Base64.NO_WRAP)).apply()
    }

    private fun secret(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore").run {
            init(KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build())
            generateKey()
        }
    }

    private companion object {
        const val AES = "AES/GCM/NoPadding"
        const val ALIAS = "edith_ai"
        const val MAIN = "ai_key"
        const val OTHER = "ai_key2"
    }
}
