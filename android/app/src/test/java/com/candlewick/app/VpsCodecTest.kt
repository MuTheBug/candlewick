package com.candlewick.app

import com.candlewick.app.core.PinnedTrust
import com.candlewick.app.core.SyncCodec
import com.candlewick.app.core.VpsConfig
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import androidx.test.ext.junit.runners.AndroidJUnit4
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The pairing code and the server's sync format, without a server (Robolectric for org.json). */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [35])
class VpsCodecTest {
    private val token = "A".repeat(42) + "w"
    private val pin = "b".repeat(42) + "Q"

    @Test
    fun pairing_codes() {
        val c = VpsConfig.parse("candlewick://pair?host=203.0.113.7&port=8443&token=$token&pin=$pin")
        assertNotNull(c)
        assertEquals("203.0.113.7", c!!.host)
        assertEquals(8443, c.port)
        assertEquals("https://203.0.113.7:8443", c.base)
        assertEquals("203.0.113.7", c.label)
        // Copied from a terminal: surrounding text and a line break in the middle.
        val wrapped = "Code:\n candlewick://pair?host=vps.example.com&port=9443&tok\nen=$token&pin=$pin \n"
        val w = VpsConfig.parse(wrapped)
        assertEquals("vps.example.com", w?.host)
        assertEquals("vps.example.com:9443", w?.label)
        // IPv6, URL-encoded as the server writes it.
        val v6 = VpsConfig.parse("candlewick://pair?host=2001%3Adb8%3A%3A1&port=8443&token=$token&pin=$pin")
        assertEquals("2001:db8::1", v6?.host)
        assertEquals("https://[2001:db8::1]:8443", v6?.base)
        // Not codes.
        assertNull(VpsConfig.parse("https://example.com"))
        assertNull(VpsConfig.parse("candlewick://pair?host=x&port=8443&token=short&pin=$pin"))
        assertNull(VpsConfig.parse("candlewick://pair?host=x&port=8443&token=$token"))
        assertNull(VpsConfig.parse("candlewick://pair?host=x&port=99999&token=$token&pin=$pin"))
        assertNull(VpsConfig.parse("candlewick://pair?host=x&port=abc&token=$token&pin=$pin"))
        assertNull(VpsConfig.parse("candlewick://pair?host=a%2Fb&port=8443&token=$token&pin=$pin"))
        assertEquals("1.2.3.4", VpsConfig.cleanHost(" https://1.2.3.4/ "))
        assertEquals("::1", VpsConfig.cleanHost("[::1]"))
        assertNull(VpsConfig.cleanHost("a b"))
    }

    @Test
    fun key_pin_is_sha256_base64url() {
        // SHA-256("abc") from FIPS 180-2, in base64url without padding.
        assertEquals("ungWv48Bz-pBQUDeXa4iI7ADYaOWF3qctBD_YfIAFa0", PinnedTrust.pinOf("abc".toByteArray()))
    }

    private fun sync(meta: String, state: String?, header: String?, kind: Int, base: Long, count: Int, payload: ByteArray): ByteArray {
        val out = ByteArrayOutputStream()
        fun u32(v: Int) = out.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(v).array())
        fun text(s: String?) {
            val b = s?.toByteArray() ?: ByteArray(0)
            u32(b.size)
            out.write(b)
        }
        out.write("CWS2".toByteArray())
        text(meta)
        text(state)
        text(header)
        out.write(kind)
        out.write(ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).putLong(base).array())
        u32(count)
        out.write(payload)
        return out.toByteArray()
    }

    private fun doubles(vararg v: Double): ByteArray {
        val b = ByteBuffer.allocate(v.size * 8).order(ByteOrder.LITTLE_ENDIAN)
        v.forEach { b.putDouble(it) }
        return b.array()
    }

    @Test
    fun whole_frames_and_changes() {
        val frame = doubleArrayOf(1.0, 2.0, Double.NaN, 4.0, 5.0)
        val full = SyncCodec.parse(sync("""{"stateHash":"h1","chartVersion":7}""", """{"ready":true}""", """{"n":5}""", 1, 0, 5,
            doubles(*frame)))
        assertEquals("h1", full.meta.getString("stateHash"))
        assertEquals("""{"ready":true}""", full.state)
        val got = SyncCodec.chart(full, null)!!
        assertEquals(5, got.size)
        assertTrue(got[2].isNaN())

        // Changes: copy 3 from 0, two new values, copy 1 from 4.
        val ops = ByteBuffer.allocate(4 + 9 + 5 + 16 + 9).order(ByteOrder.LITTLE_ENDIAN)
        ops.putInt(3)
        ops.put(0).putInt(3).putInt(0)
        ops.put(1).putInt(2).putDouble(40.0).putDouble(41.0)
        ops.put(0).putInt(1).putInt(4)
        val delta = SyncCodec.parse(sync("""{"chartVersion":8}""", null, """{"n":6}""", 2, 7, 6, ops.array()))
        assertNull(delta.state)
        val next = SyncCodec.chart(delta, got)!!
        assertArrayEquals(doubleArrayOf(1.0, 2.0, Double.NaN, 40.0, 41.0, 5.0).map { it.toRawBits() }.toLongArray(),
            next.map { it.toRawBits() }.toLongArray())

        // No chart at all.
        val none = SyncCodec.parse(sync("{}", null, null, 0, 0, 0, ByteArray(0)))
        assertNull(SyncCodec.chart(none, got))
    }

    @Test
    fun broken_answers_are_refused() {
        fun fails(block: () -> Unit) = assertTrue(runCatching(block).isFailure)
        fails { SyncCodec.parse("nope".toByteArray()) }
        fails { SyncCodec.parse(sync("{}", null, null, 1, 0, 3, doubles(1.0)).copyOf(20)) }
        // A copy reaching past the old frame.
        val ops = ByteBuffer.allocate(4 + 9).order(ByteOrder.LITTLE_ENDIAN).putInt(1).put(0).putInt(4).putInt(2).array()
        val r = SyncCodec.parse(sync("{}", null, "{}", 2, 1, 4, ops))
        fails { SyncCodec.chart(r, doubleArrayOf(1.0, 2.0, 3.0, 4.0)) }
        // Changes without the frame they apply to.
        fails { SyncCodec.chart(SyncCodec.parse(sync("{}", null, "{}", 2, 1, 0, ByteBuffer.allocate(4).array())), null) }
        // A whole frame of the wrong length.
        fails { SyncCodec.chart(SyncCodec.parse(sync("{}", null, "{}", 1, 0, 3, doubles(1.0, 2.0))), null) }
    }
}
