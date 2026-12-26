package com.candlewick.app.core

import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.TimeUnit

/** WebSockets for the C++ core (net/ws_client.hpp on Android). */
object NativeWs {
    private val sockets = ConcurrentHashMap<Long, WebSocket>()
    private val client by lazy {
        NativeHttp.client.newBuilder().pingInterval(25, TimeUnit.SECONDS).build()
    }

    @JvmStatic
    fun open(id: Long, url: String) {
        val request = try {
            Request.Builder().url(url).build()
        } catch (e: Exception) {
            Native.wsEvent(id, 2, e.message ?: "bad url")
            return
        }
        val ws = client.newWebSocket(request, object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) = Native.wsEvent(id, 0, "")
            override fun onMessage(webSocket: WebSocket, text: String) = Native.wsEvent(id, 1, text)
            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
                webSocket.close(1000, null)
                Native.wsEvent(id, 2, "closed: $reason")
            }
            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) = Native.wsEvent(id, 2, "closed")
            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) =
                Native.wsEvent(id, 2, t.message ?: t.javaClass.simpleName)
        })
        sockets[id] = ws
    }

    @JvmStatic
    fun send(id: Long, text: String): Boolean = sockets[id]?.send(text) ?: false

    @JvmStatic
    fun close(id: Long) {
        sockets.remove(id)?.cancel()
    }
}
