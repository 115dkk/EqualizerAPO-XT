/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchScenes.h"

#include <cmath>

#include <QCoreApplication>
#include <QLocale>

namespace
{
QString benchText(const char* text)
{
	return QCoreApplication::translate("Bench", text);
}

DevicePanelState::Line line(DevicePanelState::LineKind kind, const QString& text)
{
	DevicePanelState::Line l;
	l.kind = kind;
	l.text = text;
	return l;
}

BenchReadout readout(const QString& label, const QString& value, const QString& unit, const QString& extra = QString())
{
	BenchReadout r;
	r.label = label;
	r.value = value;
	r.unit = unit;
	r.extra = extra;
	return r;
}

// A figure the run has not produced yet.
QString pending()
{
	return QString(QChar(0x2013));
}

void appendClipping(DevicePanelState& state, const BenchFigures& figures)
{
	const double over = std::ceil(figures.peakDb * 10.0) / 10.0;
	state.lines.append(line(DevicePanelState::LineKind::Body,
		benchText("%1 samples went over full scale. The loudest reached %2 dB.")
		.arg(BenchScenes::count(figures.clipped), QStringLiteral("+") + BenchScenes::number(figures.peakDb))));
	state.lines.append(line(DevicePanelState::LineKind::Action,
		benchText("Lower the preamp by %1 dB or more.").arg(BenchScenes::number(qMax(0.1, over)))));
}
}

QString BenchScenes::number(double value, int decimals)
{
	return QLocale().toString(value, 'f', decimals);
}

QString BenchScenes::count(qint64 value)
{
	return QLocale().toString(value);
}

QString BenchScenes::limitText(double limitMs)
{
	const double rounded = std::round(limitMs * 10.0) / 10.0;
	return number(rounded, rounded == std::floor(rounded) ? 0 : 1);
}

BenchSubject BenchScenes::subject(const QString& config, const QString& connection, const QString& device, unsigned sampleRate,
	unsigned channels, unsigned bufferFrames)
{
	BenchSubject s;
	s.config = config;
	s.connection = connection;
	s.device = device;
	const double bufferMs = sampleRate != 0 ? bufferFrames * 1000.0 / sampleRate : 0.0;
	s.facts = benchText("%1 Hz, %2 channels, buffers of %3 samples (%4 ms)")
		.arg(QString::number(sampleRate), QString::number(channels), QString::number(bufferFrames), limitText(bufferMs));
	return s;
}

BenchChartState BenchScenes::chart(const QVector<float>& slotMs, bool running, double limitMs, double seconds)
{
	BenchChartState c;
	c.slotMs = slotMs;
	c.running = running;
	c.budgetMs = limitMs;
	c.seconds = seconds;
	c.slotCount = qMax(1, int(std::lround(seconds * 10.0)));
	c.caption = benchText("Time per buffer");
	c.limitLabel = benchText("limit %1 ms").arg(limitText(limitMs));
	c.unitLabel = QStringLiteral("ms");
	c.secondsLabel = QStringLiteral("s");
	return c;
}

QVector<BenchReadout> BenchScenes::readouts(const BenchFigures& figures)
{
	const bool any = figures.buffers > 0;
	const QString ms = QStringLiteral("ms");
	QVector<BenchReadout> list;
	list.append(readout(benchText("Average time"), any ? number(figures.meanMs) : pending(), ms));
	list.append(readout(benchText("Slowest time"), any ? number(figures.slowestMs) : pending(), ms));
	list.append(readout(benchText("CPU, one core"), any ? number(figures.cpuPercent) : pending(), QStringLiteral("%")));
	list.append(readout(benchText("Peak memory"), figures.ended ? count(qint64(std::llround(figures.memoryMb))) : pending(),
		QStringLiteral("MB")));
	const double delayMs = figures.sampleRate > 0.0 ? figures.delaySamples * 1000.0 / figures.sampleRate : 0.0;
	list.append(readout(benchText("Delay"), figures.ended ? number(delayMs) : pending(), ms,
		figures.ended ? benchText("%1 samples").arg(count(figures.delaySamples)) : QString()));
	QString peak = pending();
	if (figures.ended && figures.hasPeak)
		peak = (figures.peakDb > 0.0 ? QStringLiteral("+") : QString()) + number(figures.peakDb);
	list.append(readout(benchText("Peak output"), peak, QStringLiteral("dB")));
	return list;
}

QString BenchScenes::loadingText()
{
	return benchText("Loading the configuration");
}

QString BenchScenes::progressText(double doneSeconds, double seconds)
{
	const int percent = seconds > 0.0 ? qBound(0, int(doneSeconds * 100.0 / seconds), 100) : 0;
	return benchText("%1% (%2 s : %3 s)")
		.arg(QString::number(percent), QString::number(int(doneSeconds)), limitText(seconds));
}

