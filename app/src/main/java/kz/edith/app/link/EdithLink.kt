// SPDX-License-Identifier: MIT
package kz.edith.app.link

import android.annotation.SuppressLint
import android.bluetooth.*
import android.content.*
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import java.util.UUID

/**
 * The Bluetooth link to Edith. Everything happens on its own thread, one GATT operation at a time, and the link
 * comes back by itself: a lost Edith is waited for, a silent one is dropped and called again.
 */
@SuppressLint("MissingPermission")   // start() is only called once BLUETOOTH_CONNECT is granted
class EdithLink(private val ctx: Context, private val listener: Listener) {
    interface Listener {
        fun onReady(voice: Boolean)
        fun onLost()
        /** The phone does not know Edith (any more): the owner has to pair again. */
        fun onUnpaired()
        fun onLine(line: String)
        fun onVoice(block: ByteArray)
    }

    private val thread = HandlerThread("edith-link").apply { start() }
    private val h = Handler(thread.looper)
    private val adapter get() = ctx.getSystemService(BluetoothManager::class.java)?.adapter

    private var address: String? = null
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var mtu = 23
    private var ready = false
    private var refreshed = false
    private var failures = 0
    private var bondTries = 0
    private val out = ArrayDeque<ByteArray>()
    private var rest: ByteArray? = null
    /** Edith's voice: lines around it and blocks of sound, in this order; and how far it has been sent. */
    private val sound = ArrayDeque<ByteArray>()
    private var soundFrom = 0L
    private var soundMs = 0L
    private val later = Runnable { pump() }
    private var busy = false
    private val toEnable = ArrayDeque<BluetoothGattCharacteristic>()
    private var voice = false
    private val reader = LineReader { listener.onLine(it) }

    private val stuck = Runnable { drop() }
    private val retry = Runnable { connect() }

