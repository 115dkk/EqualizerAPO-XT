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
		Bench::tr("%1 samples went over full scale. The loudest reached %2 dB.")
		.arg(BenchScenes::count(figures.clipped), QStringLiteral("+") + BenchScenes::number(figures.peakDb))));
	state.lines.append(line(DevicePanelState::LineKind::Action,
		Bench::tr("Lower the preamp by %1 dB or more.").arg(BenchScenes::number(qMax(0.1, over)))));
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
	s.facts = Bench::tr("%1 Hz, %2 channels, buffers of %3 samples (%4 ms)")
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
	c.caption = Bench::tr("Time per buffer");
	c.limitLabel = Bench::tr("limit %1 ms").arg(limitText(limitMs));
	c.unitLabel = QStringLiteral("ms");
	c.secondsLabel = QStringLiteral("s");
	return c;
}

QVector<BenchReadout> BenchScenes::readouts(const BenchFigures& figures)
{
	const bool any = figures.buffers > 0;
	const QString ms = QStringLiteral("ms");
	QVector<BenchReadout> list;
	list.append(readout(Bench::tr("Average time"), any ? number(figures.meanMs) : pending(), ms));
	list.append(readout(Bench::tr("Slowest time"), any ? number(figures.slowestMs) : pending(), ms));
	list.append(readout(Bench::tr("CPU, one core"), any ? number(figures.cpuPercent) : pending(), QStringLiteral("%")));
	list.append(readout(Bench::tr("Peak memory"), figures.ended ? count(qint64(std::llround(figures.memoryMb))) : pending(),
		QStringLiteral("MB")));
	const double delayMs = figures.sampleRate > 0.0 ? figures.delaySamples * 1000.0 / figures.sampleRate : 0.0;
	list.append(readout(Bench::tr("Delay"), figures.ended ? number(delayMs) : pending(), ms,
		figures.ended ? Bench::tr("%1 samples").arg(count(figures.delaySamples)) : QString()));
	QString peak = pending();
	if (figures.ended && figures.hasPeak)
		peak = (figures.peakDb > 0.0 ? QStringLiteral("+") : QString()) + number(figures.peakDb);
	list.append(readout(Bench::tr("Peak output"), peak, QStringLiteral("dB")));
	return list;
}

QString BenchScenes::loadingText()
{
	return Bench::tr("Loading the configuration");
}

QString BenchScenes::progressText(double doneSeconds, double seconds)
{
	const int percent = seconds > 0.0 ? qBound(0, int(doneSeconds * 100.0 / seconds), 100) : 0;
	return Bench::tr("%1% (%2 s : %3 s)")
		.arg(QString::number(percent), QString::number(int(doneSeconds)), limitText(seconds));
}

QString BenchScenes::responseProgressText(double fraction)
{
	return Bench::tr("Measuring the impulse response, %1%").arg(QString::number(qBound(0, int(fraction * 100.0), 100)));
}

DevicePanelState BenchScenes::verdict(const BenchFigures& figures, bool dropouts, bool tight, bool clipping)
{
	DevicePanelState state;
	const QString limit = limitText(figures.limitMs);
	if (dropouts)
	{
		state.tone = DeviceReport::Dead;
		state.title = Bench::tr("The sound drops out");
		state.lines.append(line(DevicePanelState::LineKind::Body,
			Bench::tr("%1 of %2 buffers went over the limit of %3ms.")
			.arg(count(figures.buffersOver), count(figures.buffers), limit)));
		// A larger buffer is advice only where the user chooses the buffer:
		// an endpoint's is Windows' own.
		state.lines.append(line(DevicePanelState::LineKind::Action, figures.asio
			? Bench::tr("Choose a larger ASIO buffer in the application, or remove the filters that take long to process.")
			: Bench::tr("Remove the filters that take long to process, or replace them with lighter ones.")));
		if (clipping)
			appendClipping(state, figures);
		return state;
	}
	if (tight)
	{
		state.tone = DeviceReport::Degraded;
		state.title = Bench::tr("It plays, with little time to spare");
		state.lines.append(line(DevicePanelState::LineKind::Body,
			Bench::tr("It barely fits within the limit of %1ms. In real playback the sound may drop out.").arg(limit)));
		if (clipping)
			appendClipping(state, figures);
		return state;
	}
	if (clipping)
	{
		state.tone = DeviceReport::Degraded;
		state.title = Bench::tr("It plays without dropouts, but the output clips");
		appendClipping(state, figures);
		return state;
	}
	state.tone = DeviceReport::Alive;
	state.title = Bench::tr("This configuration plays without dropouts");
	state.lines.append(line(DevicePanelState::LineKind::Body, Bench::tr("It fits well within the limit of %1ms.").arg(limit)));
	return state;
}

