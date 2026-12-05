/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneShotsUpdates.h"

#include <QCoreApplication>

PhoneShotsUpdates* PhoneShotsUpdates::stageForGallery()
{
	static PhoneShotsUpdates* updates = [] {
		auto* made = new PhoneShotsUpdates(qApp);
		made->stage(State::UpToDate);
		setAppUpdatesForPreview(made);
		return made;
	}();
	return updates;
}

void PhoneShotsUpdates::stage(State state)
{
	Status next;
	next.state = state;
	next.installed = QStringLiteral("2.97.0-beta.1449");
	next.autoCheck = current.autoCheck;
	// A fixed time, so the up-to-date scene reads the same in every run.
	next.lastCheck = QDateTime(QDate(2026, 12, 5), QTime(8, 40));
	const bool offered = state == State::Available || state == State::Downloading || state == State::Ready
		|| state == State::NeedsPermission || state == State::Installing;
	if (offered)
	{
		next.offer = QStringLiteral("2.97.0-beta.1460");
		next.channel = QStringLiteral("beta");
		next.size = 138972426;
	}
	if (state == State::Downloading)
		next.done = 62537591;
	if (state == State::Failed)
		next.reason = QStringLiteral("network");
	current = next;
	emit changed();
}

void PhoneShotsUpdates::setAutoCheck(bool on)
{
	current.autoCheck = on;
	emit changed();
}
