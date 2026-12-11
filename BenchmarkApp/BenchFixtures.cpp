/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchFixtures.h"

#include <cmath>

#include <QCoreApplication>
#include <QLocale>

namespace
{
QString tr(const char* text)
{
	return QCoreApplication::translate("Bench", text);
}

// The same numbers on every machine and every run: the shots are compared.
class Lcg
{
public:
	explicit Lcg(quint32 seed) : state(seed) {}
	double next()
	{
		state = state * 1664525u + 1013904223u;
		return double(state >> 8) / double(1u << 24);
	}

private:
	quint32 state;
};

// One value per tenth of a second. base is the usual cost of a buffer, jitter
// the spread round it; a spike multiplies a slot now and then, and inside
// the given windows (in slots) the buffers are slower by burst.
QVector<float> trace(quint32 seed, int count, double base, double jitter, double spikeChance, double spikeGain,
	const QVector<QPair<int, int>>& bursts = {}, double burst = 0.0)
{
	Lcg random(seed);
	QVector<float> values;
	values.reserve(count);
	for (int i = 0; i < count; i++)
	{
		double value = base + jitter * (random.next() + random.next() - 1.0);
		if (random.next() < spikeChance)
			value += base * spikeGain * (0.4 + 0.6 * random.next());
		for (const auto& window : bursts)
		{
			if (i >= window.first && i <= window.second)
			{
				const double middle = (window.first + window.second) / 2.0;
				const double half = qMax(1.0, (window.second - window.first) / 2.0);
				const double shape = 1.0 - std::abs(i - middle) / half * 0.55;
				value += burst * shape * (0.75 + 0.25 * random.next());
			}
		}
		values.append(float(qMax(0.05, value)));
	}
	return values;
}

double slowest(const QVector<float>& values)
{
	double result = 0.0;
	for (float value : values)
		result = qMax(result, double(value));
	return result;
}

QString number(double value, int decimals = 1)
{
	return QLocale(QLocale::English).toString(value, 'f', decimals);
}

BenchSubject subject()
{
	BenchSubject s;
	s.config = QStringLiteral("config.txt");
	s.connection = QStringLiteral("Speakers");
	s.device = QStringLiteral("USB Audio DAC");
	s.facts = tr("%1 Hz, %2 channels, buffers of %3 samples (%4 ms)")
		.arg(QStringLiteral("48000"), QStringLiteral("2"), QStringLiteral("480"), QStringLiteral("10"));
	return s;
}

BenchChartState chart(const QVector<float>& values, bool running)
{
	BenchChartState c;
	c.slotMs = values;
	c.running = running;
	c.caption = tr("Time per buffer");
	c.limitLabel = tr("limit %1 ms").arg(QStringLiteral("10"));
	c.unitLabel = QStringLiteral("ms");
	c.secondsLabel = QStringLiteral("s");
	return c;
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

QVector<BenchReadout> readouts(double slowestMs, double usualMs, double cpu, int memoryMb, double delayMs, int delaySamples,
	double peakDb)
{
	QVector<BenchReadout> list;
	list.append(readout(tr("Average time"), number(usualMs), QStringLiteral("ms")));
	list.append(readout(tr("Slowest time"), number(slowestMs), QStringLiteral("ms")));
	list.append(readout(tr("CPU, one core"), number(cpu), QStringLiteral("%")));
	list.append(readout(tr("Peak memory"), QString::number(memoryMb), QStringLiteral("MB")));
	list.append(readout(tr("Delay"), number(delayMs), QStringLiteral("ms"),
		tr("%1 samples").arg(QLocale(QLocale::English).toString(delaySamples))));
	list.append(readout(tr("Peak output"), (peakDb > 0.0 ? QStringLiteral("+") : QString()) + number(peakDb), QStringLiteral("dB")));
	return list;
}

DevicePanelState::Line line(DevicePanelState::LineKind kind, const QString& text)
{
	DevicePanelState::Line l;
	l.kind = kind;
	l.text = text;
	return l;
}
}

QStringList BenchFixtures::names()
{
	return { QStringLiteral("loading"), QStringLiteral("running"), QStringLiteral("stopped"), QStringLiteral("passed"), QStringLiteral("tight"),
		QStringLiteral("clipping"), QStringLiteral("dropouts"), QStringLiteral("dropouts-asio"), QStringLiteral("failed") };
}

BenchScene BenchFixtures::scene(const QString& name)
{
	BenchScene s;
	s.subject = subject();
	const QString blocks = QStringLiteral("3,000");
	const QString limit = QStringLiteral("10");

	if (name == QStringLiteral("loading"))
	{
		s.stage = BenchScene::Stage::Loading;
		s.chart = chart({}, false);
		s.progress = 0.0;
		s.progressText = tr("Loading the configuration");
	}
	else if (name == QStringLiteral("stopped"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 132, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Unchecked;
		s.verdict.title = tr("Stopped at %1 of %2 seconds, so there is no verdict").arg(QStringLiteral("13"), QStringLiteral("30"));
		s.readouts = readouts(slowest(values), 0.6, 6.4, 208, 0.0, 0, -3.1);
	}
	else if (name == QStringLiteral("dropouts-asio"))
	{
		// An ASIO entry: the application chooses the buffer, so a larger one
		// is advice the user can follow. An endpoint's buffer is Windows' own.
		s = scene(QStringLiteral("dropouts"));
		s.subject.connection = QStringLiteral("ASIO");
		s.subject.facts = tr("%1 Hz, %2 channels, buffers of %3 samples (%4 ms)")
			.arg(QStringLiteral("48000"), QStringLiteral("2"), QStringLiteral("480"), QStringLiteral("10"));
		s.verdict.lines.last().text = tr("Choose a larger ASIO buffer in the application, or remove the filters that take long to process.");
	}
	else if (name == QStringLiteral("running"))
	{
		s.stage = BenchScene::Stage::Running;
		const QVector<float> values = trace(7, 132, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, true);
		s.progress = 13.0 / 30.0;
		s.progressText = tr("%1% (%2 s : %3 s)").arg(QStringLiteral("43"), QStringLiteral("13"), QStringLiteral("30"));
		s.readouts = readouts(slowest(values), 0.6, 6.4, 208, 0.0, 0, -3.1);
	}
	else if (name == QStringLiteral("passed"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 300, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Alive;
		s.verdict.title = tr("This configuration plays without dropouts");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("It fits well within the limit of %1ms.").arg(limit)));
		s.readouts = readouts(slowest(values), 0.6, 6.2, 212, 0.0, 0, -3.1);
	}
	else if (name == QStringLiteral("tight"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(21, 300, 5.9, 1.4, 0.05, 0.5);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Degraded;
		s.verdict.title = tr("It plays, with little time to spare");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("It barely fits within the limit of %1ms. In real playback the sound may drop out.").arg(limit)));
		s.readouts = readouts(slowest(values), 5.9, 59.6, 1630, 10.7, 512, -6.4);
	}
	else if (name == QStringLiteral("clipping"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 300, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Degraded;
		s.verdict.title = tr("It plays without dropouts, but the output clips");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("%1 samples went over full scale. The loudest reached %2 dB.").arg(QStringLiteral("1,204"), QStringLiteral("+2.3"))));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Action,
			tr("Lower the preamp by %1 dB or more.").arg(QStringLiteral("2.3"))));
		s.readouts = readouts(slowest(values), 0.6, 6.2, 212, 0.0, 0, 2.3);
	}
	else if (name == QStringLiteral("dropouts"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(33, 300, 7.3, 1.5, 0.03, 0.2, { { 58, 71 }, { 164, 170 }, { 231, 249 } }, 5.6);
		int over = 0;
		for (float value : values)
			over += value > 10.0f ? 1 : 0;
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Dead;
		s.verdict.title = tr("The sound drops out");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("%1 of %2 buffers went over the limit of %3ms.").arg(QString::number(over * 3), blocks, limit)));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Action,
			tr("Remove the filters that take long to process, or replace them with lighter ones.")));
		s.readouts = readouts(slowest(values), 7.3, 74.1, 1630, 10.7, 512, -6.4);
	}
	else if (name == QStringLiteral("failed"))
	{
		s.stage = BenchScene::Stage::Failed;
		s.chart = chart({}, false);
		s.verdict.tone = DeviceReport::Dead;
		s.verdict.title = tr("The configuration could not be read, so nothing can be measured");
		s.verdict.lines.append(line(DevicePanelState::LineKind::System,
			QStringLiteral("config.txt: The system cannot find the file specified. (2)")));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Action,
			tr("Save the configuration in the Editor, then measure again.")));
	}
	else
	{
		s.stage = BenchScene::Stage::Idle;
		s.chart = chart({}, false);
	}
	return s;
}