DevicePanelState BenchScenes::stopped(const BenchFigures& figures)
{
	DevicePanelState state;
	state.tone = DeviceReport::Unchecked;
	state.title = Bench::tr("Stopped at %1 of %2 seconds, so there is no verdict")
		.arg(QString::number(int(figures.measuredSeconds)), limitText(figures.seconds));
	return state;
}

DevicePanelState BenchScenes::unreadable(const QString& systemText)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("The configuration could not be read, so nothing can be measured");
	if (!systemText.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, systemText));
	state.lines.append(line(DevicePanelState::LineKind::Action,
		Bench::tr("Save the configuration in the Editor, then measure again.")));
	return state;
}

QString BenchScenes::lineList(const QVector<BenchLineNote>& lines, const QString& rootName)
{
	QStringList items;
	for (const BenchLineNote& note : lines)
	{
		if (note.line <= 0)
			continue;
		const QString name = note.file.section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
		const QString item = name.isEmpty() || name.compare(rootName, Qt::CaseInsensitive) == 0
			? QString::number(note.line) : QStringLiteral("%1 (%2)").arg(note.line).arg(name);
		if (!items.contains(item))
			items.append(item);
	}
	return items.join(QStringLiteral(", "));
}

DevicePanelState BenchScenes::refused(const BenchLineNote& note, const QString& rootName)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("The configuration could not be read, so nothing can be measured");
	// The sentence names the line itself: the engine's message under it is
	// for someone who reads logs.
	const QString list = lineList({ note }, rootName);
	state.lines.append(line(DevicePanelState::LineKind::Action, list.isEmpty()
		? Bench::tr("Correct the configuration in the Editor, save, then measure again.")
		: Bench::tr("Correct line %1 in the Editor, save, then measure again.").arg(list)));
	if (!note.text.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, note.text));
	return state;
}

void BenchScenes::noteSkipped(DevicePanelState& state, const QVector<BenchLineNote>& lines)
{
	// The lines of each file, in the order the engine met the files.
	struct File
	{
		QString name;
		QStringList numbers;
		QStringList statements;
		bool more = false;
	};
	// A window is not a listing: the numbers name every line, the lines
	// themselves stop after a few, and a long one is cut.
	const int statementsShown = 5;
	const int statementLength = 72;
	QVector<File> files;
	for (const BenchLineNote& note : lines)
	{
		if (note.line <= 0)
			continue;
		const QString name = note.file.section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
		int index = 0;
		while (index < files.size() && files[index].name.compare(name, Qt::CaseInsensitive) != 0)
			index++;
		if (index == files.size())
		{
			files.append(File());
			files.last().name = name;
		}
		File& file = files[index];
		const QString number = QString::number(note.line);
		if (file.numbers.contains(number))
			continue;
		file.numbers.append(number);
		QString statement = note.statement.simplified();
		if (statement.isEmpty())
			continue;
		if (file.statements.size() >= statementsShown)
		{
			file.more = true;
			continue;
		}
		if (statement.size() > statementLength)
			statement = statement.left(statementLength - 1).trimmed() + QChar(0x2026);
		file.statements.append(statement);
	}
	if (files.isEmpty())
		return;
	if (state.tone == DeviceReport::Alive)
		state.tone = DeviceReport::Degraded;
	state.lines.append(line(DevicePanelState::LineKind::Divider, QString()));
	state.lines.append(line(DevicePanelState::LineKind::Body,
		Bench::tr("EQ APO could not use these lines and left them out of the measurement.")));
	for (File& file : files)
	{
		const QString list = file.numbers.join(QStringLiteral(", "));
		state.lines.append(line(DevicePanelState::LineKind::Body, file.numbers.size() == 1
			? Bench::tr("%1: line %2").arg(file.name, list)
			: Bench::tr("%1: lines %2").arg(file.name, list)));
		if (file.more)
			file.statements.append(QString(QChar(0x2026)));
		if (!file.statements.isEmpty())
			state.lines.append(line(DevicePanelState::LineKind::System, file.statements.join(QLatin1Char('\n'))));
	}
}

