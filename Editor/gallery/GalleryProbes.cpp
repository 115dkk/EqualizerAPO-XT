/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The probes armed over the live MainWindow: --analysis-layout-test,
	--vst-panel-feed-test, --skin-metrics-probe, --window-shot and
	--analysis-dock-test.
*/

#include "SkinGallery.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>

// For the analysis layout probe, which moved here from main.cpp (audit #275
// B7).
#include <QBoxLayout>
#include <QFileInfo>
#include <QLocale>
#include <QStyle>

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDial>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLibrary>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRawFont>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVector>

#include "Editor/AnalysisThread.h"
#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/MainWindowProbe.h"
#include "Editor/SkinManager.h"
#include "Editor/gallery/GallerySupport.h"
#include "Editor/gallery/GateHarness.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/widgets/AudioKnob.h"
#include "Editor/widgets/EditableValue.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/widgets/SegmentedControl.h"
#include "Editor/widgets/cards/ReferenceCardView.h"
#include "Editor/widgets/cards/VSTCardEditor.h"
#include "Editor/widgets/cards/VSTPluginSession.h"

bool SkinGallery::armPluginLoadProbe(MainWindow& window)
{
	struct ProbeState
	{
		QElapsedTimer elapsed;
		qint64 lastTickMs = 0;
		qint64 maxUiGapMs = 0;
	};
	auto state = std::make_shared<ProbeState>();
	state->elapsed.start();

	QTimer* tickTimer = new QTimer(&window);
	tickTimer->setInterval(20);
	QObject::connect(tickTimer, &QTimer::timeout, &window, [state]() {
		const qint64 now = state->elapsed.elapsed();
		state->maxUiGapMs = qMax(state->maxUiGapMs, now - state->lastTickMs);
		state->lastTickMs = now;
	});
	tickTimer->start();

	QTimer* checkTimer = new QTimer(&window);
	checkTimer->setInterval(100);
	QObject::connect(checkTimer, &QTimer::timeout, &window, [&window, state, tickTimer, checkTimer]() {
		const qint64 elapsedMs = state->elapsed.elapsed();
		QList<VSTCardEditor*> cards;
		bool rowsExist = false;
		for (FilterTable* table : window.findChildren<FilterTable*>())
		{
			rowsExist = rowsExist || !table->findChildren<FilterCardRow*>(
				QString(), Qt::FindDirectChildrenOnly).isEmpty();
			cards.append(table->findChildren<VSTCardEditor*>());
		}
		if ((!rowsExist || VSTPluginSession::pendingLoads() != 0) && elapsedMs < 60000)
			return;

		const qint64 finalGap = elapsedMs - state->lastTickMs;
		state->maxUiGapMs = qMax(state->maxUiGapMs, finalGap);
		int loaded = 0;
		for (VSTCardEditor* card : cards)
			if (card->pluginSession()->instance() != nullptr)
				loaded++;
		bool limitOk = false;
		int limitMs = qEnvironmentVariableIntValue("EAPO_PLUGIN_LOAD_GAP_LIMIT_MS", &limitOk);
		if (!limitOk || limitMs <= 0)
			limitMs = 2000;
		fprintf(stderr, "PLUGIN_LOAD_RESULT {\"maxUiGapMs\":%lld,\"elapsedMs\":%lld,\"cards\":%d,\"loaded\":%d}\n",
			static_cast<long long>(state->maxUiGapMs), static_cast<long long>(elapsedMs),
			int(cards.size()), loaded);
		std::fflush(stderr);
		tickTimer->stop();
		checkTimer->stop();
		SkinGalleryDetail::GateVerdict verdict("Plugin load test");
		verdict.expect(!cards.isEmpty(), QStringLiteral("no plug-in card was built"));
		verdict.expect(loaded == cards.size(), QStringLiteral("%1 of %2 plug-in cards loaded").arg(loaded).arg(cards.size()));
		verdict.expect(state->maxUiGapMs < limitMs,
			QStringLiteral("the UI thread stalled %1 ms (limit %2 ms)").arg(state->maxUiGapMs).arg(limitMs));
		QCoreApplication::exit(verdict.finish());
	});
	checkTimer->start();
	return true;
}

bool SkinGallery::armAnalysisLayoutProbe(MainWindow& window, const QString& screenshotPath)
{
	QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("analysisDockWidget"));
	if (dock == nullptr)
	{
		fprintf(stderr, "Analysis layout test: required dock is missing\n");
		return false;
	}

	window.showNormal();
	window.resize(1024, 768);
	dock->show();
		QTimer::singleShot(750, &window, [&window, dock, screenshotPath]() {
		fprintf(stderr,
			"Analysis layout target: platform=%s style=%s dpr=%.2f locale=%s skin=%s dark=%d\n",
			qPrintable(QGuiApplication::platformName()), qPrintable(qApp->style()->objectName()),
			window.devicePixelRatioF(), qPrintable(QLocale().name()),
			qPrintable(SkinManager::instance()->currentSkinId()),
			SkinManager::instance()->isDark() ? 1 : 0);
		QWidget* controls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar"));
		QWidget* graph = window.findChild<QWidget*>(QStringLiteral("ModernAnalysisGraph"));
		QBoxLayout* layout = window.findChild<QBoxLayout*>(QStringLiteral("analysisDockLayout"));
		const int centralWidth = window.centralWidget()->width();
		const int dockWidth = dock->width();
		const int controlsWidth = controls != nullptr ? controls->width() : -1;
		const int graphWidth = graph != nullptr ? graph->width() : -1;
		const bool centralProtected = centralWidth * 100 >= window.width() * 55;
		const bool dockBounded = dockWidth * 100 <= window.width() * 45;
		const bool graphUsable = graphWidth >= 300;
		const bool controlsFill = controlsWidth >= graphWidth - 2;
		const bool stacked = layout != nullptr && layout->direction() == QBoxLayout::TopToBottom;

		bool screenshotSaved = screenshotPath.isEmpty();
		if (!screenshotPath.isEmpty())
		{
			QFileInfo screenshotInfo(screenshotPath);
			QDir().mkpath(screenshotInfo.absolutePath());
			const QPixmap shot = window.grab();
			screenshotSaved = shot.save(screenshotPath);
		}

		const bool rightPass = centralProtected && dockBounded && graphUsable
			&& controlsFill && stacked && screenshotSaved;
		fprintf(stderr,
			"Analysis layout test (right): window=%dx%d central=%d dock=%d controls=%d graph=%d "
			"centralProtected=%d dockBounded=%d graphUsable=%d controlsFill=%d stacked=%d screenshot=%d\n",
			window.width(), window.height(), centralWidth, dockWidth, controlsWidth, graphWidth,
			centralProtected ? 1 : 0, dockBounded ? 1 : 0, graphUsable ? 1 : 0,
			controlsFill ? 1 : 0, stacked ? 1 : 0, screenshotSaved ? 1 : 0);

		const bool bottomRequested = QMetaObject::invokeMethod(&window,
			"on_graphPositionComboBox_currentIndexChanged", Qt::DirectConnection,
			Q_ARG(int, 1));
		QTimer::singleShot(250, &window, [&window, dock, rightPass, bottomRequested]() {
			QWidget* bottomControls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar"));
			QBoxLayout* bottomLayout = window.findChild<QBoxLayout*>(QStringLiteral("analysisDockLayout"));
			const bool bottomArea = window.dockWidgetArea(dock) == Qt::BottomDockWidgetArea;
			const bool horizontal = bottomLayout != nullptr
				&& bottomLayout->direction() == QBoxLayout::LeftToRight;
			const bool compactControls = bottomControls != nullptr
				&& bottomControls->maximumWidth() < QWIDGETSIZE_MAX
				&& bottomControls->width() <= bottomControls->maximumWidth();
			fprintf(stderr,
				"Analysis layout test (bottom): area=%d horizontal=%d compactControls=%d\n",
				bottomArea ? 1 : 0, horizontal ? 1 : 0, compactControls ? 1 : 0);
			const bool bottomPass = bottomRequested && bottomArea
				&& horizontal && compactControls;
			const bool rightRestoreRequested = QMetaObject::invokeMethod(&window,
				"on_graphPositionComboBox_currentIndexChanged", Qt::DirectConnection,
				Q_ARG(int, 2));
			QTimer::singleShot(250, &window,
				[&window, dock, rightPass, bottomPass, rightRestoreRequested]() {
					QWidget* restoredControls = window.findChild<QWidget*>(
						QStringLiteral("analysisControlBar"));
					QWidget* restoredGraph = window.findChild<QWidget*>(
						QStringLiteral("ModernAnalysisGraph"));
					QBoxLayout* restoredLayout = window.findChild<QBoxLayout*>(
						QStringLiteral("analysisDockLayout"));
					const bool rightRestored = rightRestoreRequested
						&& window.dockWidgetArea(dock) == Qt::RightDockWidgetArea
						&& restoredLayout != nullptr
						&& restoredLayout->direction() == QBoxLayout::TopToBottom
						&& restoredControls != nullptr && restoredGraph != nullptr
						&& restoredControls->width() >= restoredGraph->width() - 2;
					fprintf(stderr, "Analysis layout test (right restored): pass=%d\n",
						rightRestored ? 1 : 0);
					SkinGalleryDetail::GateVerdict verdict("Analysis layout test");
					verdict.expect(rightPass, QStringLiteral("the dock on the right failed"));
					verdict.expect(bottomPass, QStringLiteral("the dock at the bottom failed"));
					verdict.expect(rightRestored, QStringLiteral("the dock did not return to the right"));
					const int exitCode = verdict.finish();
					bool holdOk = false;
					const int requestedHold = qEnvironmentVariableIntValue(
						"EAPO_ANALYSIS_LAYOUT_HOLD_MS", &holdOk);
					const int holdMs = holdOk ? qBound(0, requestedHold, 30000) : 0;
					if (holdMs > 0)
						QTimer::singleShot(holdMs, &window,
							[exitCode]() { QCoreApplication::exit(exitCode); });
					else
						QCoreApplication::exit(exitCode);
				});
		});
	});
	return true;
}

bool SkinGallery::armVstPanelFeedProbe(MainWindow& window, const QString& durationValue)
{
	bool durationOk = false;
	int durationMs = durationValue.toInt(&durationOk);
	if (!durationOk || durationMs <= 0)
		durationMs = 8000;

	window.showNormal();
	// Pin the window to the primary screen: a restored geometry on another
	// monitor would divorce the screen grab below from the widget rects.
	QScreen* primary = QGuiApplication::primaryScreen();
	window.setGeometry(QRect(primary->availableGeometry().topLeft() + QPoint(60, 60),
		QSize(1280, 900)));
	window.raise();
	window.activateWindow();

	// Let the configuration finish loading before the embed request.
	QTimer::singleShot(1500, &window, [&window, durationMs]() {
		// The session may have restored other configuration tabs; only the
		// active tab's widgets are visible, and the probe file was loaded
		// last, so the visible VST card is the probe's card.
		VSTCardEditor* card = nullptr;
		const QList<VSTCardEditor*> cards = window.findChildren<VSTCardEditor*>();
		for (VSTCardEditor* candidate : cards)
			if (candidate->isVisible())
				card = candidate;
		if (card == nullptr)
		{
			fprintf(stderr, "VstPanelFeedProbe: no visible VST card (%d total)\n",
				int(cards.size()));
			std::fflush(nullptr);
			std::_Exit(1);
		}
		// The wait pumps events, so anything that rebuilds the rows meanwhile
		// (a skin switch) deletes the card found above.
		const QPointer<VSTCardEditor> probedCard = card;
		if (!VSTPluginSession::waitForPendingLoads(30000) || probedCard.isNull())
		{
			fprintf(stderr, "VstPanelFeedProbe: the plug-in load did not finish or its card went away\n");
			std::fflush(nullptr);
			std::_Exit(1);
		}
		if (!QMetaObject::invokeMethod(probedCard.data(), "embedToggled", Qt::DirectConnection, Q_ARG(bool, true)))
		{
			fprintf(stderr, "VstPanelFeedProbe: embed request failed\n");
			std::fflush(nullptr);
			std::_Exit(1);
		}

		// A settle pause for the plug-in view to attach and paint its first
		// frame, then the sampling run.
		QTimer::singleShot(2000, card, [card, durationMs]() {
			struct SampleState
			{
				QImage previous;
				QVector<double> diffs;
			};
			auto state = std::make_shared<SampleState>();
			const int intervalMs = 250;
			const int totalSamples = qMax(4, durationMs / intervalMs);
			QTimer* sampler = new QTimer(card);
			sampler->setInterval(intervalMs);
			QObject::connect(sampler, &QTimer::timeout, card, [card, state, totalSamples, sampler]() {
				// Composited screen pixels, because the plug-in renders into
				// native child windows QWidget::grab cannot see. grabWindow
				// offsets are relative to the screen, not the virtual desktop,
				// and the screen is the one actually containing the card.
				const QPoint globalTopLeft = card->mapToGlobal(QPoint(0, 0));
				QScreen* screen = QGuiApplication::screenAt(
					globalTopLeft + QPoint(card->width() / 2, card->height() / 2));
				if (screen == nullptr)
					screen = QGuiApplication::primaryScreen();
				const QPoint topLeft = globalTopLeft - screen->geometry().topLeft();
				const QPixmap shot = screen->grabWindow(0, topLeft.x(), topLeft.y(),
					card->width(), card->height());
				QImage image = shot.toImage().convertToFormat(QImage::Format_RGB32);
				if (state->previous.isNull())
					fprintf(stderr, "VstPanelFeedProbe: card=%dx%d at %d,%d image=%dx%d screen=%s\n",
						card->width(), card->height(), topLeft.x(), topLeft.y(),
						image.width(), image.height(), qPrintable(screen->name()));
				if (!state->previous.isNull() && state->previous.size() == image.size())
				{
					qint64 total = 0;
					qint64 sampled = 0;
					for (int y = 0; y < image.height(); y += 2)
					{
						const QRgb* current = reinterpret_cast<const QRgb*>(image.constScanLine(y));
						const QRgb* previous = reinterpret_cast<const QRgb*>(state->previous.constScanLine(y));
						for (int x = 0; x < image.width(); x += 2)
						{
							total += qAbs(qRed(current[x]) - qRed(previous[x]))
								+ qAbs(qGreen(current[x]) - qGreen(previous[x]))
								+ qAbs(qBlue(current[x]) - qBlue(previous[x]));
							sampled++;
						}
					}
					state->diffs.append(sampled > 0 ? double(total) / double(sampled) : 0.0);
				}
				state->previous = image;
				if (state->diffs.size() < totalSamples)
					return;

				sampler->stop();
				int activeFrames = 0;
				double maxDiff = 0.0;
				double sum = 0.0;
				QString series;
				for (double diff : state->diffs)
				{
					// A meter strip moving inside a mostly static card keeps
					// the per-sampled-pixel mean small; 0.05 sits well above
					// the measured no-feed noise floor (0.02) and well below
					// the measured feed signal (0.06-0.37).
					if (diff > 0.05)
						activeFrames++;
					maxDiff = qMax(maxDiff, diff);
					sum += diff;
					series += QString::number(diff, 'f', 2) + QLatin1Char(' ');
				}
				const double meanDiff = sum / state->diffs.size();
				// LIVE when a solid share of the sampled intervals moved: a
				// one-off repaint cannot fake a meter, while meter ballistics
				// legitimately hold still between peaks even on a modulated
				// signal.
				const bool live = activeFrames * 4 >= state->diffs.size();
				fprintf(stderr,
					"VstPanelFeedProbe: feedDisabled=%d frames=%d activeFrames=%d meanDiff=%.2f maxDiff=%.2f verdict=%s\n",
					qEnvironmentVariableIsSet("EAPO_DISABLE_PANEL_FEED") ? 1 : 0,
					int(state->diffs.size()), activeFrames, meanDiff, maxDiff, live ? "LIVE" : "STATIC");
				fprintf(stderr, "VstPanelFeedProbe: series=%s\n", qPrintable(series.trimmed()));
				std::fflush(nullptr);
				std::_Exit(0);
			});
			sampler->start();
		});
	});
	return true;
}

