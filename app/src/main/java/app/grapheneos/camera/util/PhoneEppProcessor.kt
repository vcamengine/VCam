package app.grapheneos.camera.util

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.Log
import androidxc.exifinterface.media.ExifInterface
import com.vcam.phoneepp.PhoneEpp
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer

/**
 * Runs PhoneE++ (engine/phoneepp) on the JPEG CameraX returned: decode, finish in place through
 * the native engine, encode at a quality that does not throw away the texture the engine just
 * kept, and put the original EXIF back. Only the camera's own JPEG goes through here; photos that
 * Gece/PhotoFoto and Vizör render themselves already have their pipeline.
 */
object PhoneEppProcessor {
    private const val TAG = "PhoneEpp"

    class Result(val jpeg: ByteArray, val note: String)

    fun finish(jpeg: ByteArray, quality: Int): Result? {
        if (!PhoneEpp.isAvailable) return null
        val options = BitmapFactory.Options().apply {
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        val bitmap = try {
            BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size, options)
        } catch (e: OutOfMemoryError) {
            Log.w(TAG, "no memory to decode a ${jpeg.size / 1024} KiB JPEG", e)
            null
        } ?: return null
        try {
            val width = bitmap.width
            val height = bitmap.height
            val stride = width * 4
            // ARGB_8888 pixels come out as RGBA bytes, which is what bgra = false asks for
            val pixels = ByteBuffer.allocateDirect(stride * height)
            bitmap.copyPixelsToBuffer(pixels)
            val report = IntArray(7)
            if (!PhoneEpp.finish(pixels, width, height, stride, bgra = false, report = report)) {
                return null
            }
            pixels.rewind()
            bitmap.copyPixelsFromBuffer(pixels)

            val encoded = ByteArrayOutputStream(jpeg.size / 2)
            if (!bitmap.compress(Bitmap.CompressFormat.JPEG, quality.coerceAtLeast(95), encoded)) {
                return null
            }
            val withExif = putExifBack(jpeg, encoded.toByteArray()) ?: encoded.toByteArray()
            val note = "PhoneEpp=v${PhoneEpp.VERSION} ${PhoneEpp.STRENGTH}, " +
                    "skin ${report[4]}/1000, ${report[6]} ms"
            return Result(withExif, note)
        } catch (e: RuntimeException) {
            Log.w(TAG, "photo kept as captured", e)
            return null
        } finally {
            bitmap.recycle()
        }
    }

    /** Copies the camera's EXIF onto the re-encoded JPEG, orientation and location included. */
    private fun putExifBack(source: ByteArray, target: ByteArray): ByteArray? = try {
        val exif = ExifInterface(ByteArrayInputStream(source))
        val out = ByteArrayOutputStream(target.size + 64 * 1024)
        exif.saveAttributes(ByteArrayInputStream(target), out)
        out.toByteArray()
    } catch (e: Exception) {
        Log.w(TAG, "EXIF could not be carried over", e)
        null
    }
}
