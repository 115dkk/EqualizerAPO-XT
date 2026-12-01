/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The --analysis-pointer-test gate.
*/

#include "SkinGallery.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QImage>
#include <QMouseEvent>
#include <QStringList>
#include <QVector>
#include <QtMath>

#include "Editor/SkinManager.h"
#include "Editor/analysis/AnalysisMetric.h"
#include "Editor/analysis/AnalysisResponse.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/widgets/EqGraphView.h"

// ---------------------------------------------------------------------------
// --analysis-pointer-test [outDir]: the analysis graph keeps the part of its
// picture that does not follow the pointer as an image, and a pointer move
// paints only the pointer's marks over it (AnalysisGraphState::Layer). This
// gate holds the two promises that rest on, in every skin and both finishes
// plus the heritage look:
//
//   1. The layered picture is the picture. A graph painted from its kept
//      image and one painted in a single pass give the same bytes at 1x, 1.5x
//      and 2x, on a half-pixel offset, for magnitude, phase and group delay,
//      at rest and with the pointer in twelve places - among them the first
//      and last column and a band the response has no reading in.
//   2. A pointer move does not draw the resting part again. Two hundred real
//      move events across the plot leave the count of resting drawings where
//      the pointer's arrival put it.
//
// The time one move takes is printed for the log and not judged: a runner's
// clock is not steady enough to hold a figure to.
// ---------------------------------------------------------------------------

namespace
{
// A response that keeps a skin's trace busy: ripples on every column the way a
// convolved room response has them, and a band with nothing in it, so the
// trace breaks into segments and the pointer finds columns without a reading.
std::shared_ptr<const AnalysisResponse> busyResponse()
{
	auto response = std::make_shared<AnalysisResponse>();
	response->sampleRate = 48000;
	response->fftSize = 65536;
	response->bins.resize(AnalysisResponse::binCountFor(response->fftSize));
	for (size_t i = 0; i < response->bins.size(); i++)
	{
		const double hz = response->frequencyOf(i);
		if (hz > 3000.0 && hz < 3600.0)
		{
			response->bins[i] = std::complex<double>(0.0, 0.0);
			continue;
		}
		const double position = std::log(std::max(hz, 1.0));
		const double db = 7.0 * std::sin(position * 9.0) + 5.0 * std::sin(position * 61.0)
			+ 3.0 * std::sin(position * 233.0);
		const double phase = -2.0 * std::numbers::pi_v<double> * hz * 0.0007 + 1.3 * std::sin(position * 5.0);
		response->bins[i] = std::polar(std::pow(10.0, db / 20.0), phase);
	}
	return response;
}

struct Scene
{
	const char* name = "";
	AnalysisMetric metric = AnalysisMetric::MagnitudeDb;
	bool includeLatency = false;
};

const Scene kScenes[] = {
	{ "magnitude", AnalysisMetric::MagnitudeDb, false },
	{ "phase", AnalysisMetric::PhaseDegrees, false },
	{ "groupdelay", AnalysisMetric::GroupDelayMs, true },
};

// Plot-relative places for the pinned pointer. 0.73 and 0.739 fall in the
// empty band of busyResponse (3.0 to 3.6 kHz on a 20 Hz to 20 kHz axis).
const double kPointerPlaces[] = { 0.0, 0.004, 0.1, 0.25, 0.4, 0.5, 0.62, 0.73, 0.739, 0.87, 0.996, 1.0 };

const double kScales[] = { 1.0, 1.5, 2.0 };

const QSize kGraphSize(940, 220);

// A graph where the dock puts it: a child on its parent's ground, one logical
// pixel in, which is a half device pixel at 1.5x - where a fractional display
// scale puts a child widget.
struct Stage
{
	QWidget ground;
	// A child of ground, which deletes it.
	EqGraphView* graph = nullptr;

	Stage(const Stage&) = delete;
	Stage& operator=(const Stage&) = delete;

	Stage(const std::shared_ptr<const AnalysisResponse>& response, const Scene& scene, const QColor& color)
	{
		ground.resize(kGraphSize + QSize(2, 2));
		QPalette palette = ground.palette();
		palette.setColor(QPalette::Window, color);
		ground.setPalette(palette);
		ground.setAutoFillBackground(true);
		graph = new EqGraphView(&ground);
		graph->setGeometry(QRect(QPoint(1, 1), kGraphSize));
		graph->setResponse(response, QStringLiteral("All"));
		graph->setMetric(scene.metric);
		graph->setIncludeLatency(scene.includeLatency);
	}

