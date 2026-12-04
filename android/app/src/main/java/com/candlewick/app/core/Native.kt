package com.candlewick.app.core

/** The C++ engine (src/ and app/src/main/cpp). Every call is thread-safe. */
object Native {
    @Volatile
    var loaded = false
        private set

    fun load(): Boolean {
        if (!loaded) {
            loaded = runCatching { System.loadLibrary("candlewick") }.isSuccess
        }
        return loaded
    }

    /** Points the engine at the app's private storage and starts it. */
    @JvmStatic external fun init(filesDir: String)

    /** Saves everything and stops the engine; trading pauses (the app restarts right after). */
    @JvmStatic external fun shutdown()

    /** One JSON command, answered with JSON (runs on the engine thread). */
    @JvmStatic external fun call(request: String): String

    /** Changes whenever the chart must be redrawn. */
    @JvmStatic external fun chartVersion(): Long

    /** [header JSON, DoubleArray data]. */
    @JvmStatic external fun chartFrame(): Array<Any>

    /** WebSocket events from [NativeWs] (0 open, 1 message, 2 closed). */
    @JvmStatic external fun wsEvent(id: Long, kind: Int, text: String)
}
