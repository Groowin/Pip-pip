// SPDX-License-Identifier: MIT
package kz.edith.app.update

import android.app.PendingIntent
import android.app.job.JobInfo
import android.app.job.JobParameters
import android.app.job.JobScheduler
import android.app.job.JobService
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.os.Build
import kotlinx.coroutines.flow.MutableStateFlow
import kz.edith.app.*
import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.security.MessageDigest

/** A published version of the app: docs/app/latest.json in the repository. */
data class Release(val code: Int, val version: String, val apk: String, val sha256: String, val size: Long, val notes: List<String>) {
    companion object {
        fun parse(json: String): Release {
            val o = JSONObject(json)
            val n = o.optJSONArray("notes")
            val r = Release(o.getInt("code"), o.getString("version"), o.getString("apk"), o.getString("sha256").lowercase(), o.getLong("size"),
                if (n == null) emptyList() else List(n.length()) { n.getString(it) })
            require(Regex("[A-Za-z0-9._-]+\\.apk").matches(r.apk) && r.sha256.length == 64 && r.size in 1..200_000_000)
            return r
        }
    }
}

/**
 * New versions of the app, inside the app: looks for one, fetches it, checks it, and hands it to Android's own
 * installer. No file manager and no browser. Android itself refuses a file that is not signed with the same key.
 */
object Updater {
    private const val BASE = "https://raw.githubusercontent.com/Groowin/Pip-pip/main/docs/app/"

    sealed interface State {
        data object Idle : State
        data object Checking : State
        data object Latest : State
        data class Found(val r: Release) : State
        data class Loading(val r: Release, val percent: Int) : State
        data class Installing(val r: Release) : State
        data class Failed(val why: String, val r: Release?) : State
    }

    val state = MutableStateFlow<State>(State.Idle)

    private fun busy() = state.value.let { it is State.Loading || it is State.Installing || it is State.Checking }

    /** Blocking. quiet: a check nobody asked for shows neither "checking" nor errors. */
    fun check(c: Context, quiet: Boolean, tell: Boolean) {
        if (busy()) return
        val before = state.value
        if (!quiet) state.value = State.Checking
        try {
            val r = Release.parse(Http.text(BASE + "latest.json"))
            if (r.code <= BuildConfig.VERSION_CODE) {
                state.value = if (quiet) State.Idle else State.Latest
                return
            }
            state.value = State.Found(r)
            val store = Edith.of(c).store
            if (tell && store.updateSeen < r.code) {
                store.updateSeen = r.code
                Notes.show(c, Notes.ID_UPDATE, Notes.build(c, Notes.UPDATE, "Эдит ${r.version} шықты",
                    (listOf("Жаңарту үшін бас.") + r.notes).joinToString("\n"), Notes.tap(c, Edith.openApp(c, "update"))).build())
            }
        } catch (_: Exception) {
            state.value = if (quiet) before else State.Failed("Жаңартуды тексере алмадым. Интернетті қара.", null)
        }
    }

    fun mayInstall(c: Context) = c.packageManager.canRequestPackageInstalls()

    /** Blocking: downloads, checks and starts the installation. */
    fun install(c: Context, r: Release) {
        if (busy()) return
        state.value = State.Loading(r, 0)
        val dir = File(c.cacheDir, "update").apply { deleteRecursively(); mkdirs() }
        val f = File(dir, r.apk)
        try {
            Http.open(BASE + r.apk, timeoutMs = 30000) { s, _ -> fetch(s, f, r) { p -> state.value = State.Loading(r, p) } }
            state.value = State.Installing(r)
            commit(c, f)
        } catch (e: Exception) {
            state.value = State.Failed(if (e is BadFile) "Файл бүтін жүктелмеді. Қайта бас." else "Жүктелмеді. Интернетті тексеріп, қайта бас.", r)
        } finally {
            f.delete()   // the installer has its own copy
        }
    }

    class BadFile : Exception()

    /** Copies the download into a file and makes sure that it is exactly the published one. */
    fun fetch(s: InputStream, to: File, r: Release, progress: (Int) -> Unit) {
        val sha = MessageDigest.getInstance("SHA-256")
        var got = 0L
        var shown = 0
        to.outputStream().use { out ->
            val buf = ByteArray(65536)
            while (true) {
                val n = s.read(buf)
                if (n < 0) break
                got += n
                if (got > r.size) throw BadFile()
                sha.update(buf, 0, n)
                out.write(buf, 0, n)
                val p = (got * 100 / r.size).toInt()
                if (p != shown) { shown = p; progress(p) }
            }
        }
        if (got != r.size || sha.digest().joinToString("") { "%02x".format(it) } != r.sha256) throw BadFile()
    }

    internal fun commit(c: Context, f: File): Int {
        val inst = c.packageManager.packageInstaller
        val p = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
            setAppPackageName(c.packageName)
            setSize(f.length())
            // an app may update itself without a question once it is its own installer (Android 12 and later)
            if (Build.VERSION.SDK_INT >= 31) setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
        }
        val id = inst.createSession(p)
        inst.openSession(id).use { s ->
            s.openWrite("edith.apk", 0, f.length()).use { out -> f.inputStream().use { it.copyTo(out) }; s.fsync(out) }
            val back = PendingIntent.getBroadcast(c, id, Intent(c, Result::class.java),
                PendingIntent.FLAG_UPDATE_CURRENT or if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0)
            s.commit(back.intentSender)
        }
        return id
    }

    /** What the installer says. After a success the app is already the new one (see BootReceiver). */
    class Result : BroadcastReceiver() {
        @Suppress("DEPRECATION")
        override fun onReceive(c: Context, i: Intent) {
            val r = (state.value as? State.Installing)?.r
            when (i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
                PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                    val ask = i.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)?.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK) ?: return
                    if (!MainActivity.visible || runCatching { c.startActivity(ask) }.isFailure)
                        Notes.show(c, Notes.ID_UPDATE, Notes.build(c, Notes.UPDATE, "Жаңарту дайын", "Орнату үшін бас.", Notes.tap(c, ask)).build())
                }
                PackageInstaller.STATUS_SUCCESS -> state.value = State.Latest
                PackageInstaller.STATUS_FAILURE_ABORTED -> state.value = if (r != null) State.Found(r) else State.Idle
                PackageInstaller.STATUS_FAILURE_STORAGE -> state.value = State.Failed("Телефонда орын жетпейді.", r)
                PackageInstaller.STATUS_FAILURE_CONFLICT, PackageInstaller.STATUS_FAILURE_INCOMPATIBLE ->
                    state.value = State.Failed("Бұл нұсқа ескі қосымшаға сыймайды. Сілтемеден қайта орнат.", r)
                else -> state.value = State.Failed("Орнатылмады. Қайта бас.", r)
            }
        }
    }
}

/** Looks for a new version twice a day, also when the app is not open. */
class UpdateJob : JobService() {
    override fun onStartJob(p: JobParameters): Boolean {
        Edith.of(this).io.execute {
            Updater.check(this, quiet = true, tell = true)
            jobFinished(p, false)
        }
        return true
    }

    override fun onStopJob(p: JobParameters) = true

    companion object {
        fun schedule(c: Context) {
            val s = c.getSystemService(JobScheduler::class.java) ?: return
            if (s.getPendingJob(1) != null) return
            s.schedule(JobInfo.Builder(1, ComponentName(c, UpdateJob::class.java)).setPeriodic(12 * 3600 * 1000L)
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setPersisted(true).build())
        }
    }
}