	// What the window would show at the given display scale.
	QImage render(double scale)
	{
		QImage image(QSize(qCeil(ground.width() * scale), qCeil(ground.height() * scale)),
			QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(scale);
		image.fill(Qt::transparent);
		ground.render(&image);
		return image;
	}
};

struct Difference
{
	qsizetype pixels = 0;
	int largest = 0;
	QPoint first;
};

Difference compare(const QImage& a, const QImage& b)
{
	Difference difference;
	if (a.size() != b.size())
	{
		difference.pixels = -1;
		return difference;
	}
	for (int y = 0; y < a.height(); y++)
	{
		const QRgb* rowA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
		const QRgb* rowB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
		for (int x = 0; x < a.width(); x++)
		{
			if (rowA[x] == rowB[x])
				continue;
			if (difference.pixels == 0)
				difference.first = QPoint(x, y);
			difference.pixels++;
			for (int shift : { 0, 8, 16, 24 })
			{
				const int delta = qAbs(int((rowA[x] >> shift) & 0xff) - int((rowB[x] >> shift) & 0xff));
				difference.largest = qMax(difference.largest, delta);
			}
		}
	}
	return difference;
}

void settle(int milliseconds)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < milliseconds)
		QApplication::processEvents(QEventLoop::AllEvents, 20);
}

QString placeName(double place)
{
	return QString::number(qRound(place * 1000.0)).rightJustified(4, QLatin1Char('0'));
}

// Promise 1 for the skin that is applied now. Returns the failures.
int judgePicture(const QString& label, const QDir& outDir, bool saveProof)
{
	const std::shared_ptr<const AnalysisResponse> response = busyResponse();
	const QColor ground(SkinManager::instance()->tokens().background);
	int failures = 0;
	int compared = 0;
	for (const Scene& scene : kScenes)
	{
		for (double scale : kScales)
		{
			Stage layered(response, scene, ground);
			Stage reference(response, scene, ground);
			reference.graph->setLayeredPainting(false);

			const auto judge = [&](const QString& place) {
				// The image is laid where the last paint was, so one paint
				// goes first; the second is the one drawn from the image.
				layered.render(scale);
				const bool kept = layered.graph->prepareRestingLayer();
				const QImage layeredImage = layered.render(scale);
				const QImage referenceImage = reference.render(scale);
				compared++;
				if (!kept)
				{
					failures++;
					fprintf(stderr, "  FAIL %s %s %.1fx pointer %s: no resting image was kept\n",
						qPrintable(label), scene.name, scale, qPrintable(place));
					return;
				}
				const Difference difference = compare(layeredImage, referenceImage);
				if (difference.pixels == 0)
					return;
				failures++;
				fprintf(stderr,
					"  FAIL %s %s %.1fx pointer %s: %lld pixels differ (largest channel step %d, first at %d,%d)\n",
					qPrintable(label), scene.name, scale, qPrintable(place),
					static_cast<long long>(difference.pixels), difference.largest,
					difference.first.x(), difference.first.y());
				if (saveProof)
				{
					const QString stem = QStringLiteral("%1_%2_%3x_%4").arg(label, QLatin1String(scene.name))
						.arg(scale, 0, 'f', 1).arg(place);
					layeredImage.save(outDir.filePath(stem + QStringLiteral("_layered.png")));
					referenceImage.save(outDir.filePath(stem + QStringLiteral("_onepass.png")));
				}
			};

			// At rest first: the preview hook pins the hover value for good.
			judge(QStringLiteral("rest"));
			for (double place : kPointerPlaces)
			{
				layered.graph->setPreviewCursor(place);
				reference.graph->setPreviewCursor(place);
				judge(placeName(place));
			}
			// The pointer inside the widget but off the plot.
			layered.graph->setPreviewCursor(-1.0);
			reference.graph->setPreviewCursor(-1.0);
			judge(QStringLiteral("margin"));

			// Fourteen pictures from two resting images, one per hover value.
			// More means the pointer's place reached the resting part.
			if (layered.graph->restingPaintCount() != 2)
			{
				failures++;
				fprintf(stderr, "  FAIL %s %s %.1fx: %d resting drawings for 14 pictures (2 expected)\n",
					qPrintable(label), scene.name, scale, layered.graph->restingPaintCount());
			}
		}
	}
	fprintf(stderr, "  %s: %d pictures compared, %d failures\n", qPrintable(label), compared, failures);
	return failures;
}

