package com.candlewick.app.ui.components

import androidx.compose.animation.animateColorAsState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.pct
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette

val CardShape = RoundedCornerShape(18.dp)

@Composable
fun Panel(modifier: Modifier = Modifier, padding: Dp = 16.dp, onClick: (() -> Unit)? = null, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .fillMaxWidth()
            .clip(CardShape)
            .background(Palette.Surface)
            .border(1.dp, Palette.Line.copy(alpha = 0.6f), CardShape)
            .let { if (onClick != null) it.clickable(onClick = onClick) else it }
            .padding(padding),
        content = content,
    )
}

@Composable
fun Pill(text: String, color: Color, modifier: Modifier = Modifier, filled: Boolean = false) {
    Text(
        text,
        modifier
            .clip(RoundedCornerShape(8.dp))
            .background(if (filled) color else color.copy(alpha = 0.14f))
            .padding(horizontal = 8.dp, vertical = 3.dp),
        color = if (filled) Color(0xFF0A0D12) else color,
        style = MaterialTheme.typography.labelMedium.merge(Numbers),
        fontWeight = FontWeight.SemiBold,
        maxLines = 1,
    )
}

@Composable
fun ChangePill(pct: Double, modifier: Modifier = Modifier) = Pill(pct.pct(2), Palette.change(pct), modifier)

@Composable
fun EnvBadge(env: TradeEnv, modifier: Modifier = Modifier, onClick: (() -> Unit)? = null) {
    val c = Palette.env(env)
    Row(
        modifier
            .clip(RoundedCornerShape(10.dp))
            .background(c.copy(alpha = 0.14f))
            .border(1.dp, c.copy(alpha = 0.35f), RoundedCornerShape(10.dp))
            .let { if (onClick != null) it.clickable(onClick = onClick) else it }
            .padding(horizontal = 10.dp, vertical = 5.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(7.dp).clip(RoundedCornerShape(50)).background(c))
        Spacer(Modifier.width(6.dp))
        Text(env.short, color = c, style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.Bold)
    }
}

