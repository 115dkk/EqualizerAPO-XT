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

// One value per tenth of a second. base is the usual cost of a block, jitter
// the spread round it; a spike multiplies a slot now and then, and inside
// the given windows (in slots) the blocks are slower by burst.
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
	s.facts = tr("%1 Hz, %2 channels, blocks of %3 samples (%4 ms)")
		.arg(QStringLiteral("48000"), QStringLiteral("2"), QStringLiteral("480"), QStringLiteral("10.0"));
	return s;
}

BenchChartState chart(const QVector<float>& values, bool running)
{
	BenchChartState c;
	c.slotMs = values;
	c.running = running;
	c.caption = tr("Time per block");
	c.limitLabel = tr("limit %1 ms").arg(QStringLiteral("10.0"));
	c.unitLabel = QStringLiteral("ms");
	c.secondsLabel = QStringLiteral("s");
	return c;
}

BenchReadout readout(const QString& label, const QString& value, const QString& unit, const QString& detail,
	DeviceReport tone = DeviceReport::None)
{
	BenchReadout r;
	r.label = label;
	r.value = value;
	r.unit = unit;
	r.detail = detail;
	r.tone = tone;
	return r;
}

QVector<BenchReadout> readouts(double slowestMs, double usualMs, double cpu, int memoryMb, double delayMs, int delaySamples,
	double peakDb, int clipped)
{
	QVector<BenchReadout> list;
	list.append(readout(tr("Slowest block"), number(slowestMs), QStringLiteral("ms"), tr("usually %1 ms").arg(number(usualMs))));
	list.append(readout(tr("Processor"), number(cpu), QStringLiteral("%"), tr("of one core")));
	list.append(readout(tr("Memory"), QString::number(memoryMb), QStringLiteral("MB"), tr("at most")));
	list.append(readout(tr("Added delay"), number(delayMs), QStringLiteral("ms"),
		tr("%1 samples").arg(QLocale(QLocale::English).toString(delaySamples))));
	if (clipped > 0)
		list.append(readout(tr("Loudest output"), QStringLiteral("+") + number(peakDb), QStringLiteral("dB"),
			tr("%1 clipped").arg(QLocale(QLocale::English).toString(clipped))));
	else
		list.append(readout(tr("Loudest output"), number(peakDb), QStringLiteral("dB"), tr("nothing clipped")));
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
	return { QStringLiteral("idle"), QStringLiteral("running"), QStringLiteral("passed"), QStringLiteral("tight"),
		QStringLiteral("clipping"), QStringLiteral("dropouts"), QStringLiteral("failed") };
}

BenchScene BenchFixtures::scene(const QString& name)
{
	BenchScene s;
	s.subject = subject();
	const QString blocks = QStringLiteral("3,000");
	const QString limit = QStringLiteral("10.0");

	if (name == QStringLiteral("running"))
	{
		s.stage = BenchScene::Stage::Running;
		const QVector<float> values = trace(7, 132, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, true);
		s.verdict.tone = DeviceReport::Waiting;
		s.verdict.title = tr("Measuring");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("%1 of %2 seconds done.").arg(QStringLiteral("13"), QStringLiteral("30"))));
		s.readouts = readouts(slowest(values), 0.6, 6.4, 208, 0.0, 0, -3.1, 0);
	}
	else if (name == QStringLiteral("passed"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 300, 0.62, 0.22, 0.05, 1.7);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Alive;
		s.verdict.title = tr("This configuration plays without dropouts");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("The slowest of %1 blocks took %2 ms. A block may take %3 ms.").arg(blocks, number(slowest(values)), limit)));
		s.readouts = readouts(slowest(values), 0.6, 6.2, 212, 0.0, 0, -3.1, 0);
	}
	else if (name == QStringLiteral("tight"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(21, 300, 5.4, 1.3, 0.04, 0.45);
		s.chart = chart(values, false);
		s.verdict.tone = DeviceReport::Degraded;
		s.verdict.title = tr("It plays, with little time to spare");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("The slowest of %1 blocks took %2 ms. A block may take %3 ms.").arg(blocks, number(slowest(values)), limit)));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body,
			tr("When another program keeps the processor busy, the sound can drop out.")));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Action,
			tr("A larger buffer on the device gives every block more time.")));
		s.readouts = readouts(slowest(values), 5.4, 54.8, 1630, 10.7, 512, -6.4, 0);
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
		s.readouts = readouts(slowest(values), 0.6, 6.2, 212, 0.0, 0, 2.3, 1204);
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
			tr("%1 of %2 blocks took longer than the %3 ms a block may take. The slowest took %4 ms.")
				.arg(QString::number(over * 3), blocks, limit, number(slowest(values)))));
		s.verdict.lines.append(line(DevicePanelState::LineKind::Action,
			tr("Use a larger buffer on the device, or make the configuration lighter.")));
		s.readouts = readouts(slowest(values), 7.3, 74.1, 1630, 10.7, 512, -6.4, 0);
	}
	else if (name == QStringLiteral("failed"))
	{
		s.stage = BenchScene::Stage::Failed;
		s.chart = chart({}, false);
		s.verdict.tone = DeviceReport::Dead;
		s.verdict.title = tr("The configuration could not be read");
		s.verdict.lines.append(line(DevicePanelState::LineKind::Body, tr("Nothing was measured.")));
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
