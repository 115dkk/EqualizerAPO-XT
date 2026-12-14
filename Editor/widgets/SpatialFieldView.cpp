/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SpatialFieldView.h"

#include <QEvent>
#include <QPainter>
#include <QTimer>
#include <QtMath>

#include <cmath>

#include "Editor/SkinManager.h"

namespace
{
	using eapo::ipc::spatial::ObjectView;
	using eapo::ipc::spatial::Snapshot;
	using eapo::ipc::spatial::State;

	// Thirty pictures a second follow a moving object without a visible
	// step; the engine publishes a hundred.
	constexpr int pollMs = 33;
	// The field's edge. The plan is a square, so the widget is one.
	constexpr int side = 176;

	// Full scale is 1 and -60 dB is 0, so a quiet object is still a mark.
	double levelOf(float peak)
	{
		if (!(peak > 0.0f))
			return 0.0;
		return qBound(0.0, (20.0 * std::log10(static_cast<double>(peak)) + 60.0) / 60.0, 1.0);
	}

	// The bed positions Windows names, in the order of their bits, under the
	// engine's channel names and the spellings a written layout may use.
	struct BedName
	{
		unsigned bit;
		const char* names[2];
	};
	constexpr BedName bedNames[] = {
		{ 1, { "L", "FL" } }, { 2, { "R", "FR" } }, { 3, { "C", "FC" } }, { 4, { "LFE", "LFE" } },
		{ 5, { "SL", "SL" } }, { 6, { "SR", "SR" } }, { 7, { "RL", "BL" } }, { 8, { "RR", "BR" } },
		{ 9, { "TFL", "TFL" } }, { 10, { "TFR", "TFR" } }, { 11, { "TRL", "TBL" } }, { 12, { "TRR", "TBR" } },
	};

	bool bedFeeds(uint32_t type, const QString& speaker)
	{
		for (const BedName& bed : bedNames)
		{
			if ((type & (1u << bed.bit)) == 0)
				continue;
			for (const char* name : bed.names)
				if (speaker.compare(QLatin1String(name), Qt::CaseInsensitive) == 0)
					return true;
		}
		return false;
	}
}

SpatialFieldView::SpatialFieldView(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("SpatialFieldView"));
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setFocusPolicy(Qt::NoFocus);
	timer = new QTimer(this);
	timer->setInterval(pollMs);
	connect(timer, &QTimer::timeout, this, &SpatialFieldView::poll);
}

QSize SpatialFieldView::sizeHint() const
{
	return QSize(side, side);
}

QSize SpatialFieldView::minimumSizeHint() const
{
	return sizeHint();
}

void SpatialFieldView::setSpeakers(const QList<LayoutSpeaker>& speakers)
{
	layout = speakers;
	update();
}

void SpatialFieldView::setEndpoint(const QString& endpointGuid)
{
	endpoint = endpointGuid;
	fixed = false;
	if (isVisible() && !endpoint.isEmpty())
	{
		poll();
		timer->start();
	}
	else
	{
		timer->stop();
		adopt(Snapshot(), false);
	}
}

void SpatialFieldView::setSnapshot(const Snapshot& snapshot)
{
	fixed = true;
	timer->stop();
	adopt(snapshot, true);
}

void SpatialFieldView::poll()
{
	if (fixed || endpoint.isEmpty())
		return;
	Snapshot read;
	const eapo::ipc::spatial::Reader reader(endpoint.toStdWString().c_str());
	const bool present = reader.read(read);
	adopt(present ? read : Snapshot(), present);
}

void SpatialFieldView::adopt(const Snapshot& snapshot, bool present)
{
	// The status line names the state and the two counts; anything else
	// that changed is only a picture.
	auto movingCount = [](const Snapshot& value) {
		uint32_t moving = 0;
		for (uint32_t i = 0; i < qMin(value.objectCount, eapo::ipc::spatial::maxObjects); ++i)
			moving += value.objects[i].type == 1 ? 1 : 0;
		return moving;
	};
	const bool status = present != hasPublication || snapshot.state != current.state
		|| snapshot.totalObjects != current.totalObjects || movingCount(snapshot) != movingCount(current);
	current = snapshot;
	hasPublication = present;
	update();
	if (status)
		emit statusChanged();
}

SpatialFieldState SpatialFieldView::buildState() const
{
	SpatialFieldState state;
	state.rect = rect();
	state.enabled = isEnabled();
	state.live = hasPublication && current.state == State::Receiving;

	const uint32_t count = qMin(current.objectCount, eapo::ipc::spatial::maxObjects);
	for (const LayoutSpeaker& speaker : layout)
	{
		SpatialFieldState::Speaker out;
		out.name = speaker.name;
		out.lfe = speaker.lfe;
		const double azimuth = qDegreesToRadians(speaker.azimuth);
		const double elevation = qDegreesToRadians(speaker.elevation);
		// Speakers stand on the circle whatever their height: the plan shows
		// direction, and the height is a separate cue.
		out.plan = QPointF(std::sin(azimuth), std::cos(azimuth));
		out.height = std::sin(elevation);
		if (state.live)
		{
			for (uint32_t i = 0; i < count; ++i)
			{
				const ObjectView& object = current.objects[i];
				if (object.type != 1 && bedFeeds(object.type, speaker.name))
					out.level = qMax(out.level, levelOf(object.peak));
			}
		}
		state.speakers.append(out);
	}

	if (state.live)
	{
		int number = 0;
		for (uint32_t i = 0; i < count; ++i)
		{
			const ObjectView& object = current.objects[i];
			if (object.type != 1)
				continue;
			SpatialFieldState::Object out;
			out.number = ++number;
			// Windows' front is -z. Distance is not drawn: an object beyond
			// the listening circle stands on it.
			QPointF plan(object.x, -object.z);
			const double length = std::hypot(plan.x(), plan.y());
			if (length > 1.0)
				plan /= length;
			out.plan = plan;
			out.height = qBound(-1.0, static_cast<double>(object.y), 1.0);
			out.level = levelOf(object.peak);
			state.objects.append(out);
		}
	}
	return state;
}

void SpatialFieldView::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	SkinManager::instance()->paintSpatialField(painter, buildState());
}

void SpatialFieldView::showEvent(QShowEvent* event)
{
	QWidget::showEvent(event);
	if (!fixed && !endpoint.isEmpty())
	{
		poll();
		timer->start();
	}
}

void SpatialFieldView::hideEvent(QHideEvent* event)
{
	// A folded card or a hidden window reads nothing.
	timer->stop();
	QWidget::hideEvent(event);
}

void SpatialFieldView::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::EnabledChange)
		update();
}