/** A row of mutually exclusive options. */
@Composable
fun <T> Segmented(options: List<T>, selected: T, label: (T) -> String, onSelect: (T) -> Unit, modifier: Modifier = Modifier,
                  colorOf: ((T) -> Color)? = null) {
    Row(
        modifier
            .clip(RoundedCornerShape(12.dp))
            .background(Palette.Bg)
            .border(1.dp, Palette.Line, RoundedCornerShape(12.dp))
            .padding(3.dp),
    ) {
        for (o in options) {
            val on = o == selected
            val accent = colorOf?.invoke(o) ?: Palette.Accent
            val bg by animateColorAsState(if (on) accent.copy(alpha = 0.18f) else Color.Transparent, label = "seg")
            Box(
                Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(9.dp))
                    .background(bg)
                    .clickable { onSelect(o) }
                    .padding(vertical = 9.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(label(o), color = if (on) accent else Palette.Dim, style = MaterialTheme.typography.labelLarge,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

@Composable
fun Chip(text: String, selected: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier, color: Color = Palette.Accent) {
    Text(
        text,
        modifier
            .clip(RoundedCornerShape(10.dp))
            .background(if (selected) color.copy(alpha = 0.18f) else Palette.Surface)
            .border(1.dp, if (selected) color.copy(alpha = 0.5f) else Palette.Line, RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 7.dp),
        color = if (selected) color else Palette.Dim,
        style = MaterialTheme.typography.labelLarge,
        maxLines = 1,
    )
}

@Composable
fun Stat(label: String, value: String, modifier: Modifier = Modifier, color: Color = Palette.Text, big: Boolean = false) {
    Column(modifier) {
        Text(label, color = Palette.Dim, style = MaterialTheme.typography.labelMedium)
        Spacer(Modifier.height(2.dp))
        Text(value, color = color, style = (if (big) MaterialTheme.typography.headlineSmall else MaterialTheme.typography.titleMedium).merge(Numbers),
            maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
fun SectionTitle(text: String, modifier: Modifier = Modifier, trailing: @Composable RowScope.() -> Unit = {}) {
    Row(modifier.fillMaxWidth().padding(top = 8.dp, bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(text.uppercase(), color = Palette.Faint, style = MaterialTheme.typography.labelMedium, letterSpacing = 1.sp,
            modifier = Modifier.weight(1f))
        trailing()
    }
}

@Composable
fun BigButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, color: Color = Palette.Accent,
              enabled: Boolean = true, icon: ImageVector? = null, contentColor: Color = Color(0xFF07090D)) {
    Button(
        onClick = onClick,
        enabled = enabled,
        modifier = modifier.height(52.dp),
        shape = RoundedCornerShape(14.dp),
        colors = ButtonDefaults.buttonColors(containerColor = color, contentColor = contentColor,
            disabledContainerColor = Palette.Line, disabledContentColor = Palette.Dim),
        contentPadding = PaddingValues(horizontal = 18.dp),
    ) {
        if (icon != null) {
            Icon(icon, null, Modifier.size(20.dp))
            Spacer(Modifier.width(8.dp))
        }
        Text(text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
    }
}

@Composable
fun GhostButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, color: Color = Palette.Text, enabled: Boolean = true) {
    Box(
        modifier
            .clip(RoundedCornerShape(12.dp))
            .border(1.dp, if (enabled) color.copy(alpha = 0.35f) else Palette.Line, RoundedCornerShape(12.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, color = if (enabled) color else Palette.Faint, style = MaterialTheme.typography.labelLarge, maxLines = 1)
    }
}

@Composable
fun Field(label: String, value: String, onValue: (String) -> Unit, modifier: Modifier = Modifier, number: Boolean = false,
          suffix: String? = null, secret: Boolean = false, placeholder: String? = null, singleLine: Boolean = true) {
    OutlinedTextField(
        value = value,
        onValueChange = onValue,
        modifier = modifier.fillMaxWidth(),
        label = { Text(label) },
        placeholder = placeholder?.let { { Text(it, color = Palette.Faint) } },
        singleLine = singleLine,
        textStyle = MaterialTheme.typography.bodyLarge.merge(Numbers),
        suffix = suffix?.let { { Text(it, color = Palette.Dim) } },
        visualTransformation = if (secret) PasswordVisualTransformation() else androidx.compose.ui.text.input.VisualTransformation.None,
        keyboardOptions = KeyboardOptions(keyboardType = if (number) KeyboardType.Decimal else if (secret) KeyboardType.Password else KeyboardType.Text),
        shape = RoundedCornerShape(12.dp),
        colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = Palette.Accent, unfocusedBorderColor = Palette.Line,
            focusedContainerColor = Palette.Bg, unfocusedContainerColor = Palette.Bg,
        ),
    )
}

@Composable
fun SwitchRow(title: String, checked: Boolean, onChange: (Boolean) -> Unit, subtitle: String? = null, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth().clickable { onChange(!checked) }.padding(vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge)
            if (subtitle != null) Text(subtitle, color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        }
        Spacer(Modifier.width(12.dp))
        Switch(checked = checked, onCheckedChange = onChange,
            colors = SwitchDefaults.colors(checkedTrackColor = Palette.Accent, checkedThumbColor = Color.White,
                uncheckedTrackColor = Palette.Raised, uncheckedBorderColor = Palette.Line))
    }
}

/** A number with - / + buttons. */
@Composable
fun Stepper(title: String, value: Int, range: IntRange, onChange: (Int) -> Unit, subtitle: String? = null, format: (Int) -> String = { it.toString() }) {
    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge)
            if (subtitle != null) Text(subtitle, color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        }
        Row(Modifier.clip(RoundedCornerShape(12.dp)).background(Palette.Bg).border(1.dp, Palette.Line, RoundedCornerShape(12.dp)),
            verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { onChange((value - 1).coerceIn(range)) }, enabled = value > range.first) {
                Icon(Icons.Rounded.Remove, "less", tint = Palette.Dim)
            }
            Text(format(value), style = MaterialTheme.typography.titleMedium.merge(Numbers), modifier = Modifier.width(52.dp),
                textAlign = TextAlign.Center)
            IconButton(onClick = { onChange((value + 1).coerceIn(range)) }, enabled = value < range.last) {
                Icon(Icons.Rounded.Add, "more", tint = Palette.Dim)
            }
        }
    }
}

/** Percent steps for risk per trade, up to all of it. */
val RISK_STEPS = listOf(0.1, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 7.5, 10.0, 15.0, 20.0, 25.0, 30.0, 40.0, 50.0, 60.0, 75.0, 100.0)

/** Percent steps for caps (open risk, daily loss), up to 100%. */
val CAP_STEPS = listOf(0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 15.0, 20.0, 25.0, 30.0, 40.0, 50.0, 60.0, 75.0, 100.0)

/** "0.25%", "1.5%", "40%". */
fun pctStep(v: Double) = (if (v < 1) v.fixed(2) else if (v % 1.0 == 0.0) v.fixed(0) else v.fixed(1)) + "%"

/** A stepper over percent [steps] (the value snaps to the nearest step). */
@Composable
fun PctStepper(title: String, value: Double, steps: List<Double>, onChange: (Double) -> Unit, subtitle: String? = null) {
    val i = steps.indices.minByOrNull { kotlin.math.abs(steps[it] - value) } ?: 0
    Stepper(title, i, steps.indices, { onChange(steps[it]) }, subtitle = subtitle, format = { pctStep(steps[it]) })
}

/** Said under a risk per trade above 5%. */
@Composable
fun RiskWarning(pct: Double, modifier: Modifier = Modifier) {
    Text("Risking ${pctStep(pct)} of equity per trade: one loss costs that much, and a few in a row can wipe out most of the account.",
        color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = modifier.padding(top = 2.dp, bottom = 4.dp))
}

@Composable
fun EmptyState(icon: ImageVector, title: String, text: String, modifier: Modifier = Modifier, action: (@Composable () -> Unit)? = null) {
    Column(modifier.fillMaxWidth().padding(vertical = 28.dp, horizontal = 24.dp), horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Box(Modifier.size(56.dp).clip(RoundedCornerShape(18.dp)).background(Palette.Raised), contentAlignment = Alignment.Center) {
            Icon(icon, null, tint = Palette.Dim, modifier = Modifier.size(28.dp))
        }
        Text(title, style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center)
        Text(text, color = Palette.Dim, style = MaterialTheme.typography.bodyMedium, textAlign = TextAlign.Center)
        action?.invoke()
    }
}

@Composable
fun ConfirmDialog(title: String, text: String, confirm: String, onConfirm: () -> Unit, onDismiss: () -> Unit,
                  color: Color = Palette.Accent) {
    // One tap confirms: the button says exactly what happens, in the action's color.
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Palette.Raised,
        title = { Text(title) },
        text = { Text(text, color = Palette.Dim) },
        confirmButton = {
            Box(Modifier.clip(RoundedCornerShape(12.dp)).background(color).clickable { onConfirm(); onDismiss() }
                .padding(horizontal = 18.dp, vertical = 10.dp)) {
                Text(confirm, color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel", color = Palette.Dim) } },
    )
}

@Composable
fun KeyValue(key: String, value: String, valueColor: Color = Palette.Text, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(key, color = Palette.Dim, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Text(value, color = valueColor, style = MaterialTheme.typography.bodyMedium.merge(Numbers), textAlign = TextAlign.End)
    }
}