    private val system = object : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            when (i.action) {
                BluetoothAdapter.ACTION_STATE_CHANGED -> when (i.getIntExtra(BluetoothAdapter.EXTRA_STATE, 0)) {
                    BluetoothAdapter.STATE_ON -> h.post { failures = 0; connect() }
                    BluetoothAdapter.STATE_TURNING_OFF, BluetoothAdapter.STATE_OFF -> h.post { close() }
                }
                BluetoothDevice.ACTION_BOND_STATE_CHANGED ->
                    if (i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, 0) == BluetoothDevice.BOND_BONDED) h.post { if (gatt == null) connect() }
            }
        }
    }

    init {
        val f = IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED).apply { addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED) }
        ctx.registerReceiver(system, f)   // only the system may send these
    }

    /** pair: the owner has just chosen Edith, so the phone may ask to pair. */
    fun start(addr: String, pair: Boolean = false) = h.post {
        if (addr == address && !pair) {
            if (gatt == null) connect()
            return@post
        }
        close()
        address = addr
        failures = 0
        bondTries = if (pair) 3 else 0
        val dev = adapter?.getRemoteDevice(addr)
        if (pair && dev?.bondState == BluetoothDevice.BOND_BONDED) {
            // Edith may have forgotten this phone, and then the old keys never work: start afresh
            runCatching { BluetoothDevice::class.java.getMethod("removeBond").invoke(dev) }
            h.postDelayed(retry, 1500)
        } else connect()
    }

    fun stop() = h.post { address = null; close() }

    fun end() {
        stop()
        runCatching { ctx.unregisterReceiver(system) }
        thread.quitSafely()
    }

    fun send(line: String) = h.post {
        if (!ready) return@post
        while (out.size >= 64) out.removeFirst()   // Edith is slower than the news: the oldest goes
        out.addLast(line.toByteArray())
        pump()
    }

    /** 16 kHz speech for her loudspeaker. Pieces of one text follow each other; end closes it. */
    fun say(pcm: ShortArray?, first: Boolean, end: Boolean, music: Boolean = false) {
        val ms = (pcm?.size ?: 0) / 16
        waiting.addAndGet(ms)
        h.post { waiting.addAndGet(-ms); sayNow(pcm, first, end, music) }
    }

    /** Milliseconds of sound that have not gone out yet: whoever has a whole song waits for it. */
    val soundWaiting: Int get() = waiting.get() + queued
    /** Has her loudspeaker still something of ours to play? */
    val soundPlaying: Boolean get() = soundWaiting > 0 || SystemClock.elapsedRealtime() < soundUntil
    @Volatile private var soundUntil = 0L
    private val waiting = java.util.concurrent.atomic.AtomicInteger()
    @Volatile private var queued = 0

    private fun sayNow(pcm: ShortArray?, first: Boolean, end: Boolean, music: Boolean) {
        if (!ready || mtu < 100) return
        if (first) {
            sound.clear()
            sound.addLast(ToEdith.say(true, music).toByteArray())
            encoder = Adpcm.Encoder()
        }
        if (pcm != null) {
            val per = (mtu - 3 - 1 - Adpcm.HEAD) * 2
            for (at in 0 until pcm.size - 1 step per) sound.addLast(encoder.block(pcm, at, minOf(per, pcm.size - at) and 1.inv(), 1).also { it[0] = ToEdith.SOUND })
        }
        if (end) sound.addLast(ToEdith.say(false).toByteArray())
        count()
        pump()
    }
    private var encoder = Adpcm.Encoder()
    private fun count() { queued = sound.size * (mtu - 3 - 1 - Adpcm.HEAD) * 2 / 16 }

    /** The owner speaks: she falls silent. */
    fun hush() = h.post {
        if (sound.isEmpty() && SystemClock.elapsedRealtime() - soundFrom > soundMs + 500) return@post
        sound.clear()
        sound.addLast(ToEdith.say(false).toByteArray())
        soundUntil = 0
        count()
        pump()
    }

    /** While a question is spoken the link has to be quick; otherwise it should spare the battery. */
    fun hurry(on: Boolean) = h.post {
        gatt?.requestConnectionPriority(if (on) BluetoothGatt.CONNECTION_PRIORITY_HIGH else BluetoothGatt.CONNECTION_PRIORITY_BALANCED)
    }

    private fun connect() {
        h.removeCallbacks(retry)
        val addr = address ?: return
        val a = adapter ?: return
        if (gatt != null || !a.isEnabled) return
        val dev = a.getRemoteDevice(addr)
        when (dev.bondState) {
            BluetoothDevice.BOND_NONE -> {
                if (bondTries-- > 0) { dev.createBond(); h.postDelayed(retry, 20000) } else listener.onUnpaired()
                return
            }
            BluetoothDevice.BOND_BONDING -> { h.postDelayed(retry, 5000); return }
        }
        // the first tries are direct (quick, but give up after 30 s), then the phone waits for her in the background
        val background = failures >= 2
        gatt = dev.connectGatt(ctx, background, callback, BluetoothDevice.TRANSPORT_LE, BluetoothDevice.PHY_LE_1M_MASK, h)
        if (gatt == null) again()
    }

    private fun again() {
        failures++
        h.removeCallbacks(retry)
        h.postDelayed(retry, minOf(failures, 10) * 1000L)
    }

    private fun close() {
        h.removeCallbacks(stuck)
        h.removeCallbacks(retry)
        h.removeCallbacks(later)
        sound.clear()
        count()
        val was = ready
        ready = false
        busy = false
        rest = null
        out.clear()
        toEnable.clear()
        reader.reset()
        rx = null
        gatt?.run { disconnect(); close() }
        gatt = null
        if (was) listener.onLost()
    }

    private fun drop() { close(); again() }

    private fun expect(ms: Long) { h.removeCallbacks(stuck); h.postDelayed(stuck, ms) }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, state: Int) {
            if (g !== gatt) { g.close(); return }
            if (state == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                expect(20000)
                if (!g.requestMtu(247)) g.discoverServices()
            } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                drop()
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, m: Int, status: Int) {
            if (g !== gatt) return
            if (status == BluetoothGatt.GATT_SUCCESS) mtu = m
            if (!ready && rx == null) g.discoverServices()
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            if (g !== gatt) return
            val s = g.getService(NUS)
            val tx = s?.getCharacteristic(TX)
            val v = s?.getCharacteristic(VOICE)
            if (v == null && !refreshed) {
                // a phone that knew an older Edith keeps her old list of services: ask again once
                refreshed = true
                runCatching { BluetoothGatt::class.java.getMethod("refresh").invoke(g) }
                h.postDelayed({ if (g === gatt) g.discoverServices() }, 600)
                return
            }
            rx = s?.getCharacteristic(RX)
            if (rx == null || tx == null) { drop(); return }
            voice = v != null
            toEnable.clear()
            toEnable.add(tx)
            if (v != null) toEnable.add(v)
            enableNext(g)
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            if (g !== gatt) return
            if (status != BluetoothGatt.GATT_SUCCESS) { drop(); return }
            enableNext(g)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            if (g !== gatt) return
            h.removeCallbacks(stuck)
            busy = false
            if (status != BluetoothGatt.GATT_SUCCESS) { drop(); return }
            pump()
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) = got(g, c, value)

        @Deprecated("for Android 12 and older")
        @Suppress("OVERRIDE_DEPRECATION")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION") got(g, c, c.value ?: return)
        }
    }

    private fun got(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
        if (g !== gatt) return
        if (c.uuid == VOICE) listener.onVoice(value) else if (c.uuid == TX) reader.feed(value)
    }

    @Suppress("DEPRECATION")
    private fun enableNext(g: BluetoothGatt) {
        val c = toEnable.removeFirstOrNull()
        if (c == null) {
            h.removeCallbacks(stuck)
            failures = 0
            ready = true
            listener.onReady(voice)
            return
        }
        val d = c.getDescriptor(CCCD)
        val on = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
        val ok = d != null && g.setCharacteristicNotification(c, true) &&
            if (Build.VERSION.SDK_INT >= 33) g.writeDescriptor(d, on) == BluetoothStatusCodes.SUCCESS
            else { d.value = on; g.writeDescriptor(d) }
        if (!ok) drop()
    }

    @Suppress("DEPRECATION")
    private fun pump() {
        val g = gatt ?: return
        val c = rx ?: return
        if (busy || !ready) return
        val data = rest ?: nextSound() ?: out.removeFirstOrNull() ?: return
        val n = minOf(data.size, mtu - 3)
        val piece = data.copyOfRange(0, n)
        // sound cannot wait for an answer to every block, it would come slower than it plays
        val quick = data[0] == ToEdith.SOUND && c.properties and BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE != 0
        val type = if (!quick && c.properties and BluetoothGattCharacteristic.PROPERTY_WRITE != 0) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
        else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        val ok = if (Build.VERSION.SDK_INT >= 33) g.writeCharacteristic(c, piece, type) == BluetoothStatusCodes.SUCCESS
        else { c.writeType = type; c.value = piece; g.writeCharacteristic(c) }
        if (!ok) {   // the stack is busy with something else: the same piece again
            rest = data
            h.postDelayed({ pump() }, 50)
            return
        }
        busy = true
        rest = if (n < data.size) data.copyOfRange(n, data.size) else null
        expect(8000)
    }

    /** The next piece of her voice, but never more than her buffer holds. */
    private fun nextSound(): ByteArray? {
        val s = sound.firstOrNull() ?: return null
        val now = SystemClock.elapsedRealtime()
        if (s[0] == ToEdith.SOUND) {
            if (soundMs == 0L || now - soundFrom > soundMs) { soundFrom = now - soundMs }   // it had run dry
            val ahead = soundMs - (now - soundFrom)
            if (ahead > AHEAD_MS) {
                h.removeCallbacks(later)
                h.postDelayed(later, ahead - AHEAD_MS + 20)
                return null
            }
            soundMs += (s.size - 1 - Adpcm.HEAD) * 2 / 16
            soundUntil = soundFrom + soundMs + 400
        } else soundMs = 0
        return sound.removeFirst().also { count() }
    }

    private companion object {
        const val AHEAD_MS = 4000L
        val NUS: UUID = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e")
        val RX: UUID = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e")
        val TX: UUID = UUID.fromString("6e400003-b5a3-f393-e0a9-e50e24dcca9e")
        val VOICE: UUID = UUID.fromString("6e400004-b5a3-f393-e0a9-e50e24dcca9e")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
