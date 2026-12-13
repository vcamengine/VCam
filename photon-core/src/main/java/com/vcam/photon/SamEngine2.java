package com.vcam.photon;

import android.util.Log;

import java.nio.ByteBuffer;

/**
 * Sam Engine 2 (app/src/main/cpp/samengine2.*): Vcam's own photo finishing, applied to the
 * rendered photo after VcamPlus's colours and Sam Engine's tone, right before the JPEG is
 * encoded. libvcamstack comes with the app module.
 * <p>
 * The engine separates the photo's luma into a base and a detail layer at a quarter of the size:
 * the base takes a gentle curve with a soft highlight knee, the detail gets a bounded gain, and
 * the chroma is smoothed where the photo is dark but left alone around skin. It adds no dynamic
 * range of its own, it keeps the one the burst already has.
 */
public final class SamEngine2 {
    private static final String TAG = "SamEngine2";

    /** Bumped whenever the pipeline changes; the photo's EXIF Software tag carries it. */
    public static final int VERSION = 1;

    /** The default strength the setting uses, in percent. */
    public static final int STRENGTH = 60;

    private static final boolean loaded;

    static {
        boolean ok;
        try {
            System.loadLibrary("vcamstack");
            ok = true;
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "libvcamstack is unavailable, photo kept as rendered", e);
            ok = false;
        }
        loaded = ok;
    }

    private SamEngine2() {}

    /**
     * Finishes a rendered photo in place.
     *
     * @param pixels RGBA_8888 direct buffer of the frame, no row padding
     * @return what the engine did, for the EXIF description, or null if it could not run
     */
    public static String process(ByteBuffer pixels, int width, int height) {
        if (!loaded) return null;
        try {
            return nativeProcess(pixels, width, height, STRENGTH);
        } catch (RuntimeException | UnsatisfiedLinkError e) {
            Log.w(TAG, "photo kept as rendered", e);
            return null;
        }
    }

    private static native String nativeProcess(
            ByteBuffer pixels, int width, int height, int strengthPercent);
}