// ---------------------------------------------------------------------------
// --skin-metrics-probe (diagnostic): shrink the analysis dock, then walk the
// five skins on the live MainWindow and report the dock's size/minimums and
// which physical font face serves Korean text in the chrome. Not a gate.
// ---------------------------------------------------------------------------

namespace
{
// The action a probe triggers to change the skin and nothing else: the
// window's skin shortcut, which keeps the presentation (cards or rows). The
// Interface menu's own actions each choose a presentation with their skin,
// and carry both in a map.
QAction* findSkinAction(const MainWindow& window, const QString& skinId)
{
	return window.findChild<QAction*>(QStringLiteral("SkinShortcut_%1").arg(skinId), Qt::FindDirectChildrenOnly);
}

void reportFontDatabase()
{
	for (const QString& family : { QStringLiteral("Pretendard"), QStringLiteral("Pretendard Variable"),
		QStringLiteral("EAPO Sans KR"), QStringLiteral("EAPO Sans"), QStringLiteral("EAPO Mono"), QStringLiteral("EAPO Mono K"), QStringLiteral("Malgun Gothic"),
		QStringLiteral("Noto Sans KR"), QStringLiteral("Noto Sans") })
	{
		fprintf(stderr, "  family %s: has=%d private=%d korean=%d styles=",
			qPrintable(family), QFontDatabase::hasFamily(family) ? 1 : 0,
			QFontDatabase::isPrivateFamily(family) ? 1 : 0,
			QFontDatabase::writingSystems(family).contains(QFontDatabase::Korean) ? 1 : 0);
		for (const QString& style : QFontDatabase::styles(family))
			fprintf(stderr, "[%s w%d] ", qPrintable(style), QFontDatabase::weight(family, style));
		fprintf(stderr, "\n");
	}
}

void reportFontMatrix()
{
	const QList<QStringList> lists = {
		{ QStringLiteral("Pretendard") },
		{ QStringLiteral("EAPO Sans KR") },
		{ QStringLiteral("EAPO Sans"), QStringLiteral("EAPO Sans KR") },
		{ QStringLiteral("EAPO Mono"), QStringLiteral("EAPO Mono K"), QStringLiteral("EAPO Sans KR") },
		{ QStringLiteral("EAPO Sans"), QStringLiteral("EAPO Sans KR"), QStringLiteral("Noto Sans KR"),
			QStringLiteral("Noto Sans"), QStringLiteral("Malgun Gothic"), QStringLiteral("Microsoft YaHei"),
			QStringLiteral("sans-serif") }
	};
	for (const QStringList& list : lists)
	{
		for (int weight : { 400, 500, 600, 700 })
		{
			fprintf(stderr, "  matrix [%s] w=%d:", qPrintable(list.join(QLatin1Char(','))), weight);
			for (double pt : { 9.0, 10.0, 10.5, 11.0, 12.0, 14.0 })
			{
				QFont font;
				font.setFamilies(list);
				font.setWeight(QFont::Weight(weight));
				font.setPointSizeF(pt);
				const QRawFont korean = QRawFont::fromFont(font, QFontDatabase::Korean);
				fprintf(stderr, " %.1f=%s/%s", pt, qPrintable(korean.familyName()), qPrintable(korean.styleName()));
			}
			fprintf(stderr, "\n");
		}
	}
}

void reportFace(const char* label, const QWidget* widget)
{
	if (widget == nullptr)
	{
		fprintf(stderr, "    %s: (missing)\n", label);
		return;
	}
	const QFont font = widget->font();
	const QFontInfo info(font);
	const QRawFont latin = QRawFont::fromFont(font, QFontDatabase::Latin);
	const QRawFont korean = QRawFont::fromFont(font, QFontDatabase::Korean);
	fprintf(stderr, "    %s: request=[%s] w=%d pt=%.1f | info=%s w=%d | latin=%s/%s w=%d | korean=%s/%s w=%d\n",
		label, qPrintable(font.families().join(QLatin1Char(','))), int(font.weight()), font.pointSizeF(),
		qPrintable(info.family()), int(info.weight()),
		qPrintable(latin.familyName()), qPrintable(latin.styleName()), int(latin.weight()),
		qPrintable(korean.familyName()), qPrintable(korean.styleName()), int(korean.weight()));
}

void reportFonts(const MainWindow& window)
{
	reportFace("titlebar", window.findChild<QLabel*>(QStringLiteral("TitleBarText")));
	reportFace("menubar", window.findChild<QMenuBar*>());
	reportFace("cardtitle", window.findChild<QLabel*>(QStringLiteral("FilterCardTitle")));
	reportFace("formlabel", window.findChild<QLabel*>(QStringLiteral("AnalysisFormLabel")));
	QLabel probe(QStringLiteral("probe"));
	probe.ensurePolished();
	reportFace("plainlabel", &probe);
}

void reportDockMetrics(const MainWindow& window, const QDockWidget* dock)
{
	const QWidget* contents = dock->widget();
	const QWidget* controls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar"));
	const QWidget* graph = window.findChild<QWidget*>(QStringLiteral("ModernAnalysisGraph"));
	const auto sz = [](const QSize& s) { return QStringLiteral("%1x%2").arg(s.width()).arg(s.height()); };
	fprintf(stderr, "    dock: size=%s minHint=%s min=%s hint=%s\n",
		qPrintable(sz(dock->size())), qPrintable(sz(dock->minimumSizeHint())),
		qPrintable(sz(dock->minimumSize())), qPrintable(sz(dock->sizeHint())));
	if (contents != nullptr)
		fprintf(stderr, "    contents: size=%s minHint=%s min=%s\n",
			qPrintable(sz(contents->size())), qPrintable(sz(contents->minimumSizeHint())),
			qPrintable(sz(contents->minimumSize())));
	if (controls != nullptr)
	{
		fprintf(stderr, "    controls: size=%s minHint=%s hint=%s\n",
			qPrintable(sz(controls->size())), qPrintable(sz(controls->minimumSizeHint())),
			qPrintable(sz(controls->sizeHint())));
		for (const QWidget* child : controls->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
		{
			if (!child->isVisibleTo(controls))
				continue;
			fprintf(stderr, "      %s(%s): size=%s minHint=%s hint=%s\n",
				qPrintable(child->objectName()), child->metaObject()->className(),
				qPrintable(sz(child->size())), qPrintable(sz(child->minimumSizeHint())),
				qPrintable(sz(child->sizeHint())));
		}
	}
	if (graph != nullptr)
		fprintf(stderr, "    graph: size=%s minHint=%s min=%s hint=%s\n",
			qPrintable(sz(graph->size())), qPrintable(sz(graph->minimumSizeHint())),
			qPrintable(sz(graph->minimumSize())), qPrintable(sz(graph->sizeHint())));
}

void settle()
{
	for (int i = 0; i < 4; i++)
		SkinGalleryDetail::settleEvents();
}
}

bool SkinGallery::armSkinMetricsProbe(MainWindow& window)
{
	QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("analysisDockWidget"));
	if (dock == nullptr)
	{
		fprintf(stderr, "Skin metrics probe: required dock is missing\n");
		return false;
	}
	window.showNormal();
	window.resize(1024, 768);
	dock->show();
	QTimer::singleShot(750, &window, [&window, dock]() {
		const QString originalSkin = SkinManager::instance()->currentSkinId();
		const Qt::DockWidgetArea area = window.dockWidgetArea(dock);
		fprintf(stderr, "Skin metrics probe: platform=%s skin=%s dark=%d area=%d appfont=[%s] w=%d\n",
			qPrintable(QGuiApplication::platformName()), qPrintable(originalSkin),
			SkinManager::instance()->isDark() ? 1 : 0, int(area),
			qPrintable(QApplication::font().families().join(QLatin1Char(','))), int(QApplication::font().weight()));
		reportFontDatabase();
		reportFontMatrix();
		const bool vertical = area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea;
		window.resizeDocks({ dock }, { vertical ? 170 : 330 }, vertical ? Qt::Vertical : Qt::Horizontal);
		settle();
		fprintf(stderr, "  after shrink: dock=%dx%d\n", dock->width(), dock->height());
		// Every roster skin, then the first one again after the round trip.
		QStringList walk = SkinThemeData::ids();
		walk.append(walk.first());
		for (const QString& skinId : walk)
		{
			QAction* action = findSkinAction(window, skinId);
			if (action == nullptr)
			{
				fprintf(stderr, "  skin %s: no menu action\n", qPrintable(skinId));
				continue;
			}
			action->trigger();
			settle();
			fprintf(stderr, "  skin %s (active=%s):\n", qPrintable(skinId),
				qPrintable(SkinManager::instance()->currentSkinId()));
			reportDockMetrics(window, dock);
			reportFonts(window);
		}
		// Second pass with the dock on the right, where the minimum WIDTH is
		// what a shrunken dock runs into.
		const QComboBox* positionCombo = window.findChild<QComboBox*>(QStringLiteral("graphPositionComboBox"));
		const int originalPosition = positionCombo != nullptr ? positionCombo->currentIndex() : -1;
		QMetaObject::invokeMethod(&window, "on_graphPositionComboBox_currentIndexChanged",
			Qt::DirectConnection, Q_ARG(int, 2));
		settle();
		window.resizeDocks({ dock }, { 330 }, Qt::Horizontal);
		settle();
		fprintf(stderr, "  right dock after shrink: dock=%dx%d area=%d\n", dock->width(), dock->height(),
			int(window.dockWidgetArea(dock)));
		for (const QString& skinId : walk)
		{
			QAction* action = findSkinAction(window, skinId);
			if (action == nullptr)
				continue;
			action->trigger();
			settle();
			fprintf(stderr, "  right skin %s:\n", qPrintable(skinId));
			reportDockMetrics(window, dock);
		}
		if (originalPosition >= 0)
		{
			QMetaObject::invokeMethod(&window, "on_graphPositionComboBox_currentIndexChanged",
				Qt::DirectConnection, Q_ARG(int, originalPosition));
			settle();
		}
		if (QAction* original = findSkinAction(window, originalSkin))
		{
			original->trigger();
			settle();
		}
		QCoreApplication::exit(0);
	});
	return true;
}

// ---------------------------------------------------------------------------
// --window-shot <outDir> [--window-shot-skins a,b] [--window-shot-modes dark,light]
// [--window-shot-dock bottom|right] [--window-shot-width N] [--window-shot-height N]
// (diagnostic): grabs the live MainWindow, loaded from the positional
// config, once per skin and mode into <outDir>/<skin>_<mode>_window.png.
// The row gallery shows one row at a time; a review of composition (where
// the eye lands, where the light comes from) needs the whole window with a
// realistic config, which is what this renders. The skin and dark actions
// persist the user's choice, so the original pair is restored before exit.
// Judging material, not a gate.
// ---------------------------------------------------------------------------

