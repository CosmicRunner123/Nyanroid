package dev.nyanroid

import android.annotation.TargetApi
import android.content.Context
import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.Choreographer
import android.view.Display

/**
 * Tells the engine when the display's refreshes are ([NativeBridge.vsync]), so that each picture is drawn for the one it
 * will be shown at. The refreshes come evenly, so a few in a row are looked at every fifth of a second, not every one:
 * enough to follow a display that changes its rate (which the display's listener also tells at once). UI thread.
 */
class VsyncWatch(private val context: Context, private val display: () -> Display?) {
    private val handler = Handler(Looper.getMainLooper())
    private var running = false
    private var left = 0  // callbacks still to come in this run
    private val source: Source = if (Build.VERSION.SDK_INT >= 33) TimelineSource() else FrameSource()

    fun start() {
        if (running) return
        running = true
        context.getSystemService(DisplayManager::class.java)?.registerDisplayListener(displays, handler)
        look()
    }

    fun stop() {
        if (!running) return
        running = false
        context.getSystemService(DisplayManager::class.java)?.unregisterDisplayListener(displays)
        handler.removeCallbacks(again)
        source.cancel()
        left = 0
        NativeBridge.vsync(0, 0, 0)
    }

    private val again = Runnable { look() }

    private val displays = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) {}
        override fun onDisplayRemoved(displayId: Int) {}
        override fun onDisplayChanged(displayId: Int) {
            if (running && displayId == display()?.displayId) look()
        }
    }

    private fun look() {
        handler.removeCallbacks(again)
        val waiting = left > 0
        left = LOOKS
        if (!waiting) source.post()
    }

    private fun seen(refresh: Long, spacing: Long, compose: Long) {
        if (!running) return
        NativeBridge.vsync(refresh, spacing, compose)
        if (--left > 0) source.post() else handler.postDelayed(again, REST_MS)
    }

    private interface Source {
        fun post()
        fun cancel()
    }

    /** Android 13+: the system says when what is drawn for a frame will be on the display, and by when it must be done. */
    @TargetApi(33)
    private inner class TimelineSource : Source, Choreographer.VsyncCallback {
        override fun post() = Choreographer.getInstance().postVsyncCallback(this)
        override fun cancel() = Choreographer.getInstance().removeVsyncCallback(this)
        override fun onVsync(data: Choreographer.FrameData) {
            val frame = data.preferredFrameTimeline
            val next = data.frameTimelines.map { it.expectedPresentationTimeNanos }
                .filter { it > frame.expectedPresentationTimeNanos }.minOrNull()
            seen(frame.expectedPresentationTimeNanos,
                next?.let { it - frame.expectedPresentationTimeNanos } ?: 0,
                frame.expectedPresentationTimeNanos - frame.deadlineNanos)
        }
    }

    /** Before that: the frame's time is the refresh's plus the display's own offset for apps. */
    private inner class FrameSource : Source, Choreographer.FrameCallback {
        override fun post() = Choreographer.getInstance().postFrameCallback(this)
        override fun cancel() = Choreographer.getInstance().removeFrameCallback(this)
        override fun doFrame(frameTimeNanos: Long) {
            val d = display()
            seen(frameTimeNanos - (d?.appVsyncOffsetNanos ?: 0), 0, d?.presentationDeadlineNanos ?: 0)
        }
    }

    private companion object {
        const val LOOKS = 4       // three distances: two that agree give the period
        const val REST_MS = 200L
    }
}
