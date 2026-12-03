// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.app.Application
import org.qtproject.qt.android.bindings.QtApplication

/** Qt may exit the UI process; only :processing owns the session and Shizuku binder. */
class ProcessingApplication : QtApplication() {
    override fun onCreate() {
        super.onCreate()
        if (Application.getProcessName() == "$packageName:processing") Processing.initialize(this)
        else ProcessingClient.initialize(this)
    }
}