namespace
{
QAction* findDarkThemeAction(const MainWindow& window)
{
	// The dark action has no object name; its shortcut is the stable handle.
	const QKeySequence darkShortcut(QStringLiteral("Ctrl+Alt+D"));
	for (QAction* action : window.findChildren<QAction*>())
		if (action->isCheckable() && action->shortcut() == darkShortcut)
			return action;
	return nullptr;
}

QString probeOptionValue(const QStringList& arguments, const QString& name, const QString& fallback)
{
	const int index = arguments.indexOf(name);
	return index >= 0 && index + 1 < arguments.size() ? arguments.at(index + 1) : fallback;
}

// Skin swaps rebuild every row and the analysis thread redraws the graph
// asynchronously; a plain settle() grabs half-built windows.
using SkinGalleryDetail::settleFor;
}

bool SkinGallery::armWindowShotProbe(MainWindow& window, const QStringList& arguments)
{
	const QString outPath = probeOptionValue(arguments, QStringLiteral("--window-shot"), QString());
	if (outPath.isEmpty())
	{
		fprintf(stderr, "Window shot: --window-shot needs an output directory\n");
		return false;
	}
	QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("analysisDockWidget"));
	QAction* darkAction = findDarkThemeAction(window);
	if (dock == nullptr || darkAction == nullptr)
	{
		fprintf(stderr, "Window shot: analysis dock or dark theme action is missing\n");
		return false;
	}
	const QStringList skins = probeOptionValue(arguments, QStringLiteral("--window-shot-skins"),
		SkinThemeData::ids().join(QLatin1Char(','))).split(QLatin1Char(','), Qt::SkipEmptyParts);
	const QStringList modes = probeOptionValue(arguments, QStringLiteral("--window-shot-modes"),
		QStringLiteral("dark,light")).split(QLatin1Char(','), Qt::SkipEmptyParts);
	const bool dockRight = probeOptionValue(arguments, QStringLiteral("--window-shot-dock"),
		QStringLiteral("bottom")) == QStringLiteral("right");
	const int width = probeOptionValue(arguments, QStringLiteral("--window-shot-width"), QStringLiteral("1280")).toInt();
	const int height = probeOptionValue(arguments, QStringLiteral("--window-shot-height"), QStringLiteral("820")).toInt();
	// Dock extent (height for bottom, width for right); the default split
	// gives the dock most of a short window and hides the list.
	const int dockSize = probeOptionValue(arguments, QStringLiteral("--window-shot-dock-size"), QStringLiteral("300")).toInt();
	// 1-based card to select by clicking its header, 0 for none.
	const int selectCard = probeOptionValue(arguments, QStringLiteral("--window-shot-select"), QStringLiteral("0")).toInt();
	QDir outDir(outPath);
	if (!outDir.mkpath(QStringLiteral(".")))
	{
		fprintf(stderr, "Window shot: cannot create %s\n", qPrintable(outPath));
		return false;
	}

	window.showNormal();
	window.resize(qMax(640, width), qMax(480, height));
	dock->show();
	QTimer::singleShot(750, &window, [&window, dock, darkAction, skins, modes, dockRight, dockSize, selectCard, outDir]() {
		const QString originalSkin = SkinManager::instance()->currentSkinId();
		const bool originalDark = SkinManager::instance()->isDark();
		QMetaObject::invokeMethod(&window, "on_graphPositionComboBox_currentIndexChanged",
			Qt::DirectConnection, Q_ARG(int, dockRight ? 2 : 1));
		settleFor(600);
		window.resizeDocks({ dock }, { dockSize }, dockRight ? Qt::Horizontal : Qt::Vertical);
		// Without an audio device the analysis has no channel layout and draws
		// a flat line; a fixed stereo layout lets the response show.
		// The toolbar combos share one object name. The device combo is the
		// one without a stereo mask; its first real entry (the heading has
		// no data) gives the analysis a device, and then the layout combo's
		// stereo entry gives it two named channels to draw.
		const QList<QComboBox*> toolbarCombos = window.findChildren<QComboBox*>(QStringLiteral("ToolBarComboBox"));
		for (QComboBox* combo : toolbarCombos)
		{
			if (combo->findData(3) >= 0)
				continue;
			for (int i = 0; i < combo->count(); i++)
			{
				if (combo->itemData(i).isValid())
				{
					// The window listens to activated (a user choice), which
					// setCurrentIndex does not emit.
					combo->setCurrentIndex(i);
					Q_EMIT combo->activated(i);
					break;
				}
			}
		}
		settleFor(300);
		for (QComboBox* combo : toolbarCombos)
		{
			const int stereo = combo->findData(3);
			if (stereo >= 0)
			{
				combo->setCurrentIndex(stereo);
				Q_EMIT combo->activated(stereo);
				fprintf(stderr, "Window shot: layout '%s' (mask %d)\n",
					qPrintable(combo->currentText()), combo->currentData().toInt());
				break;
			}
		}
		// Analyse the loaded file itself, not the install's root config.
		// The .ui name is overridden for skinning (MainWindow renames the
		// analysis form combos), so the source combo is found by its shape:
		// the control bar's two-entry combo whose first entry is config.txt.
		QComboBox* startFrom = nullptr;
		if (QWidget* controls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar")))
		{
			for (QComboBox* combo : controls->findChildren<QComboBox*>())
			{
				if (combo->count() == 2 && combo->itemText(0) == QStringLiteral("config.txt"))
				{
					startFrom = combo;
					break;
				}
			}
		}
		if (startFrom != nullptr)
		{
			startFrom->setCurrentIndex(1);
			Q_EMIT startFrom->activated(1);
			window.startAnalysis();
			settleFor(1500);
			fprintf(stderr, "Window shot: analysis from item %d of %d ('%s')\n", startFrom->currentIndex(),
				startFrom->count(), qPrintable(startFrom->currentText()));
		}
		settleFor(600);
		if (selectCard > 0)
		{
			const QList<QWidget*> headers = window.findChildren<QWidget*>(QStringLiteral("FilterCardHeader"));
			if (selectCard <= headers.size())
			{
				QWidget* header = headers.at(selectCard - 1);
				const QPoint localPos(header->width() / 2, header->height() / 2);
				const QPoint globalPos = header->mapToGlobal(localPos);
				QMouseEvent press(QEvent::MouseButtonPress, QPointF(localPos), QPointF(globalPos),
					Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
				QApplication::sendEvent(header, &press);
				QMouseEvent release(QEvent::MouseButtonRelease, QPointF(localPos), QPointF(globalPos),
					Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
				QApplication::sendEvent(header, &release);
				settleFor(200);
			}
			else
				fprintf(stderr, "Window shot: only %d cards, cannot select %d\n", int(headers.size()), selectCard);
		}
		fprintf(stderr, "Window shot: platform=%s window=%dx%d dock=%s %dpx select=%d\n",
			qPrintable(QGuiApplication::platformName()), window.width(), window.height(),
			dockRight ? "right" : "bottom", dockSize, selectCard);
		int saved = 0;
		for (const QString& skinId : skins)
		{
			QAction* action = findSkinAction(window, skinId);
			if (action == nullptr)
			{
				fprintf(stderr, "  skin %s: no menu action\n", qPrintable(skinId));
				continue;
			}
			for (const QString& mode : modes)
			{
				const bool dark = mode == QStringLiteral("dark");
				if (darkAction->isChecked() != dark)
					darkAction->setChecked(dark);
				action->trigger();
				settleFor(1500);
				const QPixmap shot = window.grab();
				const QString file = outDir.filePath(QStringLiteral("%1_%2_window.png").arg(skinId, mode));
				const bool ok = shot.save(file);
				saved += ok ? 1 : 0;
				fprintf(stderr, "  %s %s: %dx%d %s\n", qPrintable(skinId), qPrintable(mode),
					shot.width(), shot.height(), ok ? "saved" : "NOT SAVED");
			}
		}
		if (darkAction->isChecked() != originalDark)
			darkAction->setChecked(originalDark);
		if (QAction* original = findSkinAction(window, originalSkin))
			original->trigger();
		settleFor(300);
		QCoreApplication::exit(saved == skins.size() * modes.size() ? 0 : 1);
	});
	return true;
}

// ---------------------------------------------------------------------------
// --analysis-dock-test (gate): the analysis dock on the live MainWindow, in
// every skin and both finishes.
//   - The dock is a panel of the window. It has no dock features; a drag on
//     its title leaves it docked where it was; a drag on the separator
//     resizes it, and so does a press on the title's top row, which lies in
//     the reach Qt gives a 1 px separator and shows the resize arrows.
//   - The form's fields are one height (the list's cap height where the skin
//     promises one) from the first paint on: the skin the window started in
//     measures the same before and after the walk through the others.
//   - The control column is as tall as its rows, and a dock at its minimum
//     has no band under the column.
//   - The dock keeps the height dragged on top of its minimum when the
//     base-delay row comes and goes, and across a skin switch.
//   - A window state saved with the dock floating, as earlier versions could
//     save it, brings the dock back docked in its area.
//   - The fullscreen graph fills the window and gives the dock its height
//     back, with a change of reading in between.
//   - On opening, the dock gets its floor plus the stored extra height; with
//     nothing stored, a height the old layout could reach fits the contents
//     and a taller one stays. The window's own show runs that step.
// ---------------------------------------------------------------------------

bool SkinGallery::armAnalysisDockProbe(MainWindow& window)
{
	QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("analysisDockWidget"));
	QAction* darkAction = findDarkThemeAction(window);
	if (dock == nullptr || darkAction == nullptr)
	{
		fprintf(stderr, "Analysis dock test: analysis dock or dark theme action is missing\n");
		return false;
	}

	// The probe walks the skin menu; none of it is the user's choice.
	window.probe().suppressPreferenceWrites();
	window.showNormal();
	window.resize(1100, 760);
	dock->show();
	QTimer::singleShot(750, &window, [&window, dock, darkAction]() {
		SkinGalleryDetail::GateVerdict verdict("Analysis dock test");
		const auto check = [&verdict](bool ok, const QString& what) {
			if (ok)
				return;
			verdict.add(1);
			fprintf(stderr, "  FAIL %s\n", qPrintable(what));
		};

		QMetaObject::invokeMethod(&window, "on_graphPositionComboBox_currentIndexChanged",
			Qt::DirectConnection, Q_ARG(int, 1));
		settleFor(300);
		QWidget* controls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar"));
		QWidget* graph = window.findChild<QWidget*>(QStringLiteral("ModernAnalysisGraph"));
		SegmentedControl* metric = window.findChild<SegmentedControl*>(QStringLiteral("analysisMetricSegment"));
		QBoxLayout* layout = window.findChild<QBoxLayout*>(QStringLiteral("analysisDockLayout"));
		if (controls == nullptr || graph == nullptr || metric == nullptr || layout == nullptr)
		{
			verdict.fail(QStringLiteral("control bar, graph, metric switch or dock layout is missing"));
			QCoreApplication::exit(verdict.finish());
			return;
		}
		// The metric choice is a stored preference; the test reads magnitude
		// and puts the user's choice back before it leaves.
		const int originalMetric = metric->currentIndex();
		metric->setCurrentIndex(0);
		const QString startSkin = SkinManager::instance()->currentSkinId();
		const bool startDark = SkinManager::instance()->isDark();
		fprintf(stderr, "Analysis dock test: platform=%s window=%dx%d start skin=%s dark=%d\n",
			qPrintable(QGuiApplication::platformName()), window.width(), window.height(),
			qPrintable(startSkin), startDark ? 1 : 0);

		const auto park = [&window, dock]() {
			window.resizeDocks({ dock }, { 1 }, Qt::Vertical);
			settleFor(200);
		};

		struct Measure
		{
			int field = -1;
			int column = -1;
			int dockHeight = -1;
		};
		// The dock is parked before this is called.
		const auto measure = [&](const QString& label) {
			Measure result;
			const QList<QComboBox*> combos = controls->findChildren<QComboBox*>(QStringLiteral("AnalysisFormCombo"));
			const QAbstractSpinBox* spin = controls->findChild<QAbstractSpinBox*>(QStringLiteral("AnalysisFormSpin"));
			const int labels = int(controls->findChildren<QLabel*>(QStringLiteral("AnalysisFormLabel")).size());
			if (combos.size() != 3 || spin == nullptr)
			{
				check(false, QStringLiteral("%1: the form has %2 selectors and %3 resolution field (3 and 1 expected)")
					.arg(label).arg(combos.size()).arg(spin != nullptr ? 1 : 0));
				return result;
			}
			result.field = combos.first()->height();
			result.column = controls->height();
			result.dockHeight = dock->height();
			bool level = spin->height() == result.field;
			for (const QComboBox* combo : combos)
				level = level && combo->height() == result.field;
			const int capHeight = SkinManager::instance()->controlContract().listCapHeight;
			const int gap = dock->widget()->height() - (controls->y() + controls->height());
			const int margin = layout->contentsMargins().bottom();
			// The column's rows from the top, for the log: a height that
			// differs between two measurements of one skin names its row.
			QStringList rows;
			int rowTop = -1;
			QList<QWidget*> parts = controls->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
			std::sort(parts.begin(), parts.end(), [](const QWidget* a, const QWidget* b) { return a->y() < b->y(); });
			for (const QWidget* part : std::as_const(parts))
			{
				if (!part->isVisibleTo(controls) || part->y() == rowTop)
					continue;
				rowTop = part->y();
				rows.append(QString::number(part->height()));
			}
			fprintf(stderr, "  %s: fields %d (resolution %d, cap promise %d), column %d (hint %d, rows %s), "
				"dock %d (minimum %d), under the column %d (margin %d)\n",
				qPrintable(label), result.field, spin->height(), capHeight, result.column,
				controls->sizeHint().height(), qPrintable(rows.join(QLatin1Char(' '))),
				result.dockHeight, dock->minimumHeight(), gap, margin);
			check(labels == 4, QStringLiteral("%1: %2 of the four field labels carry the form's name").arg(label).arg(labels));
			check(level, QStringLiteral("%1: the selectors and the resolution field are not one height").arg(label));
			check(capHeight == 0 || result.field == capHeight,
				QStringLiteral("%1: fields are %2 px, the skin's list caps are %3 px").arg(label).arg(result.field).arg(capHeight));
			check(result.column == controls->sizeHint().height(),
				QStringLiteral("%1: the column is not as tall as its rows").arg(label));
			check(result.dockHeight == dock->minimumHeight(),
				QStringLiteral("%1: the parked dock is not at its minimum").arg(label));
			// The graph's own least height may hold the dock open above a
			// shorter column; otherwise only the layout's margin lies below.
			check(gap == margin || graph->height() <= graph->minimumHeight(),
				QStringLiteral("%1: %2 px lie under the column where the margin is %3").arg(label).arg(gap).arg(margin));
			return result;
		};

		// The base-delay row comes with phase and goes with magnitude; the
		// dock's height on top of its minimum stays what it was.
		const auto metricRoundTrip = [&](const QString& label) {
			const int height = dock->height();
			const int extra = height - dock->minimumHeight();
			metric->setCurrentIndex(1);
			settleFor(250);
			const int withRow = dock->height();
			check(dock->minimumHeight() > height - extra,
				QStringLiteral("%1: the base-delay row did not raise the dock's minimum").arg(label));
			check(withRow == dock->minimumHeight() + extra,
				QStringLiteral("%1: with the row the dock is %2, minimum %3 + %4 expected")
					.arg(label).arg(withRow).arg(dock->minimumHeight()).arg(extra));
			metric->setCurrentIndex(0);
			settleFor(250);
			check(dock->height() == height,
				QStringLiteral("%1: the dock was %2 before the row and is %3 after it left").arg(label).arg(height).arg(dock->height()));
			fprintf(stderr, "  %s: dock %d, %d with the base-delay row, %d after it\n",
				qPrintable(label), height, withRow, dock->height());
		};

		const auto sendMouse = [](QWidget* target, QEvent::Type type, const QPoint& local,
			Qt::MouseButton button, Qt::MouseButtons buttons) {
			QMouseEvent event(type, QPointF(local), QPointF(target->mapToGlobal(local)), button, buttons, Qt::NoModifier);
			QApplication::sendEvent(target, &event);
		};
		// Drags the pointer straight up from a pressed place. The press goes
		// to pressTarget, the rest to the window, which holds the pointer once
		// the separator took the press.
		const auto dragUp = [&](QWidget* pressTarget, const QPoint& pressLocal, int distance) {
			const QPoint start = pressTarget == &window ? pressLocal : pressTarget->mapTo(&window, pressLocal);
			sendMouse(pressTarget, QEvent::MouseButtonPress, pressLocal, Qt::LeftButton, Qt::LeftButton);
			for (int step = 1; step <= 8; step++)
			{
				sendMouse(&window, QEvent::MouseMove, start - QPoint(0, distance * step / 8), Qt::NoButton, Qt::LeftButton);
				settleFor(30);
			}
			sendMouse(&window, QEvent::MouseButtonRelease, start - QPoint(0, distance), Qt::LeftButton, Qt::NoButton);
			settleFor(200);
		};

		park();
		check(dock->features() == QDockWidget::NoDockWidgetFeatures,
			QStringLiteral("the dock can still be moved, floated or closed from its title"));
		const Measure atStart = measure(QStringLiteral("%1 %2 at start").arg(startSkin, startDark ? QStringLiteral("dark") : QStringLiteral("light")));
		metricRoundTrip(QStringLiteral("parked"));

		// The drags run in Hardware Rack: its separator is 1 px, the case in
		// which the title's top row shows the resize arrows.
		if (startSkin != QStringLiteral("rack"))
		{
			if (QAction* rack = findSkinAction(window, QStringLiteral("rack")))
			{
				rack->trigger();
				settleFor(500);
			}
			park();
		}

		// A drag on the title.
		{
			const int height = dock->height();
			const QPoint titlePoint(dock->width() / 2, qMax(3, dock->widget()->y() / 2));
			sendMouse(dock, QEvent::MouseButtonPress, titlePoint, Qt::LeftButton, Qt::LeftButton);
			for (int step = 1; step <= 8; step++)
			{
				sendMouse(dock, QEvent::MouseMove, titlePoint + QPoint(step * 12, -step * 10), Qt::NoButton, Qt::LeftButton);
				settleFor(30);
			}
			sendMouse(dock, QEvent::MouseButtonRelease, titlePoint + QPoint(96, -80), Qt::LeftButton, Qt::NoButton);
			settleFor(200);
			const bool docked = !dock->isFloating() && window.dockWidgetArea(dock) == Qt::BottomDockWidgetArea;
			fprintf(stderr, "  title drag: floating=%d area=%d dock %d -> %d\n", dock->isFloating() ? 1 : 0,
				int(window.dockWidgetArea(dock)), height, dock->height());
			check(docked, QStringLiteral("a drag on the title took the dock out of the bottom area"));
			if (dock->isFloating())
			{
				dock->setFloating(false);
				settleFor(200);
			}
			check(dock->height() == height, QStringLiteral("a drag on the title changed the dock's height"));
		}

		// A drag on the separator, and on the title's top row inside a 1 px
		// separator's reach.
		const int extent = window.style()->pixelMetric(QStyle::PM_DockWidgetSeparatorExtent, nullptr, &window);
		{
			const int height = dock->height();
			dragUp(&window, QPoint(dock->x() + dock->width() / 2, dock->y() - (extent + 1) / 2), 40);
			fprintf(stderr, "  separator drag (extent %d): dock %d -> %d\n", extent, height, dock->height());
			check(!dock->isFloating() && qAbs(dock->height() - (height + 40)) <= 2,
				QStringLiteral("a 40 px drag on the separator left the dock at %1 from %2").arg(dock->height()).arg(height));
		}
		check(extent == 1, QStringLiteral("Hardware Rack's separator is %1 px; the title-row drag needs the 1 px case").arg(extent));
		if (extent == 1)
		{
			const int height = dock->height();
			dragUp(dock, QPoint(dock->width() / 2, 1), 30);
			fprintf(stderr, "  title top row drag: floating=%d dock %d -> %d\n", dock->isFloating() ? 1 : 0, height, dock->height());
			check(!dock->isFloating() && qAbs(dock->height() - (height + 30)) <= 2,
				QStringLiteral("a 30 px drag from the title's top row left the dock at %1 from %2, floating=%3")
					.arg(dock->height()).arg(height).arg(dock->isFloating() ? 1 : 0));
			if (dock->isFloating())
			{
				dock->setFloating(false);
				settleFor(200);
			}
		}
		metricRoundTrip(QStringLiteral("dragged taller"));

		// The graph filling the window (Fullscreen graph) and coming back: the
		// dock returns to the height it had, and what it had on top of its floor
		// while it filled the window is not taken for a dragged height.
		{
			const int height = dock->height();
			QMetaObject::invokeMethod(&window, "toggleGraphFullscreen", Qt::DirectConnection);
			settleFor(300);
			const int filling = dock->height();
			metric->setCurrentIndex(1);
			settleFor(250);
			metric->setCurrentIndex(0);
			settleFor(250);
			QMetaObject::invokeMethod(&window, "toggleGraphFullscreen", Qt::DirectConnection);
			settleFor(300);
			fprintf(stderr, "  fullscreen graph: dock %d, %d filling the window, %d after\n", height, filling, dock->height());
			check(filling > height, QStringLiteral("the fullscreen graph did not fill the window (%1 from %2)").arg(filling).arg(height));
			check(dock->height() == height,
				QStringLiteral("the dock was %1 before the fullscreen graph and is %2 after it").arg(height).arg(dock->height()));
		}

		// The walk through the skins. The dragged height is carried over the
		// first switch, then each skin is measured parked.
		const int carried = dock->height() - dock->minimumHeight();
		bool firstSwitch = true;
		const auto apply = [&](const QString& skinId, bool dark) {
			QAction* action = findSkinAction(window, skinId);
			if (action == nullptr)
			{
				check(false, QStringLiteral("skin %1 has no menu action").arg(skinId));
				return false;
			}
			if (darkAction->isChecked() != dark)
				darkAction->setChecked(dark);
			action->trigger();
			settleFor(500);
			return true;
		};
		for (const QString& skinId : SkinThemeData::ids())
		{
			for (bool dark : { true, false })
			{
				if (skinId == startSkin && dark == startDark)
					continue;
				if (!apply(skinId, dark))
					continue;
				const QString label = QStringLiteral("%1 %2").arg(skinId, dark ? QStringLiteral("dark") : QStringLiteral("light"));
				if (firstSwitch)
				{
					firstSwitch = false;
					check(dock->height() == dock->minimumHeight() + carried,
						QStringLiteral("%1: the dock is %2 after the switch, minimum %3 + %4 expected")
							.arg(label).arg(dock->height()).arg(dock->minimumHeight()).arg(carried));
				}
				park();
				measure(label);
			}
		}
		if (apply(startSkin, startDark))
		{
			park();
			const Measure atEnd = measure(QStringLiteral("%1 %2 again").arg(startSkin, startDark ? QStringLiteral("dark") : QStringLiteral("light")));
			check(atEnd.field == atStart.field && atEnd.column == atStart.column && atEnd.dockHeight == atStart.dockHeight,
				QStringLiteral("the start skin measured fields %1, column %2, dock %3 at start and %4, %5, %6 after the walk")
					.arg(atStart.field).arg(atStart.column).arg(atStart.dockHeight)
					.arg(atEnd.field).arg(atEnd.column).arg(atEnd.dockHeight));
		}

		// A stored state with the dock floating. The dock is floated by code
		// to make one, then the state goes through the step the window runs
		// when it opens, followed by the placement that step is followed by.
		{
			MainWindow::Probe probe = window.probe();
			dock->setFloating(true);
			settleFor(200);
			const bool floated = dock->isFloating();
			const QByteArray floatingState = probe.windowState();
			dock->setFloating(false);
			settleFor(200);
			probe.restoreWindowState(floatingState);
			settleFor(200);
			const bool dockedByRestore = !dock->isFloating();
			QMetaObject::invokeMethod(&window, "on_graphPositionComboBox_currentIndexChanged",
				Qt::DirectConnection, Q_ARG(int, 1));
			settleFor(300);
			fprintf(stderr, "  stored floating state: floated=%d, floating after the restore=%d, area=%d, visible=%d\n",
				floated ? 1 : 0, dock->isFloating() ? 1 : 0, int(window.dockWidgetArea(dock)), dock->isVisible() ? 1 : 0);
			check(floated, QStringLiteral("the dock could not be floated to store that state"));
			check(dockedByRestore && !dock->isFloating() && dock->isVisible()
				&& window.dockWidgetArea(dock) == Qt::BottomDockWidgetArea,
				QStringLiteral("a stored state with the dock floating did not bring it back docked at the bottom"));
		}

		// The height the dock is given when the window opens.
		{
			MainWindow::Probe probe = window.probe();
			park();
			const int floor = dock->height();
			const auto openedFrom = [&](int restoredHeight, const QVariant& stored) {
				window.resizeDocks({ dock }, { restoredHeight }, Qt::Vertical);
				settleFor(200);
				probe.restoreAnalysisDockHeight(stored);
				settleFor(200);
				return dock->height();
			};
			const int ceiling = EditorSettings::LegacyAnalysisDockCeiling;
			const int legacyLow = openedFrom(floor + 60, QVariant());
			const int legacyTall = openedFrom(ceiling + 40, QVariant());
			const int storedExtra = openedFrom(floor, QVariant(70));
			const int storedZero = openedFrom(floor + 120, QVariant(0));
			// The same step as the window's own show runs it. The test window
			// reads no stored value of the user's and takes zero.
			window.resizeDocks({ dock }, { floor + 90 }, Qt::Vertical);
			settleFor(200);
			const int beforeShow = dock->height();
			probe.rearmAnalysisDockHeightRestore();
			window.hide();
			settleFor(100);
			window.show();
			settleFor(400);
			const int afterShow = dock->height();
			fprintf(stderr, "  on opening (floor %d): nothing stored %d -> %d and %d -> %d, stored 70 -> %d, stored 0 from %d -> %d, "
				"through a show %d -> %d\n",
				floor, floor + 60, legacyLow, ceiling + 40, legacyTall, storedExtra, floor + 120, storedZero,
				beforeShow, afterShow);
			check(legacyLow == floor, QStringLiteral("with nothing stored a dock of %1 opened at %2, floor %3 expected")
				.arg(floor + 60).arg(legacyLow).arg(floor));
			check(legacyTall == ceiling + 40, QStringLiteral("with nothing stored a dock of %1 opened at %2")
				.arg(ceiling + 40).arg(legacyTall));
			check(storedExtra == floor + 70, QStringLiteral("a stored extra of 70 opened the dock at %1, %2 expected")
				.arg(storedExtra).arg(floor + 70));
			check(storedZero == floor, QStringLiteral("a stored extra of 0 opened the dock at %1, floor %2 expected")
				.arg(storedZero).arg(floor));
			check(beforeShow == floor + 90 && afterShow == floor,
				QStringLiteral("the window's show took the dock from %1 to %2, floor %3 expected")
					.arg(beforeShow).arg(afterShow).arg(floor));
		}

		metric->setCurrentIndex(originalMetric);
		settleFor(100);
		QCoreApplication::exit(verdict.finish());
	});
	return true;
}

// ---------------------------------------------------------------------------
// --analysis-latency-test <iterations> [--analysis-latency-device substring]
// (diagnostic): measures the real instant-save and analysis path. The loaded
// file is restored byte-for-byte before the process exits.
// ---------------------------------------------------------------------------

bool SkinGallery::armAnalysisLatencyProbe(MainWindow& window, const QStringList& arguments)
{
	struct Sample
	{
		double totalMs = -1.0;
		double saveWaitMs = -1.0;
		double queueWaitMs = -1.0;
		double initializationMs = -1.0;
		double processingMs = -1.0;
		double panelMs = -1.0;
	};
	enum class Phase
	{
		Warmup,
		Idle,
		Regular,
		Burst,
		Done
	};
	struct State
	{
		MainWindow* window = nullptr;
		QCheckBox* instantMode = nullptr;
		FilterTable* table = nullptr;
		FilterTable::Item* probeItem = nullptr;
		QString configPath;
		QByteArray originalBytes;
		QElapsedTimer timer;
		Sample current;
		QVector<Sample> samples;
		Phase phase = Phase::Warmup;
		int iterations = 10;
		bool paramsSeen = false;
		bool lowValue = false;
		bool originalInstantMode = false;
		bool finished = false;
	};

	bool iterationsOk = false;
	int iterations = probeOptionValue(arguments, QStringLiteral("--analysis-latency-test"),
		QStringLiteral("10")).toInt(&iterationsOk);
	if (!iterationsOk || iterations <= 0)
		iterations = 10;

	MainWindow::Probe probe = window.probe();
	FilterTable* table = probe.currentFilterTable();
	QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("analysisDockWidget"));
	QCheckBox* instantMode = probe.instantModeControl();
	QComboBox* deviceCombo = probe.deviceControl();
	if (table == nullptr || dock == nullptr || instantMode == nullptr)
	{
		fprintf(stderr, "Analysis latency: loaded table, analysis dock, or instant-mode control is missing\n");
		return false;
	}

	QFile source(table->getConfigPath());
	if (!source.open(QIODevice::ReadOnly))
	{
		fprintf(stderr, "Analysis latency: cannot read %s\n", qPrintable(table->getConfigPath()));
		return false;
	}

	auto state = std::make_shared<State>();
	state->window = &window;
	state->table = table;
	state->configPath = table->getConfigPath();
	state->originalBytes = source.readAll();
	state->iterations = iterations;
	state->instantMode = instantMode;
	state->originalInstantMode = instantMode->isChecked();
	probe.suppressPreferenceWrites();

	QSpinBox* resolution = window.findChild<QSpinBox*>(QStringLiteral("AnalysisFormSpin"));
	fprintf(stderr, "Analysis latency: resolution=%d block=%d\n",
		resolution != nullptr ? resolution->value() : -1,
		AnalysisThread::kAnalysisBlockFrames);

	auto finish = [state](int requestedExitCode) {
		if (state->finished)
			return;
		state->finished = true;
		state->phase = Phase::Done;
		state->instantMode->setChecked(state->originalInstantMode);

		int exitCode = requestedExitCode;
		QFile restore(state->configPath);
		if (!restore.open(QIODevice::WriteOnly | QIODevice::Truncate)
			|| restore.write(state->originalBytes) != state->originalBytes.size())
		{
			fprintf(stderr, "Analysis latency: failed to restore %s\n", qPrintable(state->configPath));
			exitCode = 1;
		}
		else
		{
			restore.close();
			fprintf(stderr, "Analysis latency: restored %s (%lld bytes)\n",
				qPrintable(state->configPath), static_cast<long long>(state->originalBytes.size()));
		}
		std::fflush(nullptr);
		QCoreApplication::exit(exitCode);
	};

	auto applyEdit = [state]() {
		if (state->probeItem == nullptr)
		{
			state->lowValue = true;
			state->probeItem = state->table->addLine(QStringLiteral("Preamp: -0.1 dB"));
			return;
		}
		state->lowValue = !state->lowValue;
		state->table->setLineText(state->probeItem, state->lowValue
			? QStringLiteral("Preamp: -0.1 dB") : QStringLiteral("Preamp: -0.2 dB"));
	};

	auto printSummary = [state]() {
		auto triplet = [state](auto member) {
			QVector<double> values;
			values.reserve(state->samples.size());
			for (const Sample& sample : state->samples)
				values.append(sample.*member);
			std::sort(values.begin(), values.end());
			const int middle = values.size() / 2;
			const double median = values.size() % 2 == 0
				? (values[middle - 1] + values[middle]) / 2.0 : values[middle];
			return std::array<double, 3>{ values.first(), median, values.last() };
		};
		const auto total = triplet(&Sample::totalMs);
		const auto save = triplet(&Sample::saveWaitMs);
		const auto queue = triplet(&Sample::queueWaitMs);
		const auto init = triplet(&Sample::initializationMs);
		const auto processing = triplet(&Sample::processingMs);
		const auto panel = triplet(&Sample::panelMs);
		fprintf(stderr,
			"Analysis latency summary min/median/max: total=%.1f/%.1f/%.1f save=%.1f/%.1f/%.1f "
			"queue=%.1f/%.1f/%.1f init=%.1f/%.1f/%.1f processing=%.1f/%.1f/%.1f panel=%.1f/%.1f/%.1f ms\n",
			total[0], total[1], total[2], save[0], save[1], save[2],
			queue[0], queue[1], queue[2], init[0], init[1], init[2],
			processing[0], processing[1], processing[2], panel[0], panel[1], panel[2]);
	};

	auto beginRegular = std::make_shared<std::function<void()>>();
	*beginRegular = [state, applyEdit]() {
		state->phase = Phase::Regular;
		state->current = Sample{};
		state->paramsSeen = false;
		state->timer.restart();
		applyEdit();
	};

	auto beginBurst = std::make_shared<std::function<void()>>();
	*beginBurst = [state, applyEdit]() {
		state->phase = Phase::Idle;
		for (int edit = 0; edit < 5; edit++)
		{
			QTimer::singleShot(edit * 80, state->window, [state, applyEdit, edit]() {
				if (state->finished)
					return;
				if (edit == 4)
				{
					state->phase = Phase::Burst;
					state->current = Sample{};
					state->paramsSeen = false;
					state->timer.restart();
				}
				applyEdit();
			});
		}
	};

	probe.onSaveStarted([state]() {
		if ((state->phase == Phase::Regular || state->phase == Phase::Burst)
			&& state->current.saveWaitMs < 0.0)
		{
			state->current.saveWaitMs = state->timer.nsecsElapsed() / 1e6;
		}
	});
	probe.onAnalysisParametersSet([state]() {
		if (state->phase == Phase::Warmup)
		{
			state->paramsSeen = true;
			return;
		}
		if (state->phase != Phase::Regular && state->phase != Phase::Burst)
			return;
		const double nowMs = state->timer.nsecsElapsed() / 1e6;
		state->current.queueWaitMs = state->current.saveWaitMs >= 0.0
			? nowMs - state->current.saveWaitMs : nowMs;
		state->paramsSeen = true;
	});
	probe.onAnalysisPanelUpdated([state, beginRegular, beginBurst, printSummary, finish](
		double initializationMs, double processingMs, double panelMs) {
		if (state->phase == Phase::Warmup)
		{
			if (!state->paramsSeen)
				return;
			state->phase = Phase::Idle;
			fprintf(stderr, "Analysis latency: warmup complete; iterations=%d\n", state->iterations);
			QTimer::singleShot(100, state->window, *beginRegular);
			return;
		}
		if ((state->phase != Phase::Regular && state->phase != Phase::Burst) || !state->paramsSeen)
			return;

		state->current.totalMs = state->timer.nsecsElapsed() / 1e6;
		state->current.initializationMs = initializationMs;
		state->current.processingMs = processingMs;
		state->current.panelMs = panelMs;
		if (state->phase == Phase::Regular)
		{
			state->samples.append(state->current);
			const Sample& sample = state->samples.last();
			fprintf(stderr,
				"Analysis latency edit %d: total=%.1f save=%.1f queue=%.1f init=%.1f processing=%.1f panel=%.1f ms\n",
				int(state->samples.size()), sample.totalMs, sample.saveWaitMs,
				sample.queueWaitMs, sample.initializationMs, sample.processingMs, sample.panelMs);
			state->phase = Phase::Idle;
			if (state->samples.size() < state->iterations)
				QTimer::singleShot(100, state->window, *beginRegular);
			else
			{
				printSummary();
				QTimer::singleShot(100, state->window, *beginBurst);
			}
			return;
		}

		const Sample sample = state->current;
		fprintf(stderr,
			"Analysis latency burst (5 edits, 80 ms apart; last edit to curve): total=%.1f save=%.1f "
			"queue=%.1f init=%.1f processing=%.1f panel=%.1f ms\n",
			sample.totalMs, sample.saveWaitMs, sample.queueWaitMs,
			sample.initializationMs, sample.processingMs, sample.panelMs);
		finish(0);
	});

	window.showNormal();
	dock->show();
	const QString deviceSubstring = probeOptionValue(arguments,
		QStringLiteral("--analysis-latency-device"), QString());
	int selectedDevice = -1;
	if (!deviceSubstring.isEmpty())
	{
		for (int i = 0; i < deviceCombo->count(); i++)
		{
			if (deviceCombo->itemData(i).isValid()
				&& deviceCombo->itemText(i).contains(deviceSubstring, Qt::CaseInsensitive))
			{
				selectedDevice = i;
				break;
			}
		}
	}
	if (selectedDevice < 0)
	{
		for (int i = 0; i < deviceCombo->count(); i++)
		{
			if (deviceCombo->itemData(i).isValid())
			{
				selectedDevice = i;
				break;
			}
		}
		if (!deviceSubstring.isEmpty())
			fprintf(stderr, "Analysis latency: device containing '%s' not found; using first real entry\n",
				qPrintable(deviceSubstring));
	}
	if (selectedDevice < 0)
	{
		fprintf(stderr, "Analysis latency: no real device entry is available\n");
		finish(1);
		return true;
	}
	deviceCombo->setCurrentIndex(selectedDevice);
	Q_EMIT deviceCombo->activated(selectedDevice);
	fprintf(stderr, "Analysis latency: device='%s'\n",
		qPrintable(deviceCombo->currentText()));

	QComboBox* startFrom = nullptr;
	if (QWidget* controls = window.findChild<QWidget*>(QStringLiteral("analysisControlBar")))
	{
		for (QComboBox* combo : controls->findChildren<QComboBox*>())
		{
			if (combo->count() == 2 && combo->itemText(0) == QStringLiteral("config.txt"))
			{
				startFrom = combo;
				break;
			}
		}
	}
	if (startFrom == nullptr)
	{
		fprintf(stderr, "Analysis latency: analysis source control is missing\n");
		finish(1);
		return true;
	}
	startFrom->setCurrentIndex(1);
	Q_EMIT startFrom->activated(1);
	instantMode->setChecked(true);
	window.startAnalysis();

	QTimer::singleShot(180000, &window, [state, finish]() {
		if (!state->finished)
		{
			fprintf(stderr, "Analysis latency: timed out\n");
			finish(1);
		}
	});
	return true;
}

