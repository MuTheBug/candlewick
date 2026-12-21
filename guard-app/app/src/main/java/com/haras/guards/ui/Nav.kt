package com.haras.guards.ui

import androidx.compose.runtime.Composable
import androidx.navigation.NavType
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.navArgument

@Composable
fun AppNav() {
    val nav = rememberNavController()
    NavHost(nav, startDestination = Tab.TODAY.route) {
        composable(Tab.TODAY.route) { TodayScreen(nav) }
        composable(Tab.GUARDS.route) { GuardsScreen(nav) }
        composable(Tab.SCHEDULE.route) { ScheduleScreen(nav) }
        composable(Tab.REPORTS.route) { ReportsScreen(nav) }
        composable("settings") { SettingsScreen(nav) }
        composable("guard/{id}", listOf(navArgument("id") { type = NavType.LongType })) {
            GuardDetailScreen(nav, it.arguments?.getLong("id") ?: 0L)
        }
        composable("edit/{id}", listOf(navArgument("id") { type = NavType.LongType })) {
            GuardEditScreen(nav, it.arguments?.getLong("id") ?: 0L)
        }
    }
}
