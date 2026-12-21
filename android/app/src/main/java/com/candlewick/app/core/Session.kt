package com.candlewick.app.core

import android.content.Context
import android.content.SharedPreferences
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.snapshotFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withTimeoutOrNull

/**
 * What you were doing, kept across app restarts: the tab and sub-tabs, the sheet that was open, what
 * you typed in forms, the order ticket's choices and where each chart was scrolled and zoomed. The
 * engine keeps the rest (the Lab's results, the last scan, the AI strategy's backtest).
 */
object Session {
    private var prefs: SharedPreferences? = null

    fun init(context: Context) {
        prefs = context.getSharedPreferences("session", Context.MODE_PRIVATE)
    }

    @Suppress("UNCHECKED_CAST")
    fun <T> get(key: String, def: T): T {
        val p = prefs ?: return def
        if (!p.contains(key)) return def
        return try {
            when (def) {
                is String -> p.getString(key, def) as T
                is Int -> p.getInt(key, def) as T
                is Boolean -> p.getBoolean(key, def) as T
                is Float -> p.getFloat(key, def) as T
                is Double -> java.lang.Double.longBitsToDouble(p.getLong(key, def.toRawBits())) as T
                is Long -> p.getLong(key, def) as T
                else -> def
            }
        } catch (_: ClassCastException) {
            def
        }
    }

    fun put(key: String, v: Any?) {
        val e = prefs?.edit() ?: return
        when (v) {
            null -> e.remove(key)
            is String -> e.putString(key, v)
            is Int -> e.putInt(key, v)
            is Boolean -> e.putBoolean(key, v)
            is Float -> e.putFloat(key, v)
            is Double -> e.putLong(key, v.toRawBits())
            is Long -> e.putLong(key, v)
            else -> return
        }
        e.apply()
    }
}

/** A state that starts from what was saved under [key] and saves every change. */
private class SavedState<T>(private val key: String, initial: T) : MutableState<T> {
    private val inner = mutableStateOf(initial)
    override var value: T
        get() = inner.value
        set(v) {
            if (v == inner.value) return
            inner.value = v
            Session.put(key, v)
        }

    override fun component1(): T = value
    override fun component2(): (T) -> Unit = { value = it }
}

/** Like `remember { mutableStateOf(def) }`, but remembered across app restarts too. */
@Composable
fun <T> rememberSaved(key: String, def: T): MutableState<T> = remember(key) { SavedState(key, Session.get(key, def)) }

/** A state seen through a conversion, e.g. an enum or an optional number kept as a saved string or Int. */
class MappedState<A, B>(private val inner: MutableState<A>, private val to: (A) -> B, private val from: (B) -> A) : MutableState<B> {
    override var value: B
        get() = to(inner.value)
        set(v) {
            inner.value = from(v)
        }

    override fun component1(): B = value
    override fun component2(): (B) -> Unit = { value = it }
}

/** An enum remembered across app restarts (saved by name). */
@Composable
inline fun <reified E : Enum<E>> rememberSavedEnum(key: String, def: E): MutableState<E> {
    val raw = rememberSaved(key, def.name)
    return remember(raw) { MappedState(raw, { n -> enumValues<E>().firstOrNull { it.name == n } ?: def }, { it.name }) }
}

/** An optional index remembered across app restarts (-1 = none). */
@Composable
fun rememberSavedIndex(key: String): MutableState<Int?> {
    val raw = rememberSaved(key, -1)
    return remember(raw) { MappedState(raw, { if (it < 0) null else it }, { it ?: -1 }) }
}

/**
 * A list's scroll position remembered across app restarts. Its rows may come later (from the engine), so the
 * position is put back once the list has the row it was at, unless you scroll first; it is saved whenever a
 * scroll ends.
 */
@Composable
fun rememberSavedListState(key: String): LazyListState {
    val st = rememberLazyListState()
    LaunchedEffect(st, key) {
        val i = Session.get("$key.i", 0)
        val o = Session.get("$key.o", 0)
        if ((i > 0 || o > 0) && st.firstVisibleItemIndex == 0 && st.firstVisibleItemScrollOffset == 0) {
            val ready = withTimeoutOrNull(8000) {
                snapshotFlow { st.isScrollInProgress to st.layoutInfo.totalItemsCount }.first { (busy, n) -> busy || n > i }
            }
            if (ready != null && !ready.first) st.scrollToItem(i, o)
        }
        snapshotFlow { if (st.isScrollInProgress) null else st.firstVisibleItemIndex to st.firstVisibleItemScrollOffset }
            .collect { p ->
                if (p != null) {
                    Session.put("$key.i", p.first)
                    Session.put("$key.o", p.second)
                }
            }
    }
    return st
}

/** A column's scroll position remembered across app restarts (put back once it is long enough). */
@Composable
fun rememberSavedScrollState(key: String): ScrollState {
    val st = rememberScrollState()
    LaunchedEffect(st, key) {
        val v = Session.get("$key.v", 0)
        if (v > 0 && st.value == 0) {
            val ready = withTimeoutOrNull(8000) { snapshotFlow { st.isScrollInProgress to st.maxValue }.first { (busy, m) -> busy || m >= v } }
            if (ready != null && !ready.first) st.scrollTo(v)
        }
        snapshotFlow { if (st.isScrollInProgress) null else st.value }.collect { if (it != null) Session.put("$key.v", it) }
    }
    return st
}