namespace
{
// A key can make the card rebuild and delete the editor it was typed into,
// so every event checks that the target still exists.
void sendKey(const QPointer<QWidget>& target, QEvent::Type type, int key, const QString& text)
{
	if (target.isNull())
		return;
	QKeyEvent event(type, key, Qt::NoModifier, text);
	QApplication::sendEvent(target, &event);
}

void typeInto(QWidget* widget, const QString& text)
{
	const QPointer<QWidget> target(widget);
	for (const QChar ch : text)
	{
		sendKey(target, QEvent::KeyPress, 0, QString(ch));
		sendKey(target, QEvent::KeyRelease, 0, QString(ch));
	}
}

void pressKey(QWidget* widget, int key)
{
	const QPointer<QWidget> target(widget);
	sendKey(target, QEvent::KeyPress, key, QString());
	sendKey(target, QEvent::KeyRelease, key, QString());
}

// How the first card (a Preamp at -3 dB) is changed to -7.5 dB.
enum class CloseSaveEdit
{
	// Turned on the card's knob.
	Knob,
	// Typed into the value field or the raw-line editor and confirmed with
	// Enter.
	ValueEntered,
	RawEntered,
	// Typed into the same editors and left there, still focused: what the
	// user has when they go straight for the close button or Ctrl+S (#459).
	ValueTyped,
	RawTyped,
	// Opened the value field by double-clicking it, left it as it was and
	// turned the knob. The open field held the old value and wrote it back
	// when it lost the focus, so the close prompt's Save stored the old
	// value (#459).
	ValueOpenedKnob
};

struct CloseSaveCase
{
	const char* name;
	CloseSaveEdit edit;
	bool instantMode;
	// Saves with the toolbar's Save action (Ctrl+S) before closing, instead
	// of answering the close prompt.
	bool saveAction;
};

bool applyCloseSaveEdit(FilterTable* table, CloseSaveEdit edit)
{
	const QString gain = QStringLiteral("-7.5");
	switch (edit)
	{
	case CloseSaveEdit::Knob:
		if (AudioKnob* knob = table->findChild<AudioKnob*>(QStringLiteral("PreampCardKnob")))
		{
			knob->setValue(-75);
			return true;
		}
		return false;
	case CloseSaveEdit::ValueEntered:
	case CloseSaveEdit::ValueTyped:
		if (EditableValue* value = table->findChild<EditableValue*>(QStringLiteral("PreampCardValue")))
		{
			QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(5, 5), value->mapToGlobal(QPointF(5, 5)),
				Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QApplication::sendEvent(value, &doubleClick);
			QLineEdit* field = value->findChild<QLineEdit*>(QStringLiteral("EditableValueEditor"));
			if (field == nullptr || !field->hasFocus())
				return false;
			field->selectAll();
			typeInto(field, gain);
			if (edit == CloseSaveEdit::ValueEntered)
				pressKey(field, Qt::Key_Return);
			return true;
		}
		return false;
	case CloseSaveEdit::RawEntered:
	case CloseSaveEdit::RawTyped:
		if (FilterCardRow* row = table->findChild<FilterCardRow*>())
		{
			// The raw-line toggle is the header's only checkable action.
			for (QToolButton* button : row->findChildren<QToolButton*>())
			{
				if (button->isCheckable() && button->property("headerAction").toBool())
					button->click();
			}
			QLineEdit* raw = row->findChild<QLineEdit*>(QStringLiteral("FilterCardRawEditor"));
			if (raw == nullptr || !raw->hasFocus())
				return false;
			raw->selectAll();
			typeInto(raw, QStringLiteral("Preamp: ") + gain + QStringLiteral(" dB"));
			if (edit == CloseSaveEdit::RawEntered)
				pressKey(raw, Qt::Key_Return);
			return true;
		}
		return false;
	case CloseSaveEdit::ValueOpenedKnob:
	{
		EditableValue* value = table->findChild<EditableValue*>(QStringLiteral("PreampCardValue"));
		AudioKnob* knob = table->findChild<AudioKnob*>(QStringLiteral("PreampCardKnob"));
		if (value == nullptr || knob == nullptr)
			return false;
		QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(5, 5), value->mapToGlobal(QPointF(5, 5)),
			Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(value, &doubleClick);
		const QLineEdit* field = value->findChild<QLineEdit*>(QStringLiteral("EditableValueEditor"));
		if (field == nullptr || !field->hasFocus())
			return false;
		knob->setValue(-75);
		return true;
	}
	}
	return false;
}

QString readConfigText(const QString& path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}
}