// Promise 2 for the skin that is applied now. Returns the failures.
int judgeMoves(const QString& label)
{
	const std::shared_ptr<const AnalysisResponse> response = busyResponse();
	int failures = 0;
	const QColor ground(SkinManager::instance()->tokens().background);
	for (const Scene& scene : kScenes)
	{
		Stage stage(response, scene, ground);
		EqGraphView& graph = *stage.graph;
		// Painted like a shown window, without a window on the desktop.
		stage.ground.setAttribute(Qt::WA_DontShowOnScreen);
		stage.ground.show();
		settle(60);

		const auto moveTo = [&graph](double place) {
			const QPointF local(18.0 + (graph.width() - 36.0) * place, graph.height() * 0.5);
			QMouseEvent move(QEvent::MouseMove, local, graph.mapToGlobal(local),
				Qt::NoButton, Qt::NoButton, Qt::NoModifier);
			QApplication::sendEvent(&graph, &move);
			graph.repaint();
		};

		const QPointF entry(40.0, graph.height() * 0.5);
		QEnterEvent enter(entry, entry, graph.mapToGlobal(entry));
		QApplication::sendEvent(&graph, &enter);
		// The hover fade plays where the picture is light enough, and no
		// image is kept while it does. The count starts once one is.
		QElapsedTimer fade;
		fade.start();
		moveTo(0.02);
		while (!graph.prepareRestingLayer() && fade.elapsed() < 5000)
		{
			settle(50);
			moveTo(0.02);
		}

		// Across the whole plot, the band without a reading included.
		const int afterArrival = graph.restingPaintCount();
		QVector<double> times;
		for (int i = 0; i < 200; i++)
		{
			QElapsedTimer clock;
			clock.start();
			moveTo(0.03 + 0.95 * i / 199.0);
			times.append(clock.nsecsElapsed() / 1e6);
		}
		const int afterMoves = graph.restingPaintCount();

		std::sort(times.begin(), times.end());
		const bool ok = afterArrival >= 1 && afterMoves == afterArrival;
		fprintf(stderr,
			"  %s %s: resting drawings %d on arrival, +%d over 200 moves; "
			"one move %.2f ms (median), the resting part %.2f ms%s\n",
			qPrintable(label), scene.name, afterArrival, afterMoves - afterArrival,
			times.at(times.size() / 2), graph.lastRestingPaintMs(), ok ? "" : "  FAIL");
		if (!ok)
			failures++;
		stage.ground.hide();
	}
	return failures;
}
}

int SkinGallery::runAnalysisPointerTest(const QStringList& arguments)
{
	QDir outDir;
	bool saveProof = false;
	const int flagIndex = arguments.indexOf(QStringLiteral("--analysis-pointer-test"));
	if (flagIndex >= 0 && flagIndex + 1 < arguments.size()
		&& !arguments.at(flagIndex + 1).startsWith(QStringLiteral("--")))
	{
		outDir = QDir(arguments.at(flagIndex + 1));
		saveProof = outDir.mkpath(QStringLiteral("."));
		if (!saveProof)
		{
			fprintf(stderr, "Analysis pointer test: cannot create %s\n", qPrintable(outDir.absolutePath()));
			return 2;
		}
	}

	fprintf(stderr, "Analysis pointer test: platform=%s scale=%.2f\n",
		qPrintable(QGuiApplication::platformName()), qApp->devicePixelRatio());
	int failures = 0;
	const auto judgeSkin = [&](const QString& label) {
		failures += judgePicture(label, outDir, saveProof);
		failures += judgeMoves(label);
	};
	for (const QString& skinId : SkinThemeData::ids())
	{
		for (bool dark : { true, false })
		{
			SkinManager::instance()->applySkin(skinId, dark);
			judgeSkin(QStringLiteral("%1_%2").arg(skinId, dark ? QStringLiteral("dark") : QStringLiteral("light")));
		}
	}
	SkinManager::instance()->applyHeritage();
	judgeSkin(QStringLiteral("heritage"));

	fprintf(stderr, "Analysis pointer test: %d failures\n", failures);
	return failures == 0 ? 0 : 1;
}
