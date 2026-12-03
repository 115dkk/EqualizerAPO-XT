// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.os.Handler
import android.os.Looper
import android.service.quicksettings.Tile
import android.service.quicksettings.TileService

class ProcessingTile : TileService() {
    private val main = Handler(Looper.getMainLooper())
    private val changed: () -> Unit = { main.post { update() } }

    override fun onStartListening() {
        super.onStartListening()
        ProcessingState.addListener(changed)
    }

    override fun onStopListening() {
        ProcessingState.removeListener(changed)
        super.onStopListening()
    }

    override fun onDestroy() {
        ProcessingState.removeListener(changed)
        super.onDestroy()
    }

    override fun onClick() {
        super.onClick()
        if (ProcessingState.state == ProcessingStatus.On || ProcessingState.state == ProcessingStatus.Starting)
            Processing.stop(this)
        else Processing.start(this)
        update()
    }

    private fun update() {
        qsTile?.apply {
            label = getString(R.string.processing_title)
            subtitle = Processing.stateText(this@ProcessingTile)
            state = if (ProcessingState.state == ProcessingStatus.On) Tile.STATE_ACTIVE else Tile.STATE_INACTIVE
            updateTile()
        }
    }
}