int SkinGallery::runCloseSaveTest()
{
	qWarning("CloseSaveTest: starting");
	SkinGalleryDetail::GateVerdict verdict("CloseSaveTest");
	const CloseSaveCase cases[] = {
		{ "knob", CloseSaveEdit::Knob, false, false },
		{ "value-entered", CloseSaveEdit::ValueEntered, false, false },
		{ "raw-entered", CloseSaveEdit::RawEntered, false, false },
		{ "value-typed", CloseSaveEdit::ValueTyped, false, false },
		{ "raw-typed", CloseSaveEdit::RawTyped, false, false },
		{ "value-typed-instant", CloseSaveEdit::ValueTyped, true, false },
		{ "value-typed-save-action", CloseSaveEdit::ValueTyped, false, true },
		{ "value-opened-knob", CloseSaveEdit::ValueOpenedKnob, false, false },
		{ "value-opened-knob-save-action", CloseSaveEdit::ValueOpenedKnob, false, true },
	};
	const auto firstLine = [](const QString& text) {
		return text.section(QLatin1Char('\n'), 0, 0).trimmed();
	};

	QTemporaryDir configDir;
	if (!configDir.isValid())
	{
		verdict.fail(QStringLiteral("no temporary directory"));
		return verdict.finish();
	}
	// The windows close one after another; none of them ends the session.
	qApp->setQuitOnLastWindowClosed(false);

	for (const CloseSaveCase& testCase : cases)
	{
		const QString path = QDir::toNativeSeparators(
			configDir.filePath(QStringLiteral("%1.txt").arg(QLatin1String(testCase.name))));
		{
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) || file.write("Preamp: -3 dB\r\nDelay: 1 ms\r\n") < 0)
			{
				qWarning("CloseSaveTest: %s cannot write its configuration", testCase.name);
				verdict.add(1);
				continue;
			}
		}

		QStringList problems;
		int prompts = 0;
		bool closed = false;
		QString afterSaveAction;
		{
			// The live-window probe mode: no saved geometry, dock layout or
			// open files are read, and the session writes no preferences.
			MainWindow window(QDir(configDir.path()), nullptr, nullptr, true);
			MainWindow::Probe probe = window.probe();
			probe.suppressPreferenceWrites();
			probe.instantModeControl()->setChecked(testCase.instantMode);
			window.load(path);
			window.show();
			window.activateWindow();
			QCoreApplication::processEvents();

			FilterTable* table = probe.currentFilterTable();
			if (table == nullptr || !applyCloseSaveEdit(table, testCase.edit))
				problems << QStringLiteral("the Preamp card's controls were not found as expected");
			QCoreApplication::processEvents();

			if (testCase.saveAction)
			{
				if (QAction* save = window.findChild<QAction*>(QStringLiteral("actionSave")))
					save->trigger();
				afterSaveAction = readConfigText(path);
			}

			// Answers the unsaved-changes prompt with Save, as the user did.
			QTimer answer;
			answer.setInterval(20);
			QObject::connect(&answer, &QTimer::timeout, [&prompts]() {
				QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
				if (box == nullptr)
					return;
				++prompts;
				if (QAbstractButton* save = box->button(QMessageBox::Save))
					save->click();
			});
			answer.start();
			closed = window.close();
			answer.stop();
		}
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QCoreApplication::processEvents();

		const QString onDisk = readConfigText(path);
		// Instant mode and the Save action leave nothing unsaved, so only the
		// other cases are asked about.
		const int expectedPrompts = testCase.instantMode || testCase.saveAction ? 0 : 1;
		if (!closed)
			problems << QStringLiteral("the window refused to close");
		if (prompts != expectedPrompts)
			problems << QStringLiteral("%1 unsaved-changes prompt(s), expected %2").arg(prompts).arg(expectedPrompts);
		const QString expected = QStringLiteral("Preamp: -7.5 dB");
		if (testCase.saveAction && firstLine(afterSaveAction) != expected)
			problems << QStringLiteral("the Save action wrote '%1'").arg(firstLine(afterSaveAction));
		if (firstLine(onDisk) != expected)
			problems << QStringLiteral("the file on disk starts '%1', expected '%2'").arg(firstLine(onDisk), expected);
		if (!onDisk.contains(QStringLiteral("Delay: 1 ms")))
			problems << QStringLiteral("the file on disk lost its second line");

		if (problems.isEmpty())
		{
			qWarning("CloseSaveTest: %s ok", testCase.name);
		}
		else
		{
			verdict.add(1);
			qWarning("CloseSaveTest: %s FAIL: %s (file: %s)", testCase.name,
				qPrintable(problems.join(QStringLiteral("; "))), qPrintable(onDisk.simplified()));
		}
	}

	return verdict.finish();
}

