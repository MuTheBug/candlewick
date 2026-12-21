package com.haras.guards

import androidx.activity.ComponentActivity
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Rating
import com.haras.guards.ui.AttendanceDialog
import com.haras.guards.ui.GuardTheme
import com.haras.guards.ui.RatingDialog
import com.haras.guards.ui.ShiftDialog
import com.haras.guards.util.todayEpoch
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** Dialog screenshots. No screen-size qualifiers here: with them Robolectric never lets a dialog settle. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "xhdpi")
class DialogTest {
    @get:Rule val compose = createAndroidComposeRule<ComponentActivity>()
    private val shiftGuard = Guard(id = 3, name = "محمد جاسم", type = GuardType.SHIFT, shiftStart = 20 * 60)
    private val adminGuard = Guard(id = 1, name = "أحمد علي حسين", type = GuardType.ADMIN)

    private fun shot(name: String) {
        compose.waitForIdle()
        saveWindow(compose.activity, name, dialog = true)
    }

    @Test fun rating() {
        val r = Rating(guardId = 3, date = todayEpoch(), c1 = 5, c2 = 4, c3 = 5, c4 = 3, c5 = 4, comment = "سلّم السجل كاملاً")
        compose.setContent { GuardTheme { RatingDialog(shiftGuard, todayEpoch(), r) {} } }
        shot("8-rating-dialog")
    }

    @Test fun shift() {
        compose.setContent { GuardTheme { ShiftDialog(null, listOf(shiftGuard), todayEpoch(), presetGuard = 3) {} } }
        shot("9-shift-dialog")
    }

    @Test fun attendance() {
        compose.setContent { GuardTheme { AttendanceDialog(adminGuard, todayEpoch(), null) {} } }
        shot("10-attendance-dialog")
    }
}
