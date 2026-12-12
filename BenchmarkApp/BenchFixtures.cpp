/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchFixtures.h"

#include <cmath>

#include "BenchScenes.h"

namespace
{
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

// A run of 10 ms buffers at 48 kHz, as far as values reach.
BenchFigures figures(const QVector<float>& values, double meanMs, double cpu, double memoryMb, unsigned delaySamples,
	double peakDb, bool ended)
{
	BenchFigures f;
	f.limitMs = 10.0;
	f.seconds = 30.0;
	f.buffers = values.size() * 10;
	f.measuredSeconds = values.size() / 10.0;
	f.meanMs = meanMs;
	f.slowestMs = slowest(values);
	f.cpuPercent = cpu;
	f.ended = ended;
	f.memoryMb = memoryMb;
	f.delaySamples = delaySamples;
	f.hasPeak = true;
	f.peakDb = peakDb;
	int over = 0;
	for (float value : values)
		over += value > 10.0f ? 1 : 0;
	f.buffersOver = qint64(over) * 3;
	return f;
}
}

QStringList BenchFixtures::names()
{
	return { QStringLiteral("loading"), QStringLiteral("running"), QStringLiteral("stopped"), QStringLiteral("passed"), QStringLiteral("tight"),
		QStringLiteral("clipping"), QStringLiteral("dropouts"), QStringLiteral("dropouts-asio"), QStringLiteral("failed"),
		QStringLiteral("refused"), QStringLiteral("no-device"), QStringLiteral("saving"), QStringLiteral("saved"),
		QStringLiteral("saved-cut"), QStringLiteral("save-failed"), QStringLiteral("skipped"), QStringLiteral("skipped-many"),
		QStringLiteral("too-long"), QStringLiteral("disk-full") };
}