namespace
{
// The sweep drives only a card's body: the header's buttons, the raw-line
// editor and an EditableValue's own field are reached by other routes.
bool sweepSkips(const QWidget* widget)
{
	return widget->property("headerAction").isValid() || widget->property("powerToggle").isValid()
		|| widget->objectName() == QStringLiteral("FilterCardRawEditor")
		|| widget->objectName() == QStringLiteral("EditableValueEditor");
}

template<typename T>
QList<T*> sweepBodyWidgets(const FilterCardRow* row)
{
	QList<T*> result;
	for (T* widget : row->findChildren<T*>())
	{
		if (!widget->isVisible() || !widget->isEnabled() || sweepSkips(widget))
			continue;
		// A spin box's or combo's own line edit is driven through its owner.
		if (qobject_cast<QAbstractSpinBox*>(widget->parentWidget()) != nullptr
			|| qobject_cast<QComboBox*>(widget->parentWidget()) != nullptr)
			continue;
		result.append(widget);
	}
	return result;
}

void openEditableValue(EditableValue* value)
{
	QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(5, 5), value->mapToGlobal(QPointF(5, 5)),
		Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(value, &doubleClick);
}

QAbstractSlider* firstValueSlider(const FilterCardRow* row)
{
	// QAbstractSlider also includes scroll bars. A narrow body can expose
	// one before its value controls, but scrolling is not a parameter edit.
	for (QAbstractSlider* slider : sweepBodyWidgets<QAbstractSlider>(row))
	{
		if (qobject_cast<QSlider*>(slider) != nullptr || qobject_cast<QDial*>(slider) != nullptr)
			return slider;
	}
	return nullptr;
}

// A drag's worth of change on the first slider (knob), with the press and
// release a real drag sends.
bool turnFirstSlider(const FilterCardRow* row)
{
	QAbstractSlider* slider = firstValueSlider(row);
	if (slider == nullptr)
		return false;
	const int step = qMax(1, (slider->maximum() - slider->minimum()) / 10);
	const int target = slider->value() + step <= slider->maximum() ? slider->value() + step : slider->value() - step;
	slider->setSliderDown(true);
	slider->setValue(target);
	slider->setSliderDown(false);
	return true;
}

bool sweepSlider(const FilterCardRow* row)
{
	QAbstractSlider* slider = firstValueSlider(row);
	if (slider != nullptr && (slider->focusPolicy() & Qt::ClickFocus))
		slider->setFocus(Qt::MouseFocusReason);
	return turnFirstSlider(row);
}

QString spinTargetText(QAbstractSpinBox* spin)
{
	if (const QDoubleSpinBox* box = qobject_cast<QDoubleSpinBox*>(spin))
	{
		const double step = 3 * qMax(box->singleStep(), 1.0);
		const double target = box->value() + step <= box->maximum() ? box->value() + step : box->value() - step;
		return box->locale().toString(target, 'f', box->decimals());
	}
	if (const QSpinBox* box = qobject_cast<QSpinBox*>(spin))
		return box->locale().toString(box->value() + 3 <= box->maximum() ? box->value() + 3 : box->value() - 3);
	return QString();
}

bool sweepSpin(const FilterCardRow* row, bool typed, bool enter)
{
	const QList<QAbstractSpinBox*> spins = sweepBodyWidgets<QAbstractSpinBox>(row);
	if (spins.isEmpty())
		return false;
	QAbstractSpinBox* spin = spins.first();
	spin->setFocus(Qt::MouseFocusReason);
	if (!typed)
	{
		spin->stepBy(3);
		return true;
	}
	QLineEdit* edit = spin->findChild<QLineEdit*>();
	const QString text = spinTargetText(spin);
	if (edit == nullptr || text.isEmpty())
		return false;
	edit->selectAll();
	typeInto(edit, text);
	if (enter)
		pressKey(edit, Qt::Key_Return);
	return true;
}

bool sweepCombo(const FilterCardRow* row)
{
	for (QComboBox* combo : sweepBodyWidgets<QComboBox>(row))
	{
		if (combo->isEditable() || combo->count() < 2)
			continue;
		const int index = (combo->currentIndex() + 1) % combo->count();
		combo->setFocus(Qt::MouseFocusReason);
		combo->setCurrentIndex(index);
		Q_EMIT combo->activated(index);
		return true;
	}
	return false;
}

bool sweepLineEdit(const FilterCardRow* row, bool enter)
{
	const QList<QLineEdit*> edits = sweepBodyWidgets<QLineEdit>(row);
	if (edits.isEmpty())
		return false;
	QLineEdit* edit = edits.first();
	edit->setFocus(Qt::MouseFocusReason);
	pressKey(edit, Qt::Key_End);
	typeInto(edit, QStringLiteral("1"));
	if (enter)
		pressKey(edit, Qt::Key_Return);
	return true;
}

bool sweepEditableValue(const FilterCardRow* row, bool enter)
{
	const QList<EditableValue*> values = sweepBodyWidgets<EditableValue>(row);
	if (values.isEmpty())
		return false;
	EditableValue* value = values.first();
	openEditableValue(value);
	QLineEdit* field = value->findChild<QLineEdit*>(QStringLiteral("EditableValueEditor"));
	if (field == nullptr)
		return false;
	field->selectAll();
	typeInto(field, QLocale::c().toString(value->value() + 1.5, 'f', 2));
	if (enter)
		pressKey(field, Qt::Key_Return);
	return true;
}

bool sweepCheck(const FilterCardRow* row)
{
	for (QAbstractButton* button : sweepBodyWidgets<QAbstractButton>(row))
	{
		if (!button->isCheckable())
			continue;
		button->click();
		return true;
	}
	return false;
}

// A text field holds the focus without an edit while the knob moves the
// value: a field that kept the old text then wrote it back when the close
// prompt took the focus (#459).
bool sweepFocusedFieldThenSlider(const FilterCardRow* row, bool valueField)
{
	// Do not move focus in a route that has no value control to turn.
	if (firstValueSlider(row) == nullptr)
		return false;
	if (valueField)
	{
		const QList<EditableValue*> values = sweepBodyWidgets<EditableValue>(row);
		if (values.isEmpty())
			return false;
		openEditableValue(values.first());
	}
	else
	{
		const QList<QAbstractSpinBox*> spins = sweepBodyWidgets<QAbstractSpinBox>(row);
		const QList<QLineEdit*> edits = sweepBodyWidgets<QLineEdit>(row);
		QWidget* field = !spins.isEmpty() ? static_cast<QWidget*>(spins.first())
			: !edits.isEmpty() ? static_cast<QWidget*>(edits.first()) : nullptr;
		if (field == nullptr)
			return false;
		field->setFocus(Qt::MouseFocusReason);
	}
	return turnFirstSlider(row);
}

enum class UntouchedFieldAction
{
	Focus,
	Blur,
	Enter
};

void prepareUntouchedFields(const FilterCardRow* row)
{
	// Advanced values are fields too. Opening this section changes no value.
	if (QToolButton* advanced = row->findChild<QToolButton*>(QStringLiteral("VelvetAdvancedToggle")))
		advanced->setChecked(true);
}

QList<QWidget*> untouchedFieldControls(const FilterCardRow* row)
{
	QList<QWidget*> fields;
	for (QLineEdit* field : sweepBodyWidgets<QLineEdit>(row))
		fields.append(field);
	for (QAbstractSpinBox* spin : sweepBodyWidgets<QAbstractSpinBox>(row))
		fields.append(spin);
	for (QComboBox* combo : sweepBodyWidgets<QComboBox>(row))
		if (combo->isEditable())
			fields.append(combo);
	for (EditableValue* value : sweepBodyWidgets<EditableValue>(row))
		fields.append(value);
	// Like EditableValue, the shared reference field is hidden until opened.
	for (ReferenceCardView* view : sweepBodyWidgets<ReferenceCardView>(row))
		fields.append(view);
	return fields;
}

QString untouchedFieldName(const QWidget* field, int index)
{
	return QStringLiteral("%1:%2[%3]").arg(index).arg(QLatin1String(field->metaObject()->className()), field->objectName());
}

// Give each field a fresh document. An earlier field's commit must not
// canonicalize the line before a later field gets its own untouched check.
bool sweepUntouchedField(const FilterCardRow* row, int index, UntouchedFieldAction action)
{
	const QList<QWidget*> fields = untouchedFieldControls(row);
	if (index >= fields.size())
		return false;
	QWidget* control = fields.at(index);
	if (EditableValue* value = qobject_cast<EditableValue*>(control))
		openEditableValue(value);
	else if (ReferenceCardView* view = qobject_cast<ReferenceCardView*>(control))
		view->enterEditMode();
	QLineEdit* field = qobject_cast<QLineEdit*>(control);
	if (field == nullptr)
		field = control->findChild<QLineEdit*>();
	if (field == nullptr || !field->isVisible() || !field->isEnabled())
		qFatal("CloseSaveSweep: discovered field cannot be opened");
	field->setFocus(Qt::MouseFocusReason);
	if (action == UntouchedFieldAction::Blur)
		field->clearFocus();
	else if (action == UntouchedFieldAction::Enter)
		pressKey(field, Qt::Key_Return);
	return true;
}

struct SweepRoute
{
	const char* name = "";
	std::function<bool(const FilterCardRow*, int)> apply;
	bool preservesLine = false;
};

QString joinLines(const QStringList& lines)
{
	QStringList kept;
	for (const QString& line : lines)
	{
		if (!line.trimmed().isEmpty())
			kept.append(line.trimmed());
	}
	return kept.join(QStringLiteral(" | "));
}

QList<SkinGalleryDetail::GalleryRow> closeSaveSweepRows()
{
	const QList<SkinGalleryDetail::GalleryRow> originals = SkinGalleryDetail::galleryRows();
	QList<SkinGalleryDetail::GalleryRow> rows = originals;
	// These editors serialize their existing fixtures identically, hiding a
	// needless store. Extra separator spaces are accepted by the parser but
	// not reproduced by the serializer. Keep these cases out of screenshots.
	// Biquad, IIR, AllPass, Send and SubwooferRouting already have fixtures
	// whose spelling differs from their editor's serialization.
	const QStringList spaced = {
		QStringLiteral("preamp"), QStringLiteral("include"), QStringLiteral("vst"),
		QStringLiteral("channel"), QStringLiteral("comment"), QStringLiteral("convolution"),
		QStringLiteral("multiconvolution"), QStringLiteral("graphiceq"), QStringLiteral("hilbert"),
		QStringLiteral("velvet_dynamic"), QStringLiteral("delay_zero"), QStringLiteral("newchannel")
	};
	for (const SkinGalleryDetail::GalleryRow& source : originals)
	{
		if (!spaced.contains(source.name))
			continue;
		SkinGalleryDetail::GalleryRow variant = source;
		variant.name += QStringLiteral("_spacing");
		const qsizetype separator = variant.line.startsWith(QLatin1Char('#')) ? 0 : variant.line.indexOf(QLatin1Char(':'));
		variant.line.insert(separator + 1, QStringLiteral("  "));
		rows.append(variant);
	}
	return rows;
}

// The visible card of the first document line.
FilterCardRow* firstCard(const FilterTable* table)
{
	FilterCardRow* first = nullptr;
	for (FilterCardRow* row : table->findChildren<FilterCardRow*>())
	{
		if (row->isVisible() && (first == nullptr || row->y() < first->y()))
			first = row;
	}
	return first;
}
}