bool BenchScenes::namesSkipped(const DevicePanelState& state)
{
	for (const DevicePanelState::Line& l : state.lines)
	{
		if (l.kind == DevicePanelState::LineKind::Divider)
			return true;
	}
	return false;
}

DevicePanelState BenchScenes::responseTooLong()
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("The impulse response is too long to save");
	state.lines.append(line(DevicePanelState::LineKind::Action, Bench::tr("Lower the limit under Conditions and save again.")));
	return state;
}

DevicePanelState BenchScenes::responseDiskFull(quint64 requiredBytes)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("There is not enough disk space to save the impulse response");
	const double gigabytes = std::ceil(double(requiredBytes) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
	// The figure is all the save needs, not what is missing: the sentence
	// says what must be free, and the drive's own display says what is.
	if (requiredBytes != 0)
	{
		state.lines.append(line(DevicePanelState::LineKind::Body,
			Bench::tr("The save needs %1 GB free on the drive.").arg(number(gigabytes))));
	}
	state.lines.append(line(DevicePanelState::LineKind::Action,
		Bench::tr("Free space on the drive, or lower the limit under Conditions and save again.")));
	return state;
}

DevicePanelState BenchScenes::deviceMissing()
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("The device was not found, so nothing can be measured");
	state.lines.append(line(DevicePanelState::LineKind::Action,
		Bench::tr("Connect the device, then press Reconnect.")));
	return state;
}

DevicePanelState BenchScenes::responseSaved(const QString& includeName, bool inPlace, bool reachedLimit, double limitSeconds)
{
	DevicePanelState state;
	state.tone = reachedLimit ? DeviceReport::Degraded : DeviceReport::Alive;
	state.title = Bench::tr("The impulse response is saved");
	if (reachedLimit)
	{
		state.lines.append(line(DevicePanelState::LineKind::Body,
			Bench::tr("It went over the limit of %1 seconds and was cut. The impulse response limit can be changed under Conditions.")
			.arg(limitText(limitSeconds))));
	}
	state.lines.append(line(DevicePanelState::LineKind::Action, inPlace
		? Bench::tr("To play it, add this line to a configuration:")
		: Bench::tr("To play it, put the two saved files in the configuration folder and add this line to a configuration:")));
	state.lines.append(line(DevicePanelState::LineKind::System, QStringLiteral("Include: ") + includeName));
	return state;
}

DevicePanelState BenchScenes::recordSaved(const QString& fileName)
{
	DevicePanelState state;
	state.tone = DeviceReport::Alive;
	state.title = Bench::tr("The record is saved as %1").arg(fileName);
	return state;
}

DevicePanelState BenchScenes::saveFailed(const QString& systemText)
{
	DevicePanelState state;
	state.tone = DeviceReport::Dead;
	state.title = Bench::tr("The file could not be saved");
	if (!systemText.isEmpty())
		state.lines.append(line(DevicePanelState::LineKind::System, systemText));
	state.lines.append(line(DevicePanelState::LineKind::Action, Bench::tr("Choose another folder and save again.")));
	return state;
}
