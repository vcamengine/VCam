package com.vcam.phoneepp

import android.util.Log
import java.nio.ByteBuffer

/**
 * PhoneE++ (engine/phoneepp): the from-scratch finishing engine. No Photon, no OpenCV.
 *
 * A caller hands over BGRA_8888 direct buffers that point at locked camera memory, so nothing is
 * copied on the way in. [merge] aligns the frames to the first one and rejects moving pixels;
 * [finish] does tone, texture and skin. Both work in place.
 */
object PhoneEpp {
    private const val TAG = "PhoneEpp"

    /** Bumped whenever the pipeline changes. */
    const val VERSION = 1

    /** Finishing strength in percent, the reference look. */
    const val STRENGTH = 60

    /** The alignment search radius in full resolution pixels. */
    const val MAX_SHIFT = 32

    private val loaded: Boolean = try {
        System.loadLibrary("vcamstack")
        true
    } catch (e: UnsatisfiedLinkError) {
        Log.w(TAG, "libvcamstack is unavailable", e)
        false
    }

    /**
     * Shift of [frame] against [reference], filled into [outShift] as dx, dy in pixels.
     * @return whether the frames could be compared
     */
    fun align(
        reference: ByteBuffer, referenceStride: Int,
        frame: ByteBuffer, frameStride: Int,
        width: Int, height: Int, maxShift: Int = MAX_SHIFT,
        outShift: IntArray,
    ): Boolean {
        if (!loaded) return false
        return nativeAlign(
            reference, referenceStride, frame, frameStride, width, height, maxShift, outShift
        )
    }

    /**
     * Aligns and merges [frames] into [out].
     * @param report frames, dx, dy, noise in tenths, skin in per mille, merge ms, finish ms
     */
    fun merge(
        frames: Array<ByteBuffer>, strides: IntArray,
        width: Int, height: Int,
        out: ByteBuffer, outStride: Int,
        strength: Int = STRENGTH, maxShift: Int = MAX_SHIFT,
        report: IntArray,
    ): Boolean {
        if (!loaded) return false
        return nativeMerge(
            frames, strides, width, height, out, outStride, strength, maxShift, report
        )
    }

    /** Finishes a merged photo in place. [report] as in [merge]. */
    fun finish(
        pixels: ByteBuffer, width: Int, height: Int, stride: Int,
        strength: Int = STRENGTH, bgra: Boolean = true, report: IntArray,
    ): Boolean {
        if (!loaded) return false
        return nativeFinish(pixels, width, height, stride, strength, bgra, report)
    }

    /** Whether libvcamstack loaded, so the engine can run at all. */
    val isAvailable: Boolean
        get() = loaded

    private external fun nativeAlign(
        reference: ByteBuffer, referenceStride: Int,
        frame: ByteBuffer, frameStride: Int,
        width: Int, height: Int, maxShift: Int, outShift: IntArray,
    ): Boolean

    private external fun nativeMerge(
        frames: Array<ByteBuffer>, strides: IntArray,
        width: Int, height: Int,
        out: ByteBuffer, outStride: Int,
        strength: Int, maxShift: Int, report: IntArray,
    ): Boolean

    private external fun nativeFinish(
        pixels: ByteBuffer, width: Int, height: Int, stride: Int,
        strength: Int, bgra: Boolean, report: IntArray,
    ): Boolean
}
