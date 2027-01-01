// SPDX-License-Identifier: MIT
package kz.edith.app.phone

import android.Manifest
import android.annotation.SuppressLint
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.location.Geocoder
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.net.ConnectivityManager
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.os.SystemClock
import android.util.Base64
import kotlinx.coroutines.flow.update
import kz.edith.app.*
import kz.edith.app.link.ToEdith
import java.io.IOException
import java.util.Locale
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit

/** Finds the way itself and leads there on Edith's screen; the phone may stay in the pocket. Where the owner is goes
 *  only to the map services that work out the way and name the streets along it, and is never kept. */
class Guide(
    private val c: Context, private val edith: Edith, private val out: (String) -> Unit = edith::send,
    private val around: (Way, Flat, Boolean) -> Streets = { w, f, walk -> Streets(w, f, walk) },
    private val anew: ((Double, Double, Place, Boolean) -> Way?)? = null,
) {
    enum class Why { NO_RIGHT, NO_FIX, NO_PLACE, NO_WAY, NO_NET }

    private val places = Places(phone = { what, lat, lon ->
        @Suppress("DEPRECATION")
        val found = if (!Geocoder.isPresent()) null else runCatching { Geocoder(c, Locale("kk", "KZ")).getFromLocationName(what, 5, lat - 1, lon - 1.4, lat + 1, lon + 1.4) }.getOrNull()
        found.orEmpty().filter { it.hasLatitude() && it.hasLongitude() }.map { a ->
            val street = listOfNotNull(a.thoroughfare, a.subThoroughfare).joinToString(" ")
            val name = a.featureName?.takeIf { it.any(Char::isLetter) } ?: street
            Place(name, a.latitude, a.longitude) to Same.words("$name $street ${a.locality.orEmpty()} ${a.adminArea.orEmpty()} ${a.getAddressLine(0).orEmpty()}")
        }
    })
    @Volatile private var trip: Trip? = null
    @Volatile private var to: Place? = null
    @Volatile private var run = 0
    private var last: Trip.Sight? = null
    private var number = 0
    private var flat = Flat(0.0, 0.0)
    private var streets: Streets? = null
    private var pace = Pace()
    @Volatile private var asking = false
    private var sentAt = 0L
    private var againAt = 0L
    private var awake: PowerManager.WakeLock? = null
    val on: Boolean get() = trip != null

    /** Leads there from now on. null: it does; else why not. Blocking. */
    fun lead(what: String, walking: Boolean?): Why? {
        val mine = ++run
        if (!allowed(c)) return Why.NO_RIGHT
        val here = whereAmI(9000) ?: return Why.NO_FIX
        try {
            val place = edith.store.placeOf(what) ?: places.find(what, here.latitude, here.longitude) ?: return Why.NO_PLACE
            val walk = walking ?: (Way.metresBetween(here.latitude, here.longitude, place.lat, place.lon) < 1200)
            val way = places.way(here.latitude, here.longitude, place, walk) ?: return Why.NO_WAY
            if (mine != run) return null   // stopped, or another way was asked for
            edith.main.post { if (mine == run) begin(place, Trip(way, walk), here) }
            return null
        } catch (e: IOException) {
            // a service that is down is not the owner's internet
            return if (e is HttpError || c.getSystemService(ConnectivityManager::class.java)?.activeNetwork != null) Why.NO_WAY else Why.NO_NET
        }
    }

    /** Keeps where the owner is now under a name: "үй", "жұмыс". false: the place is not known. Blocking. */
    fun keepHere(name: String): Boolean {
        val here = (if (allowed(c)) whereAmI(9000) else null) ?: return false
        edith.store.keepPlace(Place(name, here.latitude, here.longitude))
        return true
    }

    @SuppressLint("MissingPermission")
    internal fun begin(place: Place, t: Trip, here: Location) {
        val fresh = trip == null
        to = place
        trip = t
        last = null
        number++
        flat = Flat(here.latitude, here.longitude)
        streets = around(t.way, flat, t.walk)
        show()
        if (fresh) {
            runCatching {
                awake = c.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "edith:way").apply { acquire(6 * 3600_000L) }
            }
            val m = c.getSystemService(LocationManager::class.java)
            for (p in sources(m)) runCatching { m.requestLocationUpdates(p, 1000, 0f, fixes, edith.main.looper) }
            EdithService.start(c)
        }
        Notes.show(c, Notes.ID_WAY, Notes.build(c, Notes.LINK, "${place.name}: ${Trip.distance(t.way.metres)}, ${Trip.time(t.way.seconds)}", "Жол Эдит экранында. Карта: © OpenStreetMap",
            Notes.tap(c, Edith.openApp(c))).setOngoing(true).setAutoCancel(false).addAction(Notes.action(c, "Тоқтату", Intent(c, Stop::class.java))).build())
        moved(here)
        edith.main.removeCallbacks(alive)
        edith.main.postDelayed(alive, 60_000)
    }

    /** The whole way for Edith's screen. */
    private fun show() {
        val t = trip ?: return
        if (edith.shows) out(ToEdith.path(to!!.name, Trip.distance(t.way.metres), Trip.time(t.way.seconds) + if (t.walk) " жаяу" else "", Base64.encodeToString(t.way.shape(), Base64.NO_WRAP)))
    }

    private var good = 0L
    private val fixes = object : LocationListener {
        override fun onLocationChanged(l: Location) {
            // the network's guess is only for when the satellites are silent
            val t = SystemClock.elapsedRealtime()
            if (l.accuracy <= 40) good = t else if (t - good < 15_000) return
            moved(l)
        }
        override fun onProviderDisabled(p: String) {}
        override fun onProviderEnabled(p: String) {}
        @Deprecated("for Android 10") override fun onStatusChanged(p: String?, s: Int, e: Bundle?) {}
    }

    internal fun moved(l: Location) {
        val t = trip ?: return
        val s = t.at(l.latitude, l.longitude, l.accuracy.toDouble(), System.currentTimeMillis())
        if (s.lost) { again(l, t); live(l, s, t); return }
        val was = last
        last = s
        if (s.say != null && !edith.jukebox.on && !edith.now.value.listening && !edith.now.value.thinking) edith.speaker.onEdith(s.say)
        if (was == null || was.turn != s.turn || kotlin.math.abs(was.along - s.along) >= 5) tell()
        live(l, s, t)
        if (s.there) { run++; end(12_000) }
    }

    /** The live map: where the owner is, how fast, and now and then another piece of the streets. */
    private fun live(l: Location, s: Trip.Sight, t: Trip) {
        val town = streets ?: return
        val now = SystemClock.elapsedRealtime()
        if (!asking && edith.maps && town.hungry(s.at, now)) {
            asking = true
            edith.io.execute { try { town.fetch(s.at, now) } finally { asking = false } }
        }
        if (!edith.maps) return
        val (x, y) = flat.of(s.lat, s.lon)
        val kmh = if (l.hasSpeed()) Math.round(l.speed * 3.6f).let { if (it < 2) 0 else it } else -1
        val dir = s.dir ?: l.bearing.toDouble().takeIf { l.hasBearing() && kmh > 4 }
        dir?.let { heading = it }
        if (town.stale(x, y)) out(ToEdith.map(number, Base64.encodeToString(town.tile(x, y, heading, s.at), Base64.NO_WRAP)))
        val limit = town.limit(x, y, heading)
        val v = pace.at(kmh, limit, now)
        out(ToEdith.pos(number, x, y, dir, kmh, limit, v.over, battery()))
        if (v.say != null && s.say == null && !edith.jukebox.on && !edith.now.value.listening && !edith.now.value.thinking) edith.speaker.onEdith(v.say)
    }
    private var heading = 0.0

    /** The phone's battery when it will not last, else 0. */
    private fun battery(): Int {
        val b = c.getSystemService(BatteryManager::class.java) ?: return 0
        val p = b.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
        return if (p in 1..15 && !b.isCharging) p else 0
    }

    private fun tell() {
        val s = last ?: return
        sentAt = SystemClock.elapsedRealtime()
        edith.now.update { it.copy(turn = s.turn) }
        out(ToEdith.nav(s.turn.street, s.turn.distance, s.turn.eta, s.turn.action, null, s.along))
    }

    /** She drops a way that nobody speaks of for ten minutes: a long straight road, a stop at a café. */
    private val alive = object : Runnable {
        override fun run() {
            if (trip == null) return
            if (SystemClock.elapsedRealtime() - sentAt > 50_000) tell()
            edith.main.postDelayed(this, 60_000)
        }
    }

    /** Off the way: a new one from here, but not more often than the free service likes. */
    private fun again(l: Location, old: Trip) {
        val now = SystemClock.elapsedRealtime()
        if (now < againAt) return
        againAt = now + 15_000
        last = null
        out(ToEdith.nav("Жаңа жол іздеп жатырмын", "", "", "offroute", null))
        val mine = run
        val place = to ?: return
        edith.io.execute {
            val w = runCatching { (anew ?: places::way)(l.latitude, l.longitude, place, old.walk) }.getOrNull()
            edith.main.post { if (mine == run && trip === old && w != null) begin(place, Trip(w, old.walk), l) }
        }
    }

    /** Edith came back: she forgot everything. */
    fun resend() {
        if (trip == null) return
        show()
        tell()
        streets?.again()
    }

    fun stop() { run++; edith.main.post { end(0) } }

    private fun end(later: Long) {
        if (trip == null) return
        trip = null
        last = null
        streets = null
        pace = Pace()
        runCatching { c.getSystemService(LocationManager::class.java).removeUpdates(fixes) }
        runCatching { awake?.release() }
        awake = null
        Notes.manager(c).cancel(Notes.ID_WAY)
        edith.main.postDelayed({
            if (trip == null) {
                edith.now.update { it.copy(turn = null) }
                out(ToEdith.navEnd())
            }
        }, later)
    }

    @SuppressLint("MissingPermission")
    private fun whereAmI(waitMs: Long): Location? {
        val m = c.getSystemService(LocationManager::class.java) ?: return null
        fun age(l: Location) = (SystemClock.elapsedRealtimeNanos() - l.elapsedRealtimeNanos) / 1_000_000
        val known = m.allProviders.mapNotNull { runCatching { m.getLastKnownLocation(it) }.getOrNull() }
        known.filter { age(it) < 20_000 && it.accuracy < 60 }.minByOrNull { it.accuracy }?.let { return it }
        val got = CompletableFuture<Location>()
        val l = object : LocationListener {
            override fun onLocationChanged(x: Location) { if (x.accuracy < 80) got.complete(x) }
            override fun onProviderDisabled(p: String) {}
            override fun onProviderEnabled(p: String) {}
            @Deprecated("for Android 10") override fun onStatusChanged(p: String?, s: Int, e: Bundle?) {}
        }
        for (p in sources(m)) runCatching { m.requestLocationUpdates(p, 500, 0f, l, edith.main.looper) }
        val fresh = runCatching { got.get(waitMs, TimeUnit.MILLISECONDS) }.getOrNull()
        runCatching { m.removeUpdates(l) }
        // indoors: where the phone was a while ago is good enough to begin with
        return fresh ?: known.filter { age(it) < 20 * 60_000 }.minByOrNull(::age)
    }

    private fun sources(m: LocationManager) = m.allProviders.filter { it == LocationManager.GPS_PROVIDER || it == LocationManager.NETWORK_PROVIDER || (Build.VERSION.SDK_INT >= 31 && it == LocationManager.FUSED_PROVIDER) }

    class Stop : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) = Edith.of(c).guide.stop()
    }

    companion object {
        fun allowed(c: Context) = c.has(Manifest.permission.ACCESS_FINE_LOCATION) || c.has(Manifest.permission.ACCESS_COARSE_LOCATION)
        /** Also when the app was started by the phone itself, after a restart for example. */
        fun always(c: Context) = allowed(c) && c.has(Manifest.permission.ACCESS_BACKGROUND_LOCATION)
    }
}
