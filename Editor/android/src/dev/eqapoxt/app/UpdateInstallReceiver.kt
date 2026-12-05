// SPDX-License-Identifier: GPL-2.0-or-later
package dev.eqapoxt.app

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.net.Uri

/** Non-exported; only the explicit mutable PendingIntent handed to PackageInstaller reaches here. */
class UpdateInstallReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != ACTION) return
        val session = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1)
        if (session < 0 || intent.data != identity(session)) return
        val offer = UpdateOffer(
            intent.getLongExtra("versionCode", 0), intent.getStringExtra("versionName") ?: return,
            intent.getStringExtra("channel") ?: return, intent.getLongExtra("size", 0),
            intent.getStringExtra("sha256") ?: return, intent.getStringExtra("url") ?: return)
        if (offer.versionCode <= 0 || offer.size <= 0) return
        Updates.installResult(context, session, offer,
            intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE),
            intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java))
    }

    companion object {
        private const val ACTION = "dev.eqapoxt.app.UPDATE_INSTALL_RESULT"
        private fun identity(session: Int): Uri = Uri.parse("eqapoxt-update:session/$session")
        internal fun callback(context: Context, session: Int, offer: UpdateOffer): Intent =
            Intent(context, UpdateInstallReceiver::class.java).setAction(ACTION).setData(identity(session))
                .putExtra("versionCode", offer.versionCode).putExtra("versionName", offer.versionName)
                .putExtra("channel", offer.channel).putExtra("size", offer.size)
                .putExtra("sha256", offer.sha256).putExtra("url", offer.url)
    }
}
