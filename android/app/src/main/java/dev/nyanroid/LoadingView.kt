package dev.nyanroid

import android.content.Context
import android.graphics.Color
import android.util.TypedValue
import android.view.Gravity
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView

/**
 * Says a game is opening: its name, a spinner and "Opening...", on black. The library shows it from
 * the tap, and the game's screen shows the same one until the engine has drawn its first picture,
 * so the two look like one. It takes every touch while it shows.
 */
class LoadingView(context: Context, title: String) : LinearLayout(context) {
    init {
        orientation = VERTICAL
        gravity = Gravity.CENTER
        setBackgroundColor(Color.BLACK)
        isClickable = true
        val dp = resources.displayMetrics.density
        val pad = (24 * dp).toInt()
        setPadding(pad, pad, pad, pad)
        if (title.isNotEmpty()) {
            addView(TextView(context).apply {
                text = title
                gravity = Gravity.CENTER
                setTextColor(Color.WHITE)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 22f)
                setPadding(0, 0, 0, pad)
            })
        }
        addView(ProgressBar(context).apply { isIndeterminate = true })
        addView(TextView(context).apply {
            text = "Opening\u2026"
            gravity = Gravity.CENTER
            setTextColor(Color.LTGRAY)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            setPadding(0, pad / 2, 0, 0)
        })
    }
}
