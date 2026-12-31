// SPDX-License-Identifier: MIT
package kz.edith.app.ui

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kz.edith.app.R
import kotlin.random.Random

/** The same look as Edith's own screen: black, one warm accent, big plain type. */
object C {
    val bg = Color(0xFF000000)
    val panel = Color(0xFF181820)
    val line = Color(0xFF292C39)
    val text = Color(0xFFF6F8FB)
    val muted = Color(0xFFA4ADBB)
    val accent = Color(0xFFFFB454)
    val ink = Color(0xFF0C0E12)
    val bad = Color(0xFFFF7286)
}

private val nunito = FontFamily(Font(R.font.nunito_bold, FontWeight.Bold), Font(R.font.nunito_black, FontWeight.Black))

object T {
    val big = TextStyle(fontFamily = nunito, fontWeight = FontWeight.Black, fontSize = 44.sp, lineHeight = 48.sp, color = C.text)
    val title = TextStyle(fontFamily = nunito, fontWeight = FontWeight.Black, fontSize = 24.sp, lineHeight = 30.sp, color = C.text)
    val body = TextStyle(fontFamily = nunito, fontWeight = FontWeight.Bold, fontSize = 17.sp, lineHeight = 24.sp, color = C.text)
    val small = TextStyle(fontFamily = nunito, fontWeight = FontWeight.Bold, fontSize = 15.sp, lineHeight = 21.sp, color = C.muted)
}

@Composable
fun EdithTheme(content: @Composable () -> Unit) = MaterialTheme(
    colorScheme = darkColorScheme(primary = C.accent, onPrimary = C.ink, background = C.bg, surface = C.panel, onSurface = C.text, onBackground = C.text),
) { CompositionLocalProvider(LocalTextStyle provides T.body, LocalContentColor provides C.text, content = content) }

@Composable
fun Card(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) = Column(
    modifier.fillMaxWidth().clip(RoundedCornerShape(24.dp)).background(C.panel).padding(20.dp),
    verticalArrangement = Arrangement.spacedBy(8.dp), content = content,
)

@Composable
fun Do(text: String, modifier: Modifier = Modifier, strong: Boolean = true, enabled: Boolean = true, onClick: () -> Unit) = Box(
    modifier.heightIn(min = 48.dp).clip(RoundedCornerShape(24.dp))
        .background(if (!enabled) C.line else if (strong) C.accent else C.line)
        .clickable(enabled = enabled, role = Role.Button, onClick = onClick).padding(horizontal = 20.dp, vertical = 12.dp),
    contentAlignment = Alignment.Center,
) { Text(text, style = T.body, color = if (!enabled) C.muted else if (strong) C.ink else C.text) }

/** A row that is a switch as a whole. */
@Composable
fun Toggle(text: String, on: Boolean, onChange: (Boolean) -> Unit) = Row(
    Modifier.fillMaxWidth().heightIn(min = 48.dp).clickable(role = Role.Switch) { onChange(!on) },
    verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.SpaceBetween,
) {
    Text(text, Modifier.weight(1f).padding(end = 12.dp))
    Switch(on, null, colors = SwitchDefaults.colors(checkedTrackColor = C.accent, checkedThumbColor = C.ink, uncheckedTrackColor = C.line,
        uncheckedThumbColor = C.muted, uncheckedBorderColor = C.line))
}

/** Edith's dial: a thin ring that shows her battery, and her eyes or the next turn in it. */
@Composable
fun Dial(battery: Int, lit: Boolean, face: String, modifier: Modifier = Modifier, inside: (@Composable () -> Unit)? = null) {
    val level by animateFloatAsState(if (lit && battery >= 0) battery / 100f else 0f, tween(600), label = "battery")
    Box(modifier.aspectRatio(1f), contentAlignment = Alignment.Center) {
        Canvas(Modifier.fillMaxSize().padding(6.dp)) {
            val s = Stroke(5.dp.toPx(), cap = StrokeCap.Round)
            drawArc(C.line, 0f, 360f, false, style = s)
            if (level > 0f) drawArc(C.accent, -90f, 360f * level, false, style = s)
        }
        if (inside != null) inside() else Eyes(face, lit, Modifier.fillMaxSize(.52f))
    }
}

@Composable
fun Eyes(face: String, awake: Boolean, modifier: Modifier = Modifier) {
    val lid = remember { Animatable(1f) }
    LaunchedEffect(awake) {
        if (!awake) { lid.animateTo(.12f, tween(300)); return@LaunchedEffect }
        lid.animateTo(1f, tween(200))
        while (true) {
            delay(Random.nextLong(2500, 6000))
            lid.animateTo(.08f, tween(70))
            lid.animateTo(1f, tween(120))
        }
    }
    val color = if (awake) C.accent else C.muted
    Canvas(modifier) {
        val w = size.width * .34f
        val full = size.width * if (face == "surprised") .5f else .44f
        val h = full * lid.value
        for (side in intArrayOf(-1, 1)) {
            val x = center.x + side * size.width * .25f - w / 2
            drawRoundRect(color, Offset(x, center.y - h / 2), Size(w, h), CornerRadius(w * .36f, minOf(w * .36f, h / 2)))
            when (face) {   // the eyelids are black, as on Edith's screen
                "happy", "love", "eating" -> drawOval(C.bg, Offset(x - w * .2f, center.y + h * .08f), Size(w * 1.4f, h))
                "sad", "sick", "sleepy" -> drawRect(C.bg, Offset(x - 2, center.y - h / 2 - 2), Size(w + 4, h * .4f))
            }
        }
    }
}