BenchScene BenchFixtures::scene(const QString& name)
{
	BenchScene s;
	s.subject = BenchScenes::subject(QStringLiteral("config.txt"), QStringLiteral("Speakers"), QStringLiteral("USB Audio DAC"), 48000, 2, 480);
	s.chart = BenchScenes::chart({}, false, 10.0, 30.0);

	if (name == QStringLiteral("loading"))
	{
		s.stage = BenchScene::Stage::Loading;
		s.progressText = BenchScenes::loadingText();
	}
	else if (name == QStringLiteral("running"))
	{
		s.stage = BenchScene::Stage::Running;
		const QVector<float> values = trace(7, 132, 0.62, 0.22, 0.05, 1.7);
		const BenchFigures f = figures(values, 0.6, 6.4, 0.0, 0, 0.0, false);
		s.chart = BenchScenes::chart(values, true, 10.0, 30.0);
		s.progress = f.measuredSeconds / f.seconds;
		s.progressText = BenchScenes::progressText(f.measuredSeconds, f.seconds);
		s.readouts = BenchScenes::readouts(f);
	}
	else if (name == QStringLiteral("stopped"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 132, 0.62, 0.22, 0.05, 1.7);
		const BenchFigures f = figures(values, 0.6, 6.4, 208, 0, -3.1, true);
		s.chart = BenchScenes::chart(values, false, 10.0, 30.0);
		s.verdict = BenchScenes::stopped(f);
		s.readouts = BenchScenes::readouts(f);
	}
	else if (name == QStringLiteral("passed") || name == QStringLiteral("saving") || name == QStringLiteral("saved")
		|| name == QStringLiteral("saved-cut") || name == QStringLiteral("save-failed") || name == QStringLiteral("skipped")
		|| name == QStringLiteral("too-long") || name == QStringLiteral("skipped-many") || name == QStringLiteral("disk-full"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 300, 0.62, 0.22, 0.05, 1.7);
		const BenchFigures f = figures(values, 0.6, 6.2, 212, 0, -3.1, true);
		s.chart = BenchScenes::chart(values, false, 10.0, 30.0);
		s.verdict = BenchScenes::verdict(f, false, false, false);
		s.readouts = BenchScenes::readouts(f);
		s.recordable = true;
		if (name == QStringLiteral("saving"))
		{
			s.saving = true;
			s.progress = 0.62;
			s.progressText = BenchScenes::responseProgressText(s.progress);
		}
		else if (name == QStringLiteral("saved"))
			s.notice = BenchScenes::responseSaved(QStringLiteral("config-response.txt"), true, false, 10.0);
		else if (name == QStringLiteral("saved-cut"))
			s.notice = BenchScenes::responseSaved(QStringLiteral("config-response.txt"), false, true, 10.0);
		else if (name == QStringLiteral("save-failed"))
			s.notice = BenchScenes::saveFailed(QStringLiteral("Access is denied."));
		else if (name == QStringLiteral("too-long"))
			s.notice = BenchScenes::responseTooLong();
		else if (name == QStringLiteral("disk-full"))
			s.notice = BenchScenes::responseDiskFull(quint64(23.4 * 1024.0 * 1024.0 * 1024.0));
		else if (name == QStringLiteral("skipped"))
		{
			BenchScenes::noteSkipped(s.verdict, {
				{ QStringLiteral("C:\\config\\config.txt"), 4, QStringLiteral("Convolution: room.wav was not found"),
				  QStringLiteral("Convolution: room.wav") },
				{ QStringLiteral("C:\\config\\config.txt"), 9, QStringLiteral("GraphicEQ: expected frequency/gain pairs"),
				  QStringLiteral("GraphicEQ: 25 -6, 50 -3, 100 0") },
				{ QStringLiteral("C:\\config\\night.txt"), 3, QStringLiteral("Delay: expected a delay"),
				  QStringLiteral("Delay: 3,5 ms") } });
		}
		else if (name == QStringLiteral("skipped-many"))
		{
			// More lines than the window lists, and one too long for a row.
			QVector<BenchLineNote> notes;
			const QString longLine = QStringLiteral("GraphicEQ: 20 -4.5, 25 -4.1, 31.5 -3.6, 40 -3.0, 50 -2.4, 63 -1.9, 80 -1.2, 100 -0.6, 125 0, 160 0.4, 200 0.9, 250 1.3, 315 1.1");
			for (int number : { 4, 9, 12, 17, 21, 22, 30, 41 })
			{
				notes.append(BenchLineNote{ QStringLiteral("C:\\config\\config.txt"), number, QString(),
					number == 9 ? longLine : QStringLiteral("Filter %1: ON PK Fc 1000 Hz Gain -3 dB Q").arg(number) });
			}
			notes.append(BenchLineNote{ QStringLiteral("C:\\config\\night.txt"), 3, QString(), QStringLiteral("Delay: 3,5 ms") });
			BenchScenes::noteSkipped(s.verdict, notes);
		}
	}
	else if (name == QStringLiteral("tight"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(21, 300, 5.9, 1.4, 0.05, 0.5);
		const BenchFigures f = figures(values, 5.9, 59.6, 1630, 512, -6.4, true);
		s.chart = BenchScenes::chart(values, false, 10.0, 30.0);
		s.verdict = BenchScenes::verdict(f, false, true, false);
		s.readouts = BenchScenes::readouts(f);
		s.recordable = true;
	}
	else if (name == QStringLiteral("clipping"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(7, 300, 0.62, 0.22, 0.05, 1.7);
		BenchFigures f = figures(values, 0.6, 6.2, 212, 0, 2.3, true);
		f.clipped = 1204;
		s.chart = BenchScenes::chart(values, false, 10.0, 30.0);
		s.verdict = BenchScenes::verdict(f, false, false, true);
		s.readouts = BenchScenes::readouts(f);
		s.recordable = true;
	}
	else if (name == QStringLiteral("dropouts") || name == QStringLiteral("dropouts-asio"))
	{
		s.stage = BenchScene::Stage::Done;
		const QVector<float> values = trace(33, 300, 7.3, 1.5, 0.03, 0.2, { { 58, 71 }, { 164, 170 }, { 231, 249 } }, 5.6);
		BenchFigures f = figures(values, 7.3, 74.1, 1630, 512, -6.4, true);
		// An ASIO entry: the application chooses the buffer, so a larger one
		// is advice the user can follow. An endpoint's buffer is Windows' own.
		f.asio = name == QStringLiteral("dropouts-asio");
		if (f.asio)
			s.subject = BenchScenes::subject(QStringLiteral("config.txt"), QStringLiteral("ASIO"), QStringLiteral("USB Audio DAC"), 48000, 2, 480);
		s.chart = BenchScenes::chart(values, false, 10.0, 30.0);
		s.verdict = BenchScenes::verdict(f, true, false, false);
		s.readouts = BenchScenes::readouts(f);
		s.recordable = true;
	}
	else if (name == QStringLiteral("failed"))
	{
		s.stage = BenchScene::Stage::Failed;
		s.verdict = BenchScenes::unreadable(QStringLiteral("config.txt: The system cannot find the file specified. (2)"));
	}
	else if (name == QStringLiteral("refused"))
	{
		s.stage = BenchScene::Stage::Failed;
		s.verdict = BenchScenes::refused({ QStringLiteral("C:\\config\\config.txt"), 4,
			QStringLiteral("Convolution: room.wav could not be opened") }, QStringLiteral("config.txt"));
	}
	else if (name == QStringLiteral("no-device"))
	{
		s.stage = BenchScene::Stage::Failed;
		s.subject.connection.clear();
		s.subject.device.clear();
		s.subject.facts.clear();
		s.verdict = BenchScenes::deviceMissing();
		s.reconnect = true;
	}
	return s;
}
