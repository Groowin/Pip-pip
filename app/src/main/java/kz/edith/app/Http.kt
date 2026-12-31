// SPDX-License-Identifier: MIT
package kz.edith.app

import java.io.IOException
import java.io.InputStream
import java.net.ConnectException
import java.net.HttpURLConnection
import java.net.NoRouteToHostException
import java.net.SocketTimeoutException
import java.net.URL
import java.net.UnknownHostException
import javax.net.ssl.SSLException

class HttpError(val code: Int, val body: String) : IOException("HTTP $code")

/** The few plain HTTPS requests the app makes. Blocking: never call them from the main thread. */
object Http {
    fun <T> open(url: String, headers: Map<String, String> = emptyMap(), body: ByteArray? = null, timeoutMs: Int = 15000, read: (InputStream, Long) -> T): T {
        require(url.startsWith("https://"))
        val c = URL(url).openConnection() as HttpURLConnection
        try {
            c.connectTimeout = minOf(timeoutMs, 5000)
            c.readTimeout = timeoutMs
            for ((k, v) in headers) c.setRequestProperty(k, v)
            if (body != null) {
                c.requestMethod = "POST"
                c.doOutput = true
                if ("Content-Type" !in headers) c.setRequestProperty("Content-Type", "application/json")
                c.outputStream.use { it.write(body) }
            }
            if (c.responseCode !in 200..299) throw HttpError(c.responseCode, c.errorStream?.use { it.readBytes().decodeToString().take(2000) } ?: "")
            return c.inputStream.use { read(it, c.contentLengthLong) }
        } finally {
            c.disconnect()
        }
    }

    /** What went wrong on the way, in words for the owner. */
    fun why(e: IOException): String = when (e) {
        is UnknownHostException, is ConnectException, is NoRouteToHostException -> "Интернет жоқ сияқты."
        is SocketTimeoutException -> "Жауап уақытында келмеді. Қайта сұра."
        is SSLException -> "Қауіпсіз байланыс ашылмады. Телефонның сағатын, VPN-ді тексер."
        else -> "Байланыс үзілді (${e.javaClass.simpleName})."
    }

    fun text(url: String, headers: Map<String, String> = emptyMap(), body: ByteArray? = null, timeoutMs: Int = 15000): String =
        open(url, headers, body, timeoutMs) { s, _ -> s.readBytes().decodeToString() }
}
