package dev.eqapoxt.spike

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.graphics.Typeface
import android.os.Bundle
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

class MainActivity : Activity() {
    private lateinit var controller: SpikeController
    private lateinit var status: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        controller = SpikeController.get(applicationContext)
        val pad = (16 * resources.displayMetrics.density).toInt()
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
        }
        fun button(label: String, action: () -> Unit) {
            column.addView(Button(this).apply {
                text = label
                isAllCaps = false
                setOnClickListener { action() }
            })
        }
        button("Shizuku permission") { controller.requestShizuku() }
        button("Start, helper plays") { controller.start(SpikeController.Mode.HELPER_PLAYS) }
        button("Start, app plays") { controller.start(SpikeController.Mode.APP_PLAYS) }
        button("Stop") { controller.stop() }
        button("Toggle low-pass") { controller.toggleEffect() }
        button("Latency test (microphone)") { controller.runLatencyTest() }
        button("Write report to Download") { controller.writeReport() }
        status = TextView(this).apply {
            setTextIsSelectable(true)
            typeface = Typeface.MONOSPACE
        }
        column.addView(status)
        setContentView(ScrollView(this).apply { addView(column) })
        requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO, Manifest.permission.POST_NOTIFICATIONS), 1)
        handle(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handle(intent)
    }

    override fun onStart() {
        super.onStart()
        controller.setListener { text -> runOnUiThread { status.text = text } }
    }

    override fun onStop() {
        controller.setListener(null)
        super.onStop()
    }

    private fun handle(intent: Intent?) {
        when (intent?.getStringExtra("action")) {
            "shizuku" -> controller.requestShizuku()
            "start_helper" -> controller.start(SpikeController.Mode.HELPER_PLAYS)
            "start_app" -> controller.start(SpikeController.Mode.APP_PLAYS)
            "stop" -> controller.stop()
            "effect" -> controller.toggleEffect()
            "latency" -> controller.runLatencyTest()
            "report" -> controller.writeReport()
        }
    }
}
