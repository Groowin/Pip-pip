// SPDX-License-Identifier: MIT
package kz.edith.app.link

/** IMA ADPCM blocks from Edith's microphone: the other half of firmware/main/core/adpcm.c. */
object Adpcm {
    const val HEAD = 4

    private val INDEX = intArrayOf(-1, -1, -1, -1, 2, 4, 6, 8)
    private val STEP = intArrayOf(
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
        4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
        22385, 24623, 27086, 29794, 32767,
    )

    fun tag(block: ByteArray): Int = block[3].toInt() and 0xFF

    /** Encodes sound for Edith's loudspeaker; one for each piece of speech. */
    class Encoder {
        private var pred = 0
        private var idx = 0
        private var tag = 0

        /** One block of n samples (an even number). lead: bytes left free before it. */
        fun block(pcm: ShortArray, from: Int, n: Int, lead: Int = 0): ByteArray {
            val out = ByteArray(lead + HEAD + n / 2)
            out[lead] = pred.toByte()
            out[lead + 1] = (pred shr 8).toByte()
            out[lead + 2] = idx.toByte()
            out[lead + 3] = tag++.toByte()
            for (i in 0 until n - 1 step 2) out[lead + HEAD + i / 2] = (one(pcm[from + i].toInt()) or (one(pcm[from + i + 1].toInt()) shl 4)).toByte()
            return out
        }

        private fun one(v: Int): Int {
            var step = STEP[idx]
            var d = v - pred
            var code = 0
            if (d < 0) { code = 8; d = -d }
            var back = step shr 3
            for (bit in intArrayOf(4, 2, 1)) {
                if (d >= step) { code = code or bit; d -= step; back += step }
                step = step shr 1
            }
            pred = (if (code and 8 != 0) pred - back else pred + back).coerceIn(-32768, 32767)
            idx = (idx + INDEX[code and 7]).coerceIn(0, STEP.size - 1)
            return code
        }
    }

    /** The samples of one block, or null when it is not one. */
    fun decode(block: ByteArray): ShortArray? {
        if (block.size <= HEAD) return null
        var pred = (block[0].toInt() and 0xFF) or (block[1].toInt() shl 8)
        var idx = block[2].toInt() and 0xFF
        if (idx >= STEP.size) return null
        val out = ShortArray((block.size - HEAD) * 2)
        for (i in out.indices) {
            val b = block[HEAD + i / 2].toInt() and 0xFF
            val code = if (i % 2 == 0) b and 15 else b shr 4
            val step = STEP[idx]
            var d = step shr 3
            if (code and 4 != 0) d += step
            if (code and 2 != 0) d += step shr 1
            if (code and 1 != 0) d += step shr 2
            pred = (if (code and 8 != 0) pred - d else pred + d).coerceIn(-32768, 32767)
            idx = (idx + INDEX[code and 7]).coerceIn(0, STEP.size - 1)
            out[i] = pred.toShort()
        }
        return out
    }
}