int SkinGallery::runCloseSaveSweep(const QStringList& arguments)
{
	const int repeats = qMax(1, probeOptionValue(arguments, QStringLiteral("--close-save-sweep"), QStringLiteral("1")).toInt());
	qWarning("CloseSaveSweep: starting (%d repeat(s))", repeats);
	SkinGalleryDetail::GateVerdict verdict("CloseSaveSweep");
	const QList<SweepRoute> routes = {
		{ "slider", [](const FilterCardRow* r, int) { return sweepSlider(r); } },
		{ "spin-step", [](const FilterCardRow* r, int) { return sweepSpin(r, false, false); } },
		{ "spin-typed", [](const FilterCardRow* r, int) { return sweepSpin(r, true, false); } },
		{ "spin-typed-enter", [](const FilterCardRow* r, int) { return sweepSpin(r, true, true); } },
		{ "combo", [](const FilterCardRow* r, int) { return sweepCombo(r); } },
		{ "lineedit-typed", [](const FilterCardRow* r, int) { return sweepLineEdit(r, false); } },
		{ "lineedit-enter", [](const FilterCardRow* r, int) { return sweepLineEdit(r, true); } },
		{ "value-typed", [](const FilterCardRow* r, int) { return sweepEditableValue(r, false); } },
		{ "value-enter", [](const FilterCardRow* r, int) { return sweepEditableValue(r, true); } },
		{ "check", [](const FilterCardRow* r, int) { return sweepCheck(r); } },
		{ "focused-field-then-slider", [](const FilterCardRow* r, int) { return sweepFocusedFieldThenSlider(r, false); } },
		{ "open-value-then-slider", [](const FilterCardRow* r, int) { return sweepFocusedFieldThenSlider(r, true); } },
		{ "field-focused", [](const FilterCardRow* r, int index) { return sweepUntouchedField(r, index, UntouchedFieldAction::Focus); }, true },
		{ "field-blurred", [](const FilterCardRow* r, int index) { return sweepUntouchedField(r, index, UntouchedFieldAction::Blur); }, true },
		{ "field-enter", [](const FilterCardRow* r, int index) { return sweepUntouchedField(r, index, UntouchedFieldAction::Enter); }, true },
	};

	QTemporaryDir configDir;
	if (!configDir.isValid())
	{
		verdict.fail(QStringLiteral("no temporary directory"));
		return verdict.finish();
	}
	qApp->setQuitOnLastWindowClosed(false);
	const QString path = QDir::toNativeSeparators(configDir.filePath(QStringLiteral("sweep.txt")));

	int cases = 0;
	int unchanged = 0;
	for (const SkinGalleryDetail::GalleryRow& galleryRow : closeSaveSweepRows())
	{
		for (const SweepRoute& route : routes)
		{
			int fieldCount = 1;
			for (int fieldIndex = 0; fieldIndex < fieldCount; fieldIndex++)
			{
				// The close prompt's Save, and Ctrl+S before the close.
				for (const bool saveAction : { false, true })
				{
					for (int repeat = 0; repeat < repeats; repeat++)
					{
						{
							QFile file(path);
							if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
								|| file.write((galleryRow.line + QStringLiteral("\r\nPreamp: -1 dB\r\n")).toUtf8()) < 0)
							{
								verdict.fail(QStringLiteral("cannot write %1").arg(path));
								return verdict.finish();
							}
						}
						QStringList before;
						QStringList edited;
						QStringList atPrompt;
						QStringList afterSave;
						QStringList finalLines;
						QString diskAfterSave;
						QString fieldName;
						int lineChanges = 0;
						int prompts = 0;
						bool applied = false;
						{
							MainWindow window(QDir(configDir.path()), nullptr, nullptr, true);
							MainWindow::Probe probe = window.probe();
							probe.suppressPreferenceWrites();
							probe.instantModeControl()->setChecked(false);
							window.load(path);
							window.show();
							window.activateWindow();
							QCoreApplication::processEvents();
							FilterTable* table = probe.currentFilterTable();
							const FilterCardRow* row = table != nullptr ? firstCard(table) : nullptr;
							if (row != nullptr)
							{
								before = table->getLines();
								QObject::connect(table, &FilterTable::linesChanged, table, [&lineChanges]() { ++lineChanges; });
								if (route.preservesLine)
								{
									prepareUntouchedFields(row);
									const QList<QWidget*> fields = untouchedFieldControls(row);
									fieldCount = int(fields.size());
									if (fieldIndex < fieldCount)
										fieldName = untouchedFieldName(fields.at(fieldIndex), fieldIndex);
								}
								applied = route.apply(row, fieldIndex);
								QCoreApplication::processEvents();
								QCoreApplication::processEvents();
								edited = table->getLines();
								if (applied && saveAction)
								{
									if (QAction* save = window.findChild<QAction*>(QStringLiteral("actionSave")))
										save->trigger();
									afterSave = table->getLines();
									diskAfterSave = readConfigText(path);
								}
							}
							QTimer answer;
							answer.setInterval(15);
							QObject::connect(&answer, &QTimer::timeout, [&prompts, &atPrompt, table]() {
								QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
								if (box == nullptr)
									return;
								++prompts;
								if (table != nullptr)
									atPrompt = table->getLines();
								if (QAbstractButton* save = box->button(QMessageBox::Save))
									save->click();
							});
							answer.start();
							window.close();
							answer.stop();
							if (table != nullptr)
								finalLines = table->getLines();
						}
						QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
						QCoreApplication::processEvents();
						if (!applied)
							break;

						cases++;
						const QString disk = joinLines(readConfigText(path).split(QLatin1Char('\n')));
						QStringList issues;
						if (route.preservesLine)
						{
							if (before.value(0) != galleryRow.line || edited != before || finalLines != before)
								issues << QStringLiteral("the untouched field rewrote the line");
							if (lineChanges != 0 || prompts != 0)
								issues << QStringLiteral("the untouched field announced %1 edit(s) and %2 prompt(s)").arg(lineChanges).arg(prompts);
						}
						if (disk != joinLines(finalLines))
							issues << QStringLiteral("the file differs from the document at exit");
						if (joinLines(edited) != joinLines(before) && joinLines(finalLines) == joinLines(before))
							issues << QStringLiteral("the edit was reverted in the document");
						if (!atPrompt.isEmpty() && joinLines(edited) != joinLines(before) && joinLines(atPrompt) != joinLines(edited))
							issues << QStringLiteral("the document changed when the prompt opened");
						if (saveAction && joinLines(diskAfterSave.split(QLatin1Char('\n'))) != joinLines(afterSave))
							issues << QStringLiteral("the Save action wrote other lines than the document");
						if (route.preservesLine)
							qWarning("CloseSaveSweep: untouched %s / %s / %s / %s / repeat %d: %s",
								qPrintable(galleryRow.name), route.name, qPrintable(fieldName),
								saveAction ? "Ctrl+S" : "prompt", repeat, issues.isEmpty() ? "ok" : "FAIL");
						if (issues.isEmpty())
						{
							// A route a card ignores (a field that rejects the
							// typed text) is not a save problem.
							if (joinLines(finalLines) == joinLines(before))
								unchanged++;
							continue;
						}
						verdict.add(1);
						qWarning("CloseSaveSweep: FAIL %s / %s / %s / repeat %d: %s\n  before: %s\n  edited: %s\n"
							"  at prompt (%d): %s\n  at exit: %s\n  on disk: %s",
							qPrintable(galleryRow.name), route.name, saveAction ? "Ctrl+S" : "prompt", repeat,
							qPrintable(issues.join(QStringLiteral("; "))), qPrintable(joinLines(before)),
							qPrintable(joinLines(edited)), prompts, qPrintable(joinLines(atPrompt)),
							qPrintable(joinLines(finalLines)), qPrintable(disk));
					}
				}
			}
		}
	}
	// A sweep that ran no case tested nothing.
	verdict.expect(cases > 0, QStringLiteral("no case ran"));
	return verdict.finish(QStringLiteral("%1 case(s), %2 left the line unchanged").arg(cases).arg(unchanged));
}

