package com.candlewick.app.core

import okhttp3.Call
import okhttp3.Callback
import okhttp3.Dispatcher
import okhttp3.MediaType.Companion.toMediaTypeOrNull
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import java.io.IOException
import java.util.concurrent.CompletableFuture
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.TimeUnit
import java.util.concurrent.TimeoutException
import java.util.concurrent.atomic.AtomicLong

/**
 * HTTP for the C++ core (net/http.hpp on Android). The native side starts a
 * call, then polls it so it can cancel the transfer at any time.
 */
object NativeHttp {
    val client: OkHttpClient by lazy {
        OkHttpClient.Builder()
            .connectTimeout(10, TimeUnit.SECONDS)
            .readTimeout(0, TimeUnit.SECONDS)  // the per-call timeout below covers it
            .retryOnConnectionFailure(true)
            // The core limits itself; the first run of the order-flow book fetches many small files from one host.
            .dispatcher(Dispatcher().apply { maxRequestsPerHost = 16 })
            .build()
    }

    private val calls = ConcurrentHashMap<Long, Pair<Call, CompletableFuture<Array<String>>>>()
    private val nextId = AtomicLong(1)

    @JvmStatic
    fun start(method: String, url: String, headers: Array<String>, body: String?, timeoutSec: Int): Long {
        val id = nextId.getAndIncrement()
        val future = CompletableFuture<Array<String>>()
        val call = try {
            val b = Request.Builder().url(url)
            var contentType = "application/json"
            for (h in headers) {
                val i = h.indexOf(':')
                if (i <= 0) continue
                val name = h.substring(0, i).trim()
                val value = h.substring(i + 1).trim()
                if (name.equals("Content-Type", ignoreCase = true)) contentType = value
                b.header(name, value)
            }
            b.header("User-Agent", "candlewick-android/0.1")
            val reqBody = body?.toRequestBody(contentType.toMediaTypeOrNull())
            when (method) {
                "GET" -> b.get()
                else -> b.method(method, reqBody ?: ByteArray(0).toRequestBody(null))
            }
            client.newBuilder().callTimeout(timeoutSec.toLong().coerceAtLeast(1), TimeUnit.SECONDS).build().newCall(b.build())
        } catch (e: Exception) {
            future.complete(arrayOf("0", "", e.message ?: "bad request"))
            calls[id] = Pair(DummyCall, future)
            return id
        }
        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                future.complete(arrayOf("0", "", e.message ?: e.javaClass.simpleName))
            }

            override fun onResponse(call: Call, response: Response) {
                response.use {
                    val text = try {
                        // A zip file travels as one character per byte (http_android.cpp turns it back into bytes).
                        if (call.request().url.encodedPath.endsWith(".zip")) String(it.body?.bytes() ?: ByteArray(0), Charsets.ISO_8859_1)
                        else it.body?.string() ?: ""
                    } catch (e: IOException) {
                        future.complete(arrayOf(it.code.toString(), "", e.message ?: "read failed"))
                        return
                    }
                    future.complete(arrayOf(it.code.toString(), text, ""))
                }
            }
        })
        calls[id] = Pair(call, future)
        return id
    }

    /** The result [status, body, error] when done, or null after waiting `waitMs`. */
    @JvmStatic
    fun poll(id: Long, waitMs: Int): Array<String>? {
        val entry = calls[id] ?: return arrayOf("0", "", "unknown request")
        return try {
            val r = entry.second.get(waitMs.toLong(), TimeUnit.MILLISECONDS)
            calls.remove(id)
            r
        } catch (e: TimeoutException) {
            null
        } catch (e: Exception) {
            calls.remove(id)
            arrayOf("0", "", e.message ?: "failed")
        }
    }

    @JvmStatic
    fun cancel(id: Long) {
        calls.remove(id)?.first?.cancel()
    }

    private object DummyCall : Call {
        override fun cancel() {}
        override fun clone(): Call = this
        override fun enqueue(responseCallback: Callback) {}
        override fun execute(): Response = throw IOException("no call")
        override fun isCanceled() = true
        override fun isExecuted() = true
        override fun request(): Request = Request.Builder().url("http://localhost/").build()
        override fun timeout() = okio.Timeout.NONE
    }
}
