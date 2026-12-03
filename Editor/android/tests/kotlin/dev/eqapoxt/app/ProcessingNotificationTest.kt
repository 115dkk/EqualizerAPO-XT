// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import org.junit.Assert.*
import org.junit.Test

class ProcessingNotificationTest {
    @Test fun onlyALiveForegroundServiceRestoresADismissedNotification() {
        assertTrue(shouldRestoreProcessingNotification(foreground = true, destroyed = false))
        assertFalse(shouldRestoreProcessingNotification(foreground = false, destroyed = false))
        assertFalse(shouldRestoreProcessingNotification(foreground = true, destroyed = true))
        assertFalse(shouldRestoreProcessingNotification(foreground = false, destroyed = true))
    }

    @Test fun repeatedDismissalsRestoreButAQueuedDismissalAfterStopDoesNot() {
        repeat(3) { assertTrue(shouldRestoreProcessingNotification(foreground = true, destroyed = false)) }
        assertFalse(shouldRestoreProcessingNotification(foreground = false, destroyed = false))
        assertFalse(shouldRestoreProcessingNotification(foreground = true, destroyed = true))
    }
}