QString BenchScenes::responseProgressText(double fraction)
{
	return benchText("Measuring the impulse response, %1%").arg(QString::number(qBound(0, int(fraction * 100.0), 100)));
}

DevicePanelState BenchScenes::verdict(const BenchFigures& figures, bool dropouts, bool tight, bool clipping)
{
	DevicePanelState state;
	const QString limit = limitText(figures.limitMs);
	if (dropouts)
	{
		state.tone = DeviceReport::Dead;
		state.title = benchText("The sound drops out");
		state.lines.append(line(DevicePanelState::LineKind::Body,
			benchText("%1 of %2 buffers went over the limit of %3ms.")
			.arg(count(figures.buffersOver), count(figures.buffers), limit)));
		// A larger buffer is advice only where the user chooses the buffer:
		// an endpoint's is Windows' own.
		state.lines.append(line(DevicePanelState::LineKind::Action, figures.asio
			? benchText("Choose a larger ASIO buffer in the application, or remove the filters that take long to process.")
			: benchText("Remove the filters that take long to process, or replace them with lighter ones.")));
		if (clipping)
			appendClipping(state, figures);
		return state;
	}
	if (tight)
	{
		state.tone = DeviceReport::Degraded;
		state.title = benchText("It plays, with little time to spare");
		state.lines.append(line(DevicePanelState::LineKind::Body,
			benchText("It barely fits within the limit of %1ms. In real playback the sound may drop out.").arg(limit)));
		if (clipping)
			appendClipping(state, figures);
		return state;
	}
	if (clipping)
	{
		state.tone = DeviceReport::Degraded;
		state.title = benchText("It plays without dropouts, but the output clips");
		appendClipping(state, figures);
		return state;
	}
	state.tone = DeviceReport::Alive;
	state.title = benchText("This configuration plays without dropouts");
	state.lines.append(line(DevicePanelState::LineKind::Body, benchText("It fits well within the limit of %1ms.").arg(limit)));
	return state;
}

DevicePanelState BenchScenes::stopped(const BenchFigures& figures)
{
	DevicePanelState state;
	state.tone = DeviceReport::Unchecked;
	state.title = benchText("Stopped at %1 of %2 seconds, so there is no verdict")
		.arg(QString::number(int(figures.measuredSeconds)), limitText(figures.seconds));
	return state;
}

DevicePanelState BenchScenes::unreadable(const QString& systemText)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = benchText("The configuration could not be read, so nothing can be measured");
	if (!systemText.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, systemText));
	state.lines.append(line(DevicePanelState::LineKind::Action,
		benchText("Save the configuration in the Editor, then measure again.")));
	return state;
}

DevicePanelState BenchScenes::refused(const QString& systemText)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = benchText("The configuration could not be read, so nothing can be measured");
	if (!systemText.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, systemText));
	state.lines.append(line(DevicePanelState::LineKind::Action,
		benchText("Correct that line in the Editor, save, then measure again.")));
	return state;
}

DevicePanelState BenchScenes::deviceMissing()
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = benchText("The device was not found, so nothing can be measured");
	state.lines.append(line(DevicePanelState::LineKind::Action,
		benchText("Connect the device, or choose another in the Editor and open the benchmark again.")));
	return state;
}

DevicePanelState BenchScenes::responseSaved(const QString& includeName, bool inPlace, bool reachedLimit, double limitSeconds)
{
	DevicePanelState state;
	state.tone = reachedLimit ? DeviceReport::Degraded : DeviceReport::Alive;
	state.title = benchText("The impulse response is saved");
	if (reachedLimit)
	{
		state.lines.append(line(DevicePanelState::LineKind::Body,
			benchText("It was still sounding at %1 seconds and was cut there. To keep more, raise the limit under Conditions and save again.")
			.arg(limitText(limitSeconds))));
	}
	state.lines.append(line(DevicePanelState::LineKind::Action, inPlace
		? benchText("To play it, add this line to a configuration:")
		: benchText("To play it, put the two saved files in the configuration folder and add this line to a configuration:")));
	state.lines.append(line(DevicePanelState::LineKind::System, QStringLiteral("Include: ") + includeName));
	return state;
}

DevicePanelState BenchScenes::recordSaved(const QString& fileName)
{
	DevicePanelState state;
	state.tone = DeviceReport::Alive;
	state.title = benchText("The record is saved as %1").arg(fileName);
	return state;
}

DevicePanelState BenchScenes::saveFailed(const QString& systemText)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = benchText("The file could not be saved");
	if (!systemText.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, systemText));
	state.lines.append(line(DevicePanelState::LineKind::Action, benchText("Choose another folder and save again.")));
	return state;
}
