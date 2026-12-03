// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.qtproject.qt.android.bindings.QtApplication

/** Runs before QtActivity loads the Editor library, and for service/tile-only starts. */
class ProcessingApplication : QtApplication() {
    override fun onCreate() {
        super.onCreate()
        Processing.initialize(this)
    }
}
