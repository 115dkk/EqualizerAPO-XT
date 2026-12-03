/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ProcessingControl.h"

#include <QTimer>

#ifdef Q_OS_ANDROID
#include "AndroidProcessingControl.h"
#endif

ProcessingControl::State PreviewProcessingControl::state() const
{
	return current;
}

QString PreviewProcessingControl::detail() const
{
	return current == State::Failed ? failure : QString();
}

void PreviewProcessingControl::start()
{
	if (current == State::On || current == State::Starting)
		return;
	setState(State::Starting);
	QTimer::singleShot(400, this, [this]() {
		if (current == State::Starting)
			setState(State::On);
	});
}

void PreviewProcessingControl::stop()
{
	setState(State::Off);
}

void PreviewProcessingControl::requestPermission()
{
	if (current == State::ShizukuPermissionNeeded)
		setState(State::Off);
}

void PreviewProcessingControl::setState(State state, const QString& detail)
{
	if (current == state && failure == detail)
		return;
	current = state;
	failure = detail;
	emit changed();
}

ProcessingControl::State UnavailableProcessingControl::state() const
{
	return State::Off;
}

QString UnavailableProcessingControl::detail() const
{
	return QString();
}

void UnavailableProcessingControl::start()
{
}

void UnavailableProcessingControl::stop()
{
}

void UnavailableProcessingControl::requestPermission()
{
}

ProcessingControl* createProcessingControl(QObject* parent)
{
#ifdef EAPO_HOST_PREVIEW
	return new PreviewProcessingControl(parent);
#elif defined(Q_OS_ANDROID)
	return new AndroidProcessingControl(parent);
#else
	return new UnavailableProcessingControl(parent);
#endif
}