namespace
{
enum class VstUntouchedAction
{
	LoadedOnly,
	EmbeddedUntouched,
	DialogUntouched,
	DialogMovedThenRejected,
	EmbeddedMovedSilently,
	EmbeddedMovedAutomate
};

struct VstUntouchedCase
{
	const char* name;
	const char* persona;
	VstUntouchedAction action;
	int expectedPrompts;
	bool expectedFileChange;
};

void idleFor(int milliseconds)
{
	// readBack is driven by aboutToBlock, so this loop must let the dispatcher
	// sleep instead of continuously pumping posted events.
	QEventLoop loop;
	QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
	loop.exec();
}

bool writeConfigText(const QString& path, const QString& text)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	const QByteArray bytes = text.toUtf8();
	return file.write(bytes) == static_cast<qint64>(bytes.size());
}

void drainVstTestDeletes()
{
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QCoreApplication::processEvents();
}

bool waitAfterVstAction(QStringList& problems, const QString& action)
{
	const bool completed = VSTPluginSession::waitForPendingLoads(30000);
	idleFor(200);
	if (!completed)
		problems << QStringLiteral("pending plug-in loads after %1 completed was 0, expected 1").arg(action);
	return completed;
}

struct VstUntouchedControls
{
	VSTCardEditor* card = nullptr;
	QAction* embedAction = nullptr;
	QPushButton* panelButton = nullptr;
};

VstUntouchedControls findVstUntouchedControls(MainWindow::Probe& probe, QStringList& problems)
{
	VstUntouchedControls controls;
	FilterTable* table = probe.currentFilterTable();
	if (table == nullptr)
	{
		problems << QStringLiteral("the current FilterTable pointer was null");
		return controls;
	}
	controls.card = table->findChild<VSTCardEditor*>();
	if (controls.card == nullptr)
	{
		problems << QStringLiteral("the VSTCardEditor pointer was null");
		return controls;
	}
	controls.embedAction = controls.card->findChild<QAction*>(QStringLiteral("VSTCardEmbedAction"));
	controls.panelButton = controls.card->findChild<QPushButton*>(QStringLiteral("VSTCardPanelButton"));
	if (controls.embedAction == nullptr)
		problems << QStringLiteral("the VSTCardEmbedAction pointer was null");
	if (controls.panelButton == nullptr)
		problems << QStringLiteral("the VSTCardPanelButton pointer was null");
	return controls;
}

bool embedVstPanel(const VstUntouchedControls& controls, QStringList& problems)
{
	if (controls.embedAction == nullptr)
		return false;
	controls.embedAction->setChecked(true);
	waitAfterVstAction(problems, QStringLiteral("embedding"));
	if (!controls.embedAction->isChecked())
	{
		problems << QStringLiteral("VSTCardEmbedAction checked was 0 after embedding, expected 1");
		return false;
	}
	return true;
}

bool closeVstTestWindow(MainWindow& window, QMessageBox::StandardButton answer,
	int& prompts)
{
	QTimer answerTimer;
	answerTimer.setInterval(20);
	QObject::connect(&answerTimer, &QTimer::timeout, [&prompts, answer]() {
		QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
		if (box == nullptr)
			return;
		++prompts;
		if (QAbstractButton* button = box->button(answer))
			button->click();
	});
	answerTimer.start();
	const bool closed = window.close();
	answerTimer.stop();
	return closed;
}
}

int SkinGallery::runVstUntouchedTest()
{
	SkinGalleryDetail::GateVerdict verdict("VstUntouchedTest");
	const QString fixturePath = qEnvironmentVariable("EAPO_GALLERY_VST2_PLUGIN");
	if (fixturePath.isEmpty() || !QFileInfo::exists(fixturePath))
	{
		verdict.fail(QStringLiteral("setup FAIL: fixture path '%1' exists was 0, expected 1").arg(fixturePath));
		return verdict.finish();
	}

	qputenv("EAPO_TEST_VST_EDITOR", "fixed");
	QLibrary library(fixturePath);
	if (!library.load())
	{
		verdict.fail(QStringLiteral("setup FAIL: loading '%1' returned 0, expected 1 (%2)")
			.arg(fixturePath, library.errorString()));
		return verdict.finish();
	}
	auto moveGain = reinterpret_cast<void (*)(float, int)>(library.resolve("EapoTestVst2MoveGain"));
	if (moveGain == nullptr)
	{
		verdict.fail(QStringLiteral("setup FAIL: EapoTestVst2MoveGain resolved to null"));
		return verdict.finish();
	}

	qApp->setQuitOnLastWindowClosed(false);
	QTemporaryDir configDir;
	if (!configDir.isValid())
	{
		verdict.fail(QStringLiteral("setup FAIL: temporary directory valid was 0, expected 1"));
		return verdict.finish();
	}

	qputenv("EAPO_TEST_VST_STATE", "zip-clock");
	const QString primedPath = QDir::toNativeSeparators(configDir.filePath(QStringLiteral("primed.txt")));
	const QString initialText = QStringLiteral("VSTPlugin: Library \"%1\"\r\nPreamp: -3 dB\r\n").arg(fixturePath);
	if (!writeConfigText(primedPath, initialText))
	{
		verdict.fail(QStringLiteral("priming FAIL: writing '%1' returned 0, expected 1").arg(primedPath));
		return verdict.finish();
	}

	QStringList primingProblems;
	{
		MainWindow window(QDir(configDir.path()), nullptr, nullptr, true);
		MainWindow::Probe probe = window.probe();
		probe.suppressPreferenceWrites();
		probe.instantModeControl()->setChecked(false);
		window.load(primedPath);
		window.show();
		window.activateWindow();
		waitAfterVstAction(primingProblems, QStringLiteral("the priming load"));
		VstUntouchedControls controls = findVstUntouchedControls(probe, primingProblems);
		embedVstPanel(controls, primingProblems);
		idleFor(1500);
		if (QAction* save = window.findChild<QAction*>(QStringLiteral("actionSave")))
			save->trigger();
		else
			primingProblems << QStringLiteral("the actionSave pointer was null");
		int ignoredPrompts = 0;
		if (!closeVstTestWindow(window, QMessageBox::Discard, ignoredPrompts))
			primingProblems << QStringLiteral("the priming window close result was 0, expected 1");
	}
	drainVstTestDeletes();

	const QString primedText = readConfigText(primedPath);
	if (!primedText.contains(QStringLiteral("ChunkData")))
		primingProblems << QStringLiteral("ChunkData occurrence count was 0, expected at least 1");
	if (!primingProblems.isEmpty())
	{
		verdict.fail(QStringLiteral("priming FAIL: %1").arg(primingProblems.join(QStringLiteral("; "))));
		return verdict.finish();
	}

	const VstUntouchedCase cases[] = {
		{ "loaded-only", "zip-clock-automate", VstUntouchedAction::LoadedOnly, 0, false },
		{ "embedded-untouched", "zip-clock-automate", VstUntouchedAction::EmbeddedUntouched, 0, false },
		{ "dialog-untouched", "zip-clock-automate", VstUntouchedAction::DialogUntouched, 0, false },
		{ "embedded-moved-silently", "zip-clock", VstUntouchedAction::EmbeddedMovedSilently, 1, true },
		{ "embedded-moved-automate", "zip-clock-automate", VstUntouchedAction::EmbeddedMovedAutomate, 1, true },
		// A plug-in that calls automate from inside the state read (zDolbi
		// announces its parameters there). The session used to read the state
		// from inside that call, which called the read again until the stack
		// ran out; the Editor closed on the first read. Untouched, the panel
		// must store nothing, and a real change must still be stored once.
		{ "embedded-untouched-automate-on-read", "zip-clock-automate-on-read",
			VstUntouchedAction::EmbeddedUntouched, 0, false },
		{ "embedded-moved-automate-on-read", "zip-clock-automate-on-read",
			VstUntouchedAction::EmbeddedMovedAutomate, 1, true },
		// The read an automate call asks for waits for the session's idle
		// turn. A dialog closed before that turn must not take the edit with
		// it: auto apply is on, so the edit was the user's to keep.
		{ "dialog-moved-then-rejected", "zip-clock-automate",
			VstUntouchedAction::DialogMovedThenRejected, 1, true },
	};

	for (const VstUntouchedCase& testCase : cases)
	{
		const QString path = QDir::toNativeSeparators(
			configDir.filePath(QStringLiteral("%1.txt").arg(QLatin1String(testCase.name))));
		QStringList problems;
		if (!writeConfigText(path, primedText))
		{
			problems << QStringLiteral("writing the case file returned 0, expected 1");
		}
		else
		{
			qputenv("EAPO_TEST_VST_STATE", testCase.persona);
			int prompts = 0;
			bool closed = false;
			{
				MainWindow window(QDir(configDir.path()), nullptr, nullptr, true);
				MainWindow::Probe probe = window.probe();
				probe.suppressPreferenceWrites();
				probe.instantModeControl()->setChecked(false);
				window.load(path);
				window.show();
				window.activateWindow();
				waitAfterVstAction(problems, QStringLiteral("the case load"));
				VstUntouchedControls controls = findVstUntouchedControls(probe, problems);
				idleFor(300);

				switch (testCase.action)
				{
				case VstUntouchedAction::LoadedOnly:
					idleFor(1500);
					break;
				case VstUntouchedAction::EmbeddedUntouched:
					embedVstPanel(controls, problems);
					idleFor(3300);
					break;
				case VstUntouchedAction::DialogUntouched:
				case VstUntouchedAction::DialogMovedThenRejected:
				{
					// The moved case changes the gain with an automate call and
					// closes the dialog in the same turn, before the session's
					// idle read can run: auto apply must still keep the edit.
					const bool moveFirst = testCase.action == VstUntouchedAction::DialogMovedThenRejected;
					bool dialogSeen = false;
					QString modalProblem;
					QTimer closeDialog;
					closeDialog.setSingleShot(true);
					QObject::connect(&closeDialog, &QTimer::timeout, [&dialogSeen, &modalProblem, moveFirst, moveGain]() {
						QWidget* modal = QApplication::activeModalWidget();
						if (QDialog* dialog = qobject_cast<QDialog*>(modal))
						{
							dialogSeen = true;
							if (moveFirst)
								moveGain(0.25f, 1);
							dialog->reject();
						}
						else
						{
							modalProblem = modal == nullptr
								? QStringLiteral("active modal widget was null after 3300 ms")
								: QStringLiteral("active modal widget class was %1, expected QDialog")
									.arg(QLatin1String(modal->metaObject()->className()));
							if (modal != nullptr)
								modal->close();
						}
					});
					closeDialog.start(3300);
					if (controls.panelButton != nullptr)
						controls.panelButton->click();
					else
						closeDialog.stop();
					if (closeDialog.isActive())
						closeDialog.stop();
					waitAfterVstAction(problems, QStringLiteral("the panel dialog"));
					if (!dialogSeen)
						problems << QStringLiteral("dialog seen was 0 after 3300 ms, expected 1");
					if (!modalProblem.isEmpty())
						problems << modalProblem;
					break;
				}
				case VstUntouchedAction::EmbeddedMovedSilently:
					embedVstPanel(controls, problems);
					idleFor(1200);
					moveGain(0.5f, 0);
					idleFor(2500);
					break;
				case VstUntouchedAction::EmbeddedMovedAutomate:
					embedVstPanel(controls, problems);
					idleFor(300);
					moveGain(0.25f, 1);
					idleFor(300);
					break;
				}

				closed = closeVstTestWindow(window, QMessageBox::Save, prompts);
			}
			drainVstTestDeletes();

			if (!closed)
				problems << QStringLiteral("the window close result was 0, expected 1");
			if (prompts != testCase.expectedPrompts)
				problems << QStringLiteral("%1 unsaved-changes prompt(s), expected %2")
					.arg(prompts).arg(testCase.expectedPrompts);
			const bool fileExists = QFileInfo::exists(path);
			if (!fileExists)
				problems << QStringLiteral("the case file exists was 0, expected 1");
			const QString onDisk = readConfigText(path);
			const bool fileChanged = onDisk != primedText;
			if (fileChanged != testCase.expectedFileChange)
			{
				if (testCase.expectedFileChange)
					problems << QStringLiteral("the file on disk stayed unchanged (%1 byte(s))")
						.arg(onDisk.toUtf8().size());
				else
					problems << QStringLiteral("the file on disk changed (%1 byte(s), expected %2)")
						.arg(onDisk.toUtf8().size()).arg(primedText.toUtf8().size());
			}
		}

		if (problems.isEmpty())
			qWarning("VstUntouchedTest: %s ok", testCase.name);
		else
		{
			verdict.add(1);
			qWarning("VstUntouchedTest: %s FAIL: %s", testCase.name,
				qPrintable(problems.join(QStringLiteral("; "))));
		}
	}

	return verdict.finish();
}
