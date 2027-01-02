/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The --skin-gallery renderer: every gallery row in its states and the
	registered chrome scenes, per skin and mode, plus the heritage dumps
	(SkinGallery::run).
*/

#include "SkinGallery.h"
#include "Editor/gallery/GalleryOutlineCheck.h"
#include "Editor/gallery/GallerySupport.h"
#include "Editor/gallery/GalleryTabCheck.h"
#include "Editor/gallery/GateHarness.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>

#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFrame>
#include <QImage>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMenuBar>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStringList>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/SkinManager.h"
#include "Editor/analysis/AnalysisMetric.h"
#include "Editor/analysis/AnalysisResponse.h"
#include "Editor/dialogs/FileDialogShellMenu.h"
#include "Editor/dialogs/FileDialogs.h"
#include "platform/qt/TintedIcon.h"
#include "Editor/skins/ISkin.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/skins/Skins.h"
#include "Editor/widgets/AddCardRow.h"
#include "Editor/widgets/ElidedLabel.h"
#include "Editor/widgets/EqGraphView.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/widgets/FilterInsertSeam.h"
#include "Editor/widgets/FilterPickerView.h"
#include "Editor/widgets/GraphicEQPlotWidget.h"
#include "Editor/widgets/SegmentedControl.h"
#include "Editor/widgets/TitleBar.h"
#include "Editor/widgets/UpdateToast.h"
#include "Editor/widgets/WindowOutline.h"
#include "Editor/widgets/cards/ReferenceCardView.h"
#include "Editor/widgets/routing/IRoutingRenderer.h"
#include "Editor/widgets/routing/RoutingSectionHead.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingDefaults.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingEditorDialog.h"
#include "SubwooferRouting/Preset.h"
#include "engine/ConfigLoadTrace.h"
#include "filters/BiQuad.h"

using namespace SkinGalleryDetail;

namespace
{
// renderSkin() emits every galleryRows() entry in kStatesPerRow states and
// every fixed scene registered by galleryScenarios(). run() derives the
// expected output count from those two sources and checks it.
constexpr int kStatesPerRow = 3;

struct GalleryScenario
{
	QString id;
	QStringList states;
};

// Fixed chrome scenarios are registered once. The render functions below build
// their specialized widgets, while this table owns scenario identity, state
// vocabulary, and the deterministic shot-count contract.
const QList<GalleryScenario>& galleryScenarios()
{
	static const QList<GalleryScenario> scenarios = {
		{ QStringLiteral("picker"), { QStringLiteral("normal"), QStringLiteral("hover"),
			QStringLiteral("empty"), QStringLiteral("phasetime"), QStringLiteral("control"),
			QStringLiteral("effects") } },
		{ QStringLiteral("srdialog"), { QStringLiteral("default"),
			QStringLiteral("preset"), QStringLiteral("expanded") } },
		{ QStringLiteral("toolbar"), { QStringLiteral("normal") } },
		{ QStringLiteral("analysis"), { QStringLiteral("normal") } },
		{ QStringLiteral("titlebar"), { QStringLiteral("normal") } },
		{ QStringLiteral("menubar"), { QStringLiteral("normal") } },
		{ QStringLiteral("menu"), { QStringLiteral("normal"), QStringLiteral("settings"),
			QStringLiteral("convolutionoptions"), QStringLiteral("cpuoptions"), QStringLiteral("asioloopback"),
			QStringLiteral("troubleshooting"), QStringLiteral("asiobuffer") } },
		{ QStringLiteral("enginerestart"), { QStringLiteral("prompt") } },
		{ QStringLiteral("addrow"), { QStringLiteral("normal"), QStringLiteral("hover"),
			QStringLiteral("focused") } },
		{ QStringLiteral("seam"), { QStringLiteral("hover") } },
		{ QStringLiteral("toast"), { QStringLiteral("normal") } },
		{ QStringLiteral("loadnotice"), { QStringLiteral("normal") } },
		{ QStringLiteral("removalnotice"), { QStringLiteral("normal") } },
		{ QStringLiteral("filedialog"), { QStringLiteral("normal") } },
		{ QStringLiteral("graph"), { QStringLiteral("normal"), QStringLiteral("cursor"),
			QStringLiteral("phase"), QStringLiteral("groupdelay") } },
		{ QStringLiteral("segment"), { QStringLiteral("normal"), QStringLiteral("selected"),
			QStringLiteral("hover"), QStringLiteral("focused"), QStringLiteral("focushover") } },
		// The same control with two options, the count every card editor uses
		// (renderGraphScenes). A skin may draw the two kinds differently.
		{ QStringLiteral("segment2"), { QStringLiteral("normal"), QStringLiteral("selected"),
			QStringLiteral("hover"), QStringLiteral("focused"), QStringLiteral("focushover") } },
		{ QStringLiteral("copyfold"), { QStringLiteral("normal"), QStringLiteral("empty"),
			QStringLiteral("expanded"), QStringLiteral("editor"), QStringLiteral("sourceeditor") } },
		{ QStringLiteral("multiconvfold"), { QStringLiteral("normal"),
			QStringLiteral("expanded") } },
		// The channel-mapping section of the Send and MultiConvolution cards,
		// folded (renderRoutingSectionScene). The rows' own normal shots show
		// the same cards with the section open, which is the default.
		{ QStringLiteral("routingfold"), { QStringLiteral("send"),
			QStringLiteral("multiconvolution"), QStringLiteral("long") } },
		{ QStringLiteral("logic"), { QStringLiteral("normal") } },
		{ QStringLiteral("setuperror"), { QStringLiteral("normal") } },
		{ QStringLiteral("channelscope"), { QStringLiteral("normal") } },
		{ QStringLiteral("velvet-advanced"), { QStringLiteral("normal") } },
		{ QStringLiteral("velvet-narrow"), { QStringLiteral("normal") } },
		{ QStringLiteral("controls"), { QStringLiteral("normal") } },
		// Keyboard focus inside the card list (renderFocusScenes): the focused
		// card and the GraphicEQ plot while they hold the focus. Judged
		// against the maintainer's focus ruling of 2026-11-18
		// (docs/skins/README.md, shared article 8).
		{ QStringLiteral("focus"), { QStringLiteral("card"), QStringLiteral("geqplot") } },
		// The reference cards while it is not known yet whether their file
		// exists (renderReferenceCheckingScenes), beside the rows' own
		// normal shots of the same cards.
		{ QStringLiteral("include"), { QStringLiteral("checking") } },
		{ QStringLiteral("convolution"), { QStringLiteral("checking") } },
		{ QStringLiteral("multiconvolution"), { QStringLiteral("checking") } },
		{ QStringLiteral("vst"), { QStringLiteral("checking") } },
		// View > Interface as the main window builds it, with Modern rows the
		// current presentation (renderInterfaceMenuScene): the menu open, and
		// the menu with the Modern rows submenu open beside it. Its two parent
		// entries are checkable and open submenus, so each draws a check mark
		// and a submenu arrow on one line.
		{ QStringLiteral("interfacemenu"), { QStringLiteral("open"), QStringLiteral("submenu") } },
		// The main window's one-pixel edge over a plain window of the same
		// finish (renderWindowEdgeScene): active, inactive, and no edge, the
		// look of a maximized window and of every window before the edge.
		{ QStringLiteral("windowedge"), { QStringLiteral("active"), QStringLiteral("inactive"),
			QStringLiteral("noedge") } },
		// The document tabs as the main window builds them (renderTabBarScene):
		// at rest, and with the pointer on the current tab's close button.
		// Each render also checks that every close button's hover stays
		// inside its tab (checkTabCloseInsideTabs).
		{ QStringLiteral("tabbar"), { QStringLiteral("normal"), QStringLiteral("closehover") } },
		// Convolution files at 44100 Hz on the 48000 Hz endpoint
		// (renderConvolutionRateScenes): a file that starts late, one that
		// starts at once, and the latter on a MultiConvolution card.
		{ QStringLiteral("convrate"), { QStringLiteral("centred"), QStringLiteral("padded"),
			QStringLiteral("multipadded") } }
	};
	return scenarios;
}

int fixedScenarioShotCount()
{
	int count = 0;
	for (const GalleryScenario& scenario : galleryScenarios())
		count += scenario.states.size();
	return count;
}

// The scenes a skin that draws Modern rows (ISkin::supportsRowMode) adds to
// the fixed ones (renderRowScenes): every gallery row once more as a row, a
// short mixed document as a table, and the row's own states, each in a
// three-line table so the neighbours of the subject row are in the picture.
// A skin that keeps cards renders none of them and is not expected to; the
// scenes appear for a skin as soon as it returns true. They go through
// saveGrab like every other scene, so the control contract and the layout
// checks measure rows on every run.
QList<GalleryScenario> rowScenarios()
{
	QList<GalleryScenario> scenarios;
	for (const GalleryRow& row : galleryRows())
		scenarios.append({ QStringLiteral("rows-") + row.name, { QStringLiteral("normal") } });
	scenarios.append({ QStringLiteral("rows-table"), { QStringLiteral("normal") } });
	scenarios.append({ QStringLiteral("rows-channels8"), { QStringLiteral("normal") } });
	scenarios.append({ QStringLiteral("rows-states"), { QStringLiteral("selected"), QStringLiteral("focused"),
		QStringLiteral("hover"), QStringLiteral("poweredoff"), QStringLiteral("comment"),
		QStringLiteral("loaderror"), QStringLiteral("drop") } });
	scenarios.append({ QStringLiteral("rows-convrate"), { QStringLiteral("centred"), QStringLiteral("padded"),
		QStringLiteral("multipadded") } });
	return scenarios;
}

int rowScenarioShotCount()
{
	int count = 0;
	for (const GalleryScenario& scenario : rowScenarios())
		count += scenario.states.size();
	return count;
}

std::shared_ptr<const AnalysisResponse> galleryAnalysisResponse();

QWidget* buildAnalysisPanelReplica(QWidget* parent)
{
	QWidget* panel = new QWidget(parent);
	QHBoxLayout* dockLayout = new QHBoxLayout(panel);
	dockLayout->setContentsMargins(10, 6, 10, 10);
	dockLayout->setSpacing(8);

	QFrame* bar = new QFrame;
	bar->setObjectName(QStringLiteral("analysisControlBar"));
	bar->setAttribute(Qt::WA_StyledBackground, true);
	bar->setMaximumWidth(MainWindow::analysisControlBarWidth);
	QGridLayout* grid = new QGridLayout(bar);
	// Matches MainWindow.ui after the metric switch and the base-delay option
	// joined this bar: the two extra rows are paid for by tightening the
	// rhythm and by pairing the four readouts two to a row, so the row count
	// stays at nine; the cap grew with the type scale (250 -> 280px).
	grid->setContentsMargins(10, 6, 18, 6);
	grid->setHorizontalSpacing(8);
	grid->setVerticalSpacing(4);
	grid->setColumnStretch(1, 1);

	const QStringList formLabels = { QStringLiteral("From"), QStringLiteral("Channel"),
		QStringLiteral("Res"), QStringLiteral("Pos") };
	const QStringList formValues = { QStringLiteral("config.txt"), QStringLiteral("L"),
		QString(), QStringLiteral("Bottom") };
	for (int row = 0; row < formLabels.size(); row++)
	{
		QLabel* label = new QLabel(formLabels[row]);
		label->setObjectName(QStringLiteral("AnalysisFormLabel"));
		grid->addWidget(label, row, 0);
		if (formValues[row].isEmpty())
		{
			// The resolution field: MainWindow's ExponentialSpinBox paints as a
			// plain QSpinBox (only the stepping differs), so the replica keeps
			// the lighter widget under the same object name.
			QSpinBox* spin = new QSpinBox;
			spin->setObjectName(QStringLiteral("AnalysisFormSpin"));
			spin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			spin->setRange(128, 8388608);
			spin->setValue(65536);
			grid->addWidget(spin, row, 1);
		}
		else
		{
			QComboBox* combo = new QComboBox;
			combo->setObjectName(QStringLiteral("AnalysisFormCombo"));
			combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
			combo->setMinimumContentsLength(6);
			combo->addItem(formValues[row]);
			grid->addWidget(combo, row, 1);
		}
	}

	SegmentedControl* metricSegment = new SegmentedControl;
	metricSegment->setLabels({ QStringLiteral("Mag"), QStringLiteral("Phase"), QStringLiteral("GD") });
	grid->addWidget(metricSegment, 4, 0, 1, 2);

	QCheckBox* includeBaseDelay = new QCheckBox(QStringLiteral("Include base delay"));
	includeBaseDelay->setObjectName(QStringLiteral("AnalysisFormCheck"));
	grid->addWidget(includeBaseDelay, 5, 0, 1, 2);

	const QStringList statLabels = { QStringLiteral("Peak"), QStringLiteral("Lat"),
		QStringLiteral("Init"), QStringLiteral("CPU") };
	const QStringList statValues = { QStringLiteral("-6.0 dB"), QStringLiteral("0.0 ms"),
		QStringLiteral("0.4 ms"), QStringLiteral("0.1 %") };
	for (int i = 0; i < statLabels.size(); i++)
	{
		QFrame* chipFrame = new QFrame;
		chipFrame->setObjectName(QStringLiteral("AnalysisStatChip"));
		chipFrame->setAttribute(Qt::WA_StyledBackground, true);
		QHBoxLayout* chipLayout = new QHBoxLayout(chipFrame);
		chipLayout->setContentsMargins(8, 3, 8, 3);
		chipLayout->setSpacing(6);
		QLabel* label = new QLabel(statLabels[i]);
		label->setObjectName(QStringLiteral("AnalysisStatLabel"));
		chipLayout->addWidget(label);
		QLabel* value = new QLabel(statValues[i]);
		value->setObjectName(QStringLiteral("AnalysisStatValue"));
		value->setProperty("severity", QStringLiteral("normal"));
		chipLayout->addWidget(value);

		const int row = 6 + i / 2;
		QHBoxLayout* pairLayout = qobject_cast<QHBoxLayout*>(
			grid->itemAtPosition(row, 0) == nullptr ? nullptr : grid->itemAtPosition(row, 0)->layout());
		if (pairLayout == nullptr)
		{
			pairLayout = new QHBoxLayout;
			pairLayout->setSpacing(6);
			grid->addLayout(pairLayout, row, 0, 1, 2);
		}
		pairLayout->addWidget(chipFrame);
	}
	grid->setRowStretch(8, 1);

	EqGraphView* graph = new EqGraphView(panel);
	graph->setObjectName(QStringLiteral("ModernAnalysisGraph"));
	// An unanalyzed graph draws no trace, so use the standalone shots' spectrum.
	graph->setResponse(galleryAnalysisResponse(), QStringLiteral("All"));
	dockLayout->addWidget(bar);
	dockLayout->addWidget(graph, 1);
	return panel;
}

// The gallery's analysis fixture, as a complex spectrum.
//
// The graph consumes what the analyzer produces - a complex response per FFT bin
// - so the fixture has to be one too, not a hand-drawn dB curve. These are the
// same nine breakpoints the fixture has always used (boosts, cuts and a
// clipping shelf so the over-0dB emphasis shows); the curve between them is
// straight in dB against log frequency, and each bin simply samples it. Phase
// is left at zero: this fixture exists for the magnitude shots, and a metric
// that needs phase gets its own fixture.
std::shared_ptr<const AnalysisResponse> galleryAnalysisResponse()
{
	struct Breakpoint { double hz; double db; };
	static const Breakpoint curve[] = {
		{20.0, 0.0}, {45.0, 5.5}, {120.0, 2.0}, {300.0, -4.5}, {900.0, 1.0},
		{2500.0, -7.5}, {6000.0, 3.0}, {11000.0, 6.5}, {20000.0, -2.0}
	};
	constexpr int breakpointCount = int(sizeof(curve) / sizeof(curve[0]));

	const auto dbAt = [&](double hz) {
		if (hz <= curve[0].hz)
			return curve[0].db;
		if (hz >= curve[breakpointCount - 1].hz)
			return curve[breakpointCount - 1].db;
		for (int i = 1; i < breakpointCount; i++)
		{
			if (hz > curve[i].hz)
				continue;
			const double t = std::log(hz / curve[i - 1].hz) / std::log(curve[i].hz / curve[i - 1].hz);
			return curve[i - 1].db + t * (curve[i].db - curve[i - 1].db);
		}
		return curve[breakpointCount - 1].db;
	};

	auto response = std::make_shared<AnalysisResponse>();
	response->sampleRate = 48000;
	response->fftSize = 65536;
	const size_t binCount = AnalysisResponse::binCountFor(response->fftSize);
	response->bins.resize(binCount);
	for (size_t i = 0; i < binCount; i++)
	{
		const double hz = response->frequencyOf(i);
		response->bins[i] = std::complex<double>(std::pow(10.0, dbAt(hz) / 20.0), 0.0);
	}
	return response;
}

// A real 2nd-order all-pass, evaluated on the unit circle from the engine's own
// coefficients. Flat in magnitude by construction, so it is the fixture that
// makes the phase and group-delay shots show something a magnitude plot cannot:
// a full turn of phase around 1 kHz and a delay peak sitting on it.
std::shared_ptr<const AnalysisResponse> galleryAllPassResponse()
{
	auto response = std::make_shared<AnalysisResponse>();
	response->sampleRate = 48000;
	response->fftSize = 65536;
	response->bins.resize(AnalysisResponse::binCountFor(response->fftSize));

	BiQuad biquad(BiQuad::ALL_PASS, 0.0, 1000.0, response->sampleRate, 0.707, false);
	double packed[4];
	double b0 = 0.0;
	biquad.getCoefficients(packed, b0);
	for (size_t i = 0; i < response->bins.size(); i++)
	{
		const double omega = 2.0 * std::numbers::pi_v<double> * response->frequencyOf(i) / response->sampleRate;
		const std::complex<double> z1 = std::polar(1.0, -omega);
		const std::complex<double> z2 = z1 * z1;
		response->bins[i] = (b0 + packed[0] * z1 + packed[1] * z2)
			/ (1.0 + packed[2] * z1 + packed[3] * z2);
	}
	return response;
}

// QSS :hover matches widgets whose Qt::WA_UnderMouse attribute is set, and
// custom paint code reads the same attribute via underMouse(). Setting it
// manually lets the offscreen renderer capture the hover look without a real
// cursor. Pseudo-states are evaluated at paint time, so update() suffices.
void setHoverEquivalent(QWidget* root, bool on)
{
	root->setAttribute(Qt::WA_UnderMouse, on);
	for (QWidget* child : root->findChildren<QWidget*>())
		child->setAttribute(Qt::WA_UnderMouse, on);
	root->update();
}

// Overflow gate: a row must fit its 960px viewport in every skin. A visible
// horizontal scrollbar inside the row is the overflow defect this guards;
// failing the render makes CI keep the broken shot as evidence instead of
// shipping it silently.
// A powered-down card's routing board must not look live. The row disables
// its editor, and each skin's routing view paints itself, so a view that
// never asks whether it is enabled draws the same board on and off: Stock
// Flat's did, and a switched-off MultiConvolution, Copy or Send card kept
// its channel mapping at full ink under a dimmed header. The check paints
// the board as it is and once more with its disabled ancestor enabled; two
// identical pictures fail. Three skins draw the same board on and off today
// and are named in the log instead of failing; see the list below.
int assertRoutingViewShowsDisabled(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName)
{
	// Not judged yet. Precision Minimal says off with '#' and a ground one
	// step down, and Signal Matrix with the dashed rule, the hollow lamp and
	// the struck title while "the row stays on the board"; neither design
	// document says what the routing board itself does. Hardware Rack's
	// rule 5 says a powered-down unit's LEDs go dark, and its patch points
	// stay lit, which may be a fault of its own. Taking a skin off this list
	// is how its board gets held to the check.
	static const QStringList keepsTheBoard = { QStringLiteral("minimal"), QStringLiteral("matrix"), QStringLiteral("rack") };
	const bool keeps = keepsTheBoard.contains(skinId);
	int failures = 0;
	for (RoutingView* view : row->findChildren<RoutingView*>())
	{
		if (!view->isVisibleTo(row) || view->isEnabled() || view->width() <= 0 || view->height() <= 0)
			continue;
		QWidget* disabledRoot = view;
		while (disabledRoot->parentWidget() != nullptr && disabledRoot->parentWidget() != row
			&& !disabledRoot->parentWidget()->isEnabled())
			disabledRoot = disabledRoot->parentWidget();
		const QImage off = view->grab().toImage();
		disabledRoot->setEnabled(true);
		QApplication::processEvents();
		const QImage on = view->grab().toImage();
		disabledRoot->setEnabled(false);
		QApplication::processEvents();
		if (off != on)
			continue;
		if (keeps)
		{
			qWarning("SkinGallery: note: the routing board of powered-down row %s_%s_%s is drawn as when it is on (not judged for this skin)",
				qPrintable(skinId), qPrintable(mode), qPrintable(rowName));
			continue;
		}
		qWarning("SkinGallery: the routing board of powered-down row %s_%s_%s looks the same as when it is on",
			qPrintable(skinId), qPrintable(mode), qPrintable(rowName));
		failures++;
	}
	return failures;
}

// Why a row is known to be wider than its card. It is drawn for review like
// every other row, the log names it, and the English run fails once it fits,
// so the entry goes with the defect (a translation can have shorter words).
const char* knownWideRow(const QString& rowName)
{
	if (rowName == QLatin1String("loudness") || rowName == QLatin1String("rows-loudness"))
		return "the Loudness card hosts the legacy row (guis/LoudnessCorrectionFilterGUI.ui), which stands on one line";
	return nullptr;
}

int assertNoHorizontalScrollBar(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	const char* known = knownWideRow(rowName);
	for (const QScrollBar* bar : row->findChildren<QScrollBar*>())
	{
		if (bar->orientation() == Qt::Horizontal && bar->isVisible())
		{
			if (known != nullptr)
			{
				qWarning("SkinGallery: note: known horizontal scrollbar in row %s_%s_%s_%s (content %d, viewport %d): %s",
					qPrintable(skinId), qPrintable(mode), qPrintable(rowName), qPrintable(state),
					bar->maximum() + bar->pageStep(), bar->pageStep(), known);
				return 0;
			}
			// For a scroll bar, pageStep is the viewport width and maximum the
			// hidden remainder, so content = maximum + pageStep.
			qWarning("SkinGallery: horizontal scrollbar in row %s_%s_%s_%s (content %d overflows viewport %d)",
				qPrintable(skinId), qPrintable(mode), qPrintable(rowName), qPrintable(state),
				bar->maximum() + bar->pageStep(), bar->pageStep());
			return 1;
		}
	}
	if (known != nullptr && qEnvironmentVariableIsEmpty("EAPO_GALLERY_LANG"))
	{
		qWarning("SkinGallery: row %s_%s_%s_%s fits its card now; take it out of knownWideRow",
			qPrintable(skinId), qPrintable(mode), qPrintable(rowName), qPrintable(state));
		return 1;
	}
	return 0;
}

// A click answers the option drawn under it. The skin lays the options out
// (ISkin::segmentedControlAxis) and the widget hit-tests with the same answer;
// this presses and releases at the centre of each option's cell as the skin
// lays it out, starting from the other option, and fails unless the control
// then holds the option pressed. Points that the skin paints a legend at
// (legendPoints, option 0, option 1, then again for each further screen
// scale they were measured at) are pressed the same way. Up and Down
// must move the way the key points: where the skin stacks a rising scale the
// higher option is on top and Up raises the index, everywhere else Up is the
// previous option. For a two-option control.
int assertSegmentClicksAnswer(SegmentedControl& segment, const QList<QPointF>& legendPoints,
	const QString& skinId, const QString& mode, const char* name)
{
	int failures = 0;
	const int count = int(segment.labels().size());
	const Qt::Orientation axis = SkinManager::instance()->segmentedControlAxis(count);
	const auto press = [&](const QPointF& at, int expected, const char* what) {
		segment.setPreviewState(expected == 0 ? 1 : 0, -1);
		QMouseEvent down(QEvent::MouseButtonPress, at, segment.mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&segment, &down);
		QMouseEvent up(QEvent::MouseButtonRelease, at, segment.mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&segment, &up);
		if (segment.currentIndex() != expected)
		{
			qWarning("SkinGallery: %s %s_%s: a click on the %s of option %d at (%.1f, %.1f) chose option %d",
				name, qPrintable(skinId), qPrintable(mode), what, expected, at.x(), at.y(), segment.currentIndex());
			failures++;
		}
	};
	for (int i = 0; i < count; i++)
		press(SegmentedControlState::cellRect(QRectF(segment.rect()), count, axis, i, segment.risingScale()).center(),
			i, "cell centre");
	for (int i = 0; i < int(legendPoints.size()); i++)
		press(legendPoints.at(i), i % count, "legend");
	const int clicks = count + int(legendPoints.size());

	const bool upRaises = segment.risingScale() && axis == Qt::Vertical;
	const auto key = [&](int from, int keyCode, int expected, const char* what) {
		segment.setPreviewState(from, -1);
		QKeyEvent down(QEvent::KeyPress, keyCode, Qt::NoModifier);
		QApplication::sendEvent(&segment, &down);
		if (segment.currentIndex() != expected)
		{
			qWarning("SkinGallery: %s %s_%s: %s from option %d chose option %d, expected %d",
				name, qPrintable(skinId), qPrintable(mode), what, from, segment.currentIndex(), expected);
			failures++;
		}
	};
	key(0, Qt::Key_Up, upRaises ? 1 : 0, "Up");
	key(1, Qt::Key_Up, upRaises ? 1 : 0, "Up");
	key(0, Qt::Key_Down, upRaises ? 0 : 1, "Down");
	key(1, Qt::Key_Down, upRaises ? 0 : 1, "Down");
	key(0, Qt::Key_Right, 1, "Right");
	key(1, Qt::Key_Left, 0, "Left");
	segment.setPreviewState(0, -1);
	qInfo("SkinGallery: %s %s_%s: %d click(s) on cells and legends and 6 keys, %d answered another option",
		name, qPrintable(skinId), qPrintable(mode), clicks, failures);
	return failures;
}

// The centre of each painted legend line of a two-option control whose
// options are stacked, the upper line first: the control is rendered with its
// labels and again with the two labels swapped. A part laid out from the
// labels' widths stays where it is when they swap, so the pixels that differ
// are the legends; in each half of the control the ink right of the first
// differing column is that line's word. Empty when nothing differs (a skin
// that prints no legends). The control is rendered at `ratio` device pixels
// per pixel, as a screen at that scale would show it, and the centres are in
// the control's own coordinates.
QList<QPointF> stackedLegendCentres(SegmentedControl& segment, qreal ratio)
{
	const auto render = [&]() {
		QPixmap pixmap((QSizeF(segment.size()) * ratio).toSize());
		pixmap.setDevicePixelRatio(ratio);
		pixmap.fill(Qt::transparent);
		segment.render(&pixmap);
		return pixmap.toImage().convertToFormat(QImage::Format_RGB32);
	};
	const QStringList labels = segment.labels();
	segment.setPreviewState(0, -1);
	QApplication::processEvents();
	const QImage normal = render();
	segment.setLabels({ labels.at(1), labels.at(0) });
	segment.setPreviewState(0, -1);
	QApplication::processEvents();
	const QImage swapped = render();
	segment.setLabels(labels);
	segment.setPreviewState(0, -1);
	QApplication::processEvents();
	if (normal.size() != swapped.size() || normal.isNull())
		return {};
	int firstColumn = normal.width();
	for (int y = 0; y < normal.height(); y++)
	{
		for (int x = 0; x < normal.width(); x++)
		{
			if (normal.pixel(x, y) != swapped.pixel(x, y))
				firstColumn = qMin(firstColumn, x);
		}
	}
	if (firstColumn >= normal.width())
		return {};
	QList<QPointF> centres;
	const int half = normal.height() / 2;
	for (int line = 0; line < 2; line++)
	{
		QRect ink;
		for (int y = line * half; y < (line == 0 ? half : normal.height()); y++)
		{
			const QRgb background = normal.pixel(normal.width() - 1, y);
			for (int x = firstColumn; x < normal.width(); x++)
			{
				const QRgb pixel = normal.pixel(x, y);
				const int distance = qAbs(qRed(pixel) - qRed(background)) + qAbs(qGreen(pixel) - qGreen(background))
					+ qAbs(qBlue(pixel) - qBlue(background));
				if (distance > 60)
					ink = ink.united(QRect(x, y, 1, 1));
			}
		}
		if (ink.isNull())
			return {};
		// The rendering has `ratio` pixels per pixel of the control, and a
		// click lands in the control's own pixels: a centre read off a 200 %
		// rendering and pressed as it was landed right of the control.
		centres.append(QRectF(ink).center() / ratio);
	}
	return centres;
}

// A card is as tall as its body needs. The row pins the body's scroll wrapper
// to the content's height (FilterCardRow::fitEditorScrollHeight); when the
// row itself keeps an older height, the content is cut off at the card's
// lower edge, which is how an opened channel fold lost its last rows and the
// control that folds it again.
int assertBodyInsideCard(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	const QScrollArea* body = row->findChild<QScrollArea*>(QStringLiteral("FilterCardEditorScroll"));
	if (body == nullptr)
		return 0;
	const int bottom = body->mapTo(row, QPoint(0, body->height())).y();
	if (bottom <= row->height())
		return 0;
	qWarning("SkinGallery: the body of row %s_%s_%s_%s ends %d px below its card (%d px tall)",
		qPrintable(skinId), qPrintable(mode), qPrintable(rowName), qPrintable(state),
		bottom - row->height(), row->height());
	return 1;
}

// The other half of the same contract: the scroll wrapper is as tall as its
// content needs, or the content is cut inside the row. A comment line in a
// Modern row of a table shorter than the window kept the height its note
// field had before the skin's sheet was applied (26 px for a 35 px field),
// and the field lost its lower edge; the rows of a longer table were put
// right only because the vertical bar's arrival resized them. Measured on
// the geometry that is drawn, without asking any layout to recompute: a
// control that ends below its editor's lower edge is cut there.
int assertEditorNotCut(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	int failures = 0;
	for (const QScrollArea* body : row->findChildren<QScrollArea*>(QStringLiteral("FilterCardEditorScroll")))
	{
		const QWidget* content = body->widget();
		if (content == nullptr || !body->isVisible() || body->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff)
			continue;
		const int shown = qMin(content->height(), body->viewport()->height());
		int worst = 0;
		QString worstName;
		for (const QWidget* control : content->findChildren<QWidget*>())
		{
			if (!control->isVisibleTo(content))
				continue;
			// What scrolls inside a board or a list of its own is not cut by
			// this editor.
			bool scrollsInside = false;
			for (const QWidget* up = control->parentWidget(); up != nullptr && up != content; up = up->parentWidget())
				scrollsInside = scrollsInside || qobject_cast<const QAbstractScrollArea*>(up) != nullptr;
			if (scrollsInside)
				continue;
			const int over = control->mapTo(content, QPoint(0, control->height())).y() - shown;
			if (over > worst)
			{
				worst = over;
				worstName = control->objectName().isEmpty()
					? QString::fromLatin1(control->metaObject()->className()) : control->objectName();
			}
		}
		if (worst <= 0)
			continue;
		qWarning("SkinGallery: the editor of row %s_%s_%s_%s is cut: %s ends %d px below the %d px it shows",
			qPrintable(skinId), qPrintable(mode), qPrintable(rowName), qPrintable(state),
			qPrintable(worstName), worst, shown);
		failures++;
	}
	return failures;
}

// A cap or a seat prints its whole label. Qt elides a button's text when the
// button is narrower than the label needs, and a layout may squeeze a button
// down to its sheet's min-width: the ALL seat of a Channel row on an
// 8-channel device printed "..." in two skins, where the same line as a card
// had room. The width a label needs is its advance plus the chrome the style
// adds around any content (padding and border), read from the size the style
// gives a content far wider than any min-width.
int assertButtonLabelsWhole(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	int failures = 0;
	for (const QAbstractButton* button : row->findChildren<QAbstractButton*>())
	{
		const QToolButton* tool = qobject_cast<const QToolButton*>(button);
		const bool push = qobject_cast<const QPushButton*>(button) != nullptr;
		QString label = button->text();
		label.remove(QLatin1Char('&'));
		if ((tool == nullptr && !push) || label.isEmpty() || label.contains(QLatin1Char('\n'))
			|| !button->isVisibleTo(row))
			continue;
		// A tool button with an icon prints no text unless it is told to.
		if (tool != nullptr && !tool->icon().isNull() && tool->toolButtonStyle() == Qt::ToolButtonIconOnly)
			continue;
		QStyleOption option;
		option.initFrom(button);
		const int probe = 2000;
		const int chrome = button->style()->sizeFromContents(tool != nullptr ? QStyle::CT_ToolButton : QStyle::CT_PushButton,
			&option, QSize(probe, button->fontMetrics().height()), button).width() - probe;
		const int needed = button->fontMetrics().horizontalAdvance(label) + qMax(0, chrome);
		if (button->width() + 1 >= needed)
			continue;
		qWarning("SkinGallery: the label of %s '%s' in row %s_%s_%s_%s is cut: it needs %d px and has %d",
			qPrintable(button->objectName()), qPrintable(label), qPrintable(skinId), qPrintable(mode),
			qPrintable(rowName), qPrintable(state), needed, button->width());
		failures++;
	}
	return failures;
}

// A row prints its whole name when the name can be broken to fit. The name
// cell is narrow, so the row wraps a title at its spaces, inner capitals and
// hyphens ("Hilbert-" over "Transformation" in German; before a hyphenated
// word could break, the row printed "Hilbert-Transfor..."). A title falls
// back to the eliding label only when one of its pieces is wider than the
// cell. So a cut title whose pieces all fit is a failure of the wrapping, and
// fails here. A piece that does not fit is a limit of the cell, and is named
// in the log without failing: "Vorverstarkung" in the tracked capitals of two
// skins is a few pixels wider than the cell.
int assertRowTitleWhole(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	const ElidedLabel* title = row->findChild<ElidedLabel*>(QStringLiteral("FilterCardTitle"));
	if (title == nullptr || !title->isVisibleTo(row) || title->fullText().isEmpty())
		return 0;
	const QFontMetrics metrics = title->fontMetrics();
	const int cell = title->contentsRect().width();
	if (metrics.horizontalAdvance(title->fullText()) <= cell)
		return 0;
	int widestPiece = 0;
	for (const QString& word : title->fullText().split(QLatin1Char(' '), Qt::SkipEmptyParts))
	{
		int pieceStart = 0;
		for (int i = 2; i <= word.size(); i++)
		{
			if (i < word.size() && word.at(i - 1) != QLatin1Char('-'))
				continue;
			widestPiece = qMax(widestPiece, metrics.horizontalAdvance(word.mid(pieceStart, i - pieceStart)));
			pieceStart = i;
		}
		if (word.size() < 2)
			widestPiece = qMax(widestPiece, metrics.horizontalAdvance(word));
	}
	if (widestPiece > cell)
	{
		qWarning("SkinGallery: note: the title '%s' of row %s_%s_%s_%s is shortened: its widest piece needs %d px and the cell has %d",
			qPrintable(title->fullText()), qPrintable(skinId), qPrintable(mode), qPrintable(rowName),
			qPrintable(state), widestPiece, cell);
		return 0;
	}
	qWarning("SkinGallery: the title '%s' of row %s_%s_%s_%s is cut although every piece fits its cell (widest %d px of %d)",
		qPrintable(title->fullText()), qPrintable(skinId), qPrintable(mode), qPrintable(rowName),
		qPrintable(state), widestPiece, cell);
	return 1;
}

// Value gate: every spin box must show its text. Qt 6.12.0 collapsed the edit
// field of a button-less spin box to 1px and started a buttoned one at x = 0
// under the frame (QTBUG-151308, worked around in SpinBoxEditFieldFix); every
// value cell rendered empty and the gallery still passed. These are the two
// signatures, so a Qt bump that brings either back fails here.
int assertSpinBoxTextVisible(QWidget* row, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	int failures = 0;
	for (QAbstractSpinBox* box : row->findChildren<QAbstractSpinBox*>())
	{
		const QLineEdit* edit = box->findChild<QLineEdit*>();
		if (!box->isVisible() || edit == nullptr)
			continue;
		QStyleOption option;
		option.initFrom(box);
		const QRect contents = box->style()->subElementRect(QStyle::SE_FrameContents, &option, box);
		const bool collapsed = edit->width() <= 1;
		const bool underFrame = edit->x() == 0 && contents.left() > 0;
		if (collapsed || underFrame)
		{
			qWarning("SkinGallery: spin box %s in row %s_%s_%s_%s hides its text (edit field %d,%d %dx%d, frame contents from x %d)",
				qPrintable(box->objectName()), qPrintable(skinId), qPrintable(mode), qPrintable(rowName),
				qPrintable(state), edit->x(), edit->y(), edit->width(), edit->height(), contents.left());
			failures++;
		}
	}
	return failures;
}

bool saveGrab(QWidget* row, const QDir& outDir, const QString& skinId, const QString& mode,
	const QString& rowName, const QString& state)
{
	const QString fileName = QStringLiteral("%1_%2_%3_%4.png").arg(skinId, mode, rowName, state);
	QPixmap pixmap = row->grab();
	if (pixmap.isNull())
	{
		qWarning("SkinGallery: grab failed for %s", qPrintable(fileName));
		return false;
	}
	if (!pixmap.save(outDir.filePath(fileName), "PNG"))
	{
		qWarning("SkinGallery: could not write %s", qPrintable(fileName));
		return false;
	}
	// The capture is kept either way; a button without a name fails the run,
	// and so does a control that breaks what the skin promises about its
	// controls (ISkin::controlContract), measured on this capture's pixels.
	const bool named = checkButtonNames(row, fileName) == 0;
	const bool contractKept = checkControlOutlines(row, pixmap.toImage(), skinId, mode, rowName, state) == 0;
	const bool choiceShown = checkChosenChipFill(row, pixmap.toImage(), skinId, mode, rowName, state) == 0;
	return named && contractKept && choiceShown;
}

// saveGrab for a scene made of several top-level windows, such as a menu and
// the submenu it opened: each window is grabbed and painted where it stands
// on the screen, over the skin's window background, into one capture, and
// each is checked on its own grab the way saveGrab checks one widget.
bool saveWindowsGrab(const QList<QWidget*>& windows, const QDir& outDir, const QString& skinId,
	const QString& mode, const QString& sceneName, const QString& state)
{
	const QString fileName = QStringLiteral("%1_%2_%3_%4.png").arg(skinId, mode, sceneName, state);
	QRect bounds;
	for (const QWidget* window : windows)
		bounds = bounds.united(window->geometry());
	if (windows.isEmpty() || bounds.isEmpty())
	{
		qWarning("SkinGallery: nothing to grab for %s", qPrintable(fileName));
		return false;
	}
	QImage composite(bounds.size(), QImage::Format_RGB32);
	composite.fill(QColor(SkinManager::instance()->tokens().background));
	QPainter painter(&composite);
	bool kept = true;
	for (QWidget* window : windows)
	{
		const QPixmap pixmap = window->grab();
		if (pixmap.isNull())
		{
			qWarning("SkinGallery: grab failed for %s", qPrintable(fileName));
			kept = false;
			continue;
		}
		painter.drawPixmap(window->geometry().topLeft() - bounds.topLeft(), pixmap);
		kept = checkButtonNames(window, fileName) == 0 && kept;
		kept = checkControlOutlines(window, pixmap.toImage(), skinId, mode, sceneName, state) == 0 && kept;
	}
	painter.end();
	if (!composite.save(outDir.filePath(fileName), "PNG"))
	{
		qWarning("SkinGallery: could not write %s", qPrintable(fileName));
		return false;
	}
	return kept;
}

int renderStates(const QDir& outDir, const QString& skinId, const QString& mode,
	const QString& configPath, const QList<GalleryRow>& rows, bool commented)
{
	QList<QString> lines;
	for (const GalleryRow& row : rows)
		lines.append(commented ? QStringLiteral("# ") + row.line : row.line);

	RowScene scene;
	QList<FilterCardRow*> rowWidgets = scene.buildRows(configPath, lines);
	if (rowWidgets.size() != rows.size())
	{
		qWarning("SkinGallery: expected %lld rows, got %lld (%s %s)",
			static_cast<long long>(rows.size()), static_cast<long long>(rowWidgets.size()),
			qPrintable(skinId), qPrintable(mode));
		return 1;
	}

	int failures = 0;
	for (int i = 0; i < rowWidgets.size(); i++)
	{
		FilterCardRow* row = rowWidgets[i];
		if (commented)
		{
			// A commented-out line is the product's real disabled state: power
			// toggle off, body editor disabled, muted chrome.
			failures += assertNoHorizontalScrollBar(row, skinId, mode, rows[i].name, QStringLiteral("disabled"));
			failures += saveGrab(row, outDir, skinId, mode, rows[i].name, QStringLiteral("disabled")) ? 0 : 1;
			failures += assertRoutingViewShowsDisabled(row, skinId, mode, rows[i].name);
			continue;
		}

		failures += assertNoHorizontalScrollBar(row, skinId, mode, rows[i].name, QStringLiteral("normal"));
		failures += assertSpinBoxTextVisible(row, skinId, mode, rows[i].name, QStringLiteral("normal"));
		failures += saveGrab(row, outDir, skinId, mode, rows[i].name, QStringLiteral("normal")) ? 0 : 1;
		setHoverEquivalent(row, true);
		failures += assertNoHorizontalScrollBar(row, skinId, mode, rows[i].name, QStringLiteral("hover"));
		failures += saveGrab(row, outDir, skinId, mode, rows[i].name, QStringLiteral("hover")) ? 0 : 1;
		setHoverEquivalent(row, false);
	}
	return failures;
}

// The reference cards' "checking" state (audit #467 TD-59): the product asks
// on the background probe thread whether the file exists and shows the card
// as checking until the answer lands, but the gallery's policy answers
// synchronously so no scene depends on that timing. The state is staged on
// the view instead, the way the editors set it up: no confirmed path, no
// readout or status yet, nothing clickable, Browse with its plain label.
int renderReferenceCheckingScenes(const QDir& outDir, const QString& skinId, const QString& mode,
	const QString& configPath)
{
	// Staged inside the same table the rows' normal shots come from, so row
	// number, channel scope and width match and the shots compare side by side.
	const QList<GalleryRow> galleryLines = galleryRows();
	QList<QString> lines;
	for (const GalleryRow& row : galleryLines)
		lines.append(row.line);

	RowScene scene;
	const QList<FilterCardRow*> allRows = scene.buildRows(configPath, lines);
	if (allRows.size() != galleryLines.size())
	{
		qWarning("SkinGallery: checking scenes expected %lld rows, got %lld (%s %s)",
			static_cast<long long>(galleryLines.size()), static_cast<long long>(allRows.size()),
			qPrintable(skinId), qPrintable(mode));
		return 1;
	}

	const QStringList cards = { QStringLiteral("include"), QStringLiteral("convolution"),
		QStringLiteral("multiconvolution"), QStringLiteral("vst") };
	QList<FilterCardRow*> rowWidgets;
	for (const QString& card : cards)
	{
		FilterCardRow* rowWidget = nullptr;
		for (int i = 0; i < galleryLines.size(); i++)
		{
			if (galleryLines[i].name == card)
				rowWidget = allRows[i];
		}
		ReferenceCardView* view = rowWidget != nullptr ? rowWidget->findChild<ReferenceCardView*>() : nullptr;
		if (view == nullptr)
		{
			qWarning("SkinGallery: %s row has no reference card (%s %s)",
				qPrintable(card), qPrintable(skinId), qPrintable(mode));
			return 1;
		}
		rowWidgets.append(rowWidget);
		for (QAbstractButton* button : view->findChildren<QAbstractButton*>())
		{
			const QString role = button->property("refActionRole").toString();
			if (role == QLatin1String("browse"))
				button->setText(QString());
			else if (role == QLatin1String("openTarget") || role == QLatin1String("openPanel"))
				button->setEnabled(false);
			else if (role == QLatin1String("import"))
				button->setVisible(false);
		}
		ReferenceCardState state = view->state();
		state.checking = true;
		state.missing = false;
		state.fullPath.clear();
		state.readout.clear();
		state.statusText.clear();
		state.statusSeverity = ReferenceCardState::Severity::None;
		state.nameClickable = false;
		view->setState(state);
	}
	// The rows were laid out for the present file (a convolution card with its
	// readout); ask each body to fit the staged state, as a state change from
	// the editor would, before the grab.
	for (FilterCardRow* rowWidget : rowWidgets)
	{
		QScrollArea* body = rowWidget->findChild<QScrollArea*>(QStringLiteral("FilterCardEditorScroll"));
		if (body != nullptr && body->widget() != nullptr)
		{
			if (body->widget()->layout() != nullptr)
				body->widget()->layout()->activate();
			QEvent layoutRequest(QEvent::LayoutRequest);
			QCoreApplication::sendEvent(body->widget(), &layoutRequest);
		}
	}
	QApplication::processEvents();
	if (scene.scrollArea().widget() != nullptr && scene.scrollArea().widget()->layout() != nullptr)
		scene.scrollArea().widget()->layout()->activate();
	QApplication::processEvents();

	int failures = 0;
	for (int i = 0; i < rowWidgets.size(); i++)
	{
		failures += assertNoHorizontalScrollBar(rowWidgets[i], skinId, mode, cards[i], QStringLiteral("checking"));
		failures += saveGrab(rowWidgets[i], outDir, skinId, mode, cards[i], QStringLiteral("checking")) ? 0 : 1;
	}
	return failures;
}

// What every fixed scene of one skin and mode shares (audit #467 TD-38):
// where the shots go, the skin and mode they are named after, the gallery
// config the rows are built from, and the running failure count. Each
// render function below is one scene or scene group of renderSkin, called
// in the original order.
struct SkinRenderContext
{
	SkinRenderContext(const QDir& dir, const QString& skin, const QString& skinMode, const QString& config)
		: outDir(dir), skinId(skin), mode(skinMode), configPath(config)
	{
	}

	const QDir& outDir;
	const QString& skinId;
	const QString mode;
	const QString& configPath;
	int failures = 0;
};

// The search field fades its clear button in when a showcase types into it.
// Ending the fade here keeps two runs of the gallery identical.
void endAnimations(QWidget* widget)
{
	for (QPropertyAnimation* animation : widget->findChildren<QPropertyAnimation*>())
		animation->setCurrentTime(animation->totalDuration());
}

// The skin's "add filter" picker with the real template set, captured the
// same way the rows are. A throwaway FilterTable supplies the entries from
// the same command catalog chooseFilterTemplate consults at runtime.
void renderPickerScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	RowScene scene;
	scene.buildRows(configPath, { QStringLiteral("Preamp: -6 dB") });
	const FilterTable* table = scene.table();
	FilterPickerView* picker = SkinManager::instance()->createFilterPicker(nullptr);
	picker->setEntries(table != nullptr ? table->filterPickerEntries() : QList<FilterPickerEntry>());
	picker->adjustSize();
	picker->show();
	QApplication::processEvents();
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("normal")) ? 0 : 1;
	// Showcase states. Pickers that have not implemented a state render
	// their normal look (base no-op), so the shot count stays fixed.
	picker->galleryShowcase(FilterPickerView::GalleryShowcase::HoverFirstEntry);
	QApplication::processEvents();
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("hover")) ? 0 : 1;
	picker->galleryShowcase(FilterPickerView::GalleryShowcase::EmptySearch);
	QApplication::processEvents();
	endAnimations(picker);
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("empty")) ? 0 : 1;
	// The Phase & Time group. Without this the gallery only shows that the
	// all-pass left the parametric list, not where it went - and the list
	// is taller than the picker, so the group is below the fold in the
	// resting shot.
	picker->galleryShowcase(FilterPickerView::GalleryShowcase::PhaseAndTimeSearch);
	QApplication::processEvents();
	endAnimations(picker);
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("phasetime")) ? 0 : 1;
	// The Control group: the templates named "Name (Description)", so
	// the shot judges how the skin prints the description beside the
	// name (the Matrix board never opens on this bus by itself).
	picker->galleryShowcase(FilterPickerView::GalleryShowcase::ControlSearch);
	QApplication::processEvents();
	endAnimations(picker);
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("control")) ? 0 : 1;
	// The Effects group, below the fold in the resting shot: its icons, names
	// and descriptions, and on the Matrix board its bus.
	picker->galleryShowcase(FilterPickerView::GalleryShowcase::EffectsSearch);
	QApplication::processEvents();
	endAnimations(picker);
	failures += saveGrab(picker, outDir, skinId, mode, QStringLiteral("picker"), QStringLiteral("effects")) ? 0 : 1;
	delete picker;
}

// The full subwoofer-routing editor dialog, in the two states a user meets
// first: the seeded default for a stereo+LFE endpoint, and the built-in
// #246 preset. The dialog hosts the skin's routing renderer twice plus
// the response view, so it is judged per skin like the picker.
void renderRoutingDialogScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	const subroute::PresetCreateResult preset =
		subroute::createBuiltInPreset(
			subroute::kIssue246FrontRear41PresetId);
	const struct
	{
		QString state;
		subroute::SubwooferRoutingState value;
		bool expandRouting = false;
	} dialogStates[] = {
		{ QStringLiteral("default"),
			subwooferroutingeditor::buildDefaultState(
				{ L"L", L"R", L"LFE" }), false },
		{ QStringLiteral("preset"),
			preset.succeeded()
				? *preset.state
				: subwooferroutingeditor::buildDefaultState(
					{ L"L", L"R", L"LFE" }), false },
		{ QStringLiteral("expanded"),
			preset.succeeded()
				? *preset.state
				: subwooferroutingeditor::buildDefaultState(
					{ L"L", L"R", L"LFE" }), true }
	};
	if (!preset.succeeded())
	{
		qWarning("SkinGallery: built-in subwoofer-routing preset failed "
			"to instantiate; the srdialog preset shot falls back to "
			"the default state");
		failures++;
	}
	for (const auto& dialogState : dialogStates)
	{
		SubwooferRoutingEditorDialog dialog(dialogState.value, 48000);
		dialog.resize(1360, 810);
		dialog.show();
		QApplication::processEvents();

		const QWidget* presetFocus = dialog.findChild<QWidget*>(
			QStringLiteral("SubwooferRoutingPresetCombo"));
		if (presetFocus == nullptr || dialog.focusWidget() != presetFocus)
		{
			qWarning("SkinGallery: subwoofer-routing dialog did not start "
				"on the preset editor (%s %s)",
				qPrintable(skinId), qPrintable(mode));
			failures++;
		}

		const QList<RoutingView*> routingViews =
			dialog.findChildren<RoutingView*>();
		if (dialogState.expandRouting)
		{
			for (RoutingView* view : routingViews)
				view->galleryShowcase(QStringLiteral("expanded"));
			QApplication::processEvents();

			QScrollArea* contentScroll = dialog.findChild<QScrollArea*>(
				QStringLiteral("SubwooferRoutingContentScroll"));
			QWidget* buttons = dialog.findChild<QWidget*>(
				QStringLiteral("SubwooferRoutingButtonBox"));
			const bool needsVerticalScroll =
				skinId != QStringLiteral("studio");
			if (contentScroll == nullptr
				|| (needsVerticalScroll
					&& contentScroll->verticalScrollBar()->maximum() <= 0)
				|| buttons == nullptr || !buttons->isVisibleTo(&dialog)
				|| buttons->geometry().bottom()
					> dialog.contentsRect().bottom())
			{
				qWarning("SkinGallery: expanded subwoofer-routing dialog "
					"did not contain overflow or keep its actions visible "
					"(%s %s)", qPrintable(skinId), qPrintable(mode));
				failures++;
			}
		}
		failures += saveGrab(&dialog, outDir, skinId, mode,
			QStringLiteral("srdialog"), dialogState.state) ? 0 : 1;

		// Copy's add-channel field commits with Enter. Exercise the real
		// inline editor after the screenshot and prove the same key does not
		// accept the containing dialog.
		if (!routingViews.isEmpty())
		{
			routingViews.front()->galleryShowcase(
				QStringLiteral("addChannel"));
			QApplication::processEvents();
			QPointer<QLineEdit> inlineEditor =
				qobject_cast<QLineEdit*>(QApplication::focusWidget());
			if (inlineEditor == nullptr)
			{
				qWarning("SkinGallery: Copy add-channel editor did not "
					"take focus (%s %s)",
					qPrintable(skinId), qPrintable(mode));
				failures++;
			}
			else
			{
				QKeyEvent enterPress(QEvent::KeyPress,
					Qt::Key_Return, Qt::NoModifier);
				QApplication::sendEvent(inlineEditor, &enterPress);
				QApplication::processEvents();
			}
			if (!dialog.isVisible()
				|| dialog.result() == QDialog::Accepted)
			{
				qWarning("SkinGallery: Copy add-channel Enter accepted "
					"the subwoofer-routing dialog (%s %s)",
					qPrintable(skinId), qPrintable(mode));
				failures++;
			}
		}
		dialog.close();
		QApplication::processEvents();
	}
}

// The window chrome around the card list, each on its own replica.
void renderChromeScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	// The skin's main-toolbar chrome on a faithful replica (same object names
	// and widget train as MainWindow, dummy device data).
	{
		QToolBar* toolBar = buildToolbarReplica(nullptr);
		toolBar->resize(960, toolBar->sizeHint().height());
		toolBar->show();
		QApplication::processEvents();
		failures += saveGrab(toolBar, outDir, skinId, mode, QStringLiteral("toolbar"), QStringLiteral("normal")) ? 0 : 1;
		delete toolBar;
	}

	// The analysis dock's settings cell beside the graph, judged per skin
	// like the toolbar.
	{
		QWidget* panel = buildAnalysisPanelReplica(nullptr);
		panel->resize(960, 300);
		panel->show();
		QApplication::processEvents();
		failures += saveGrab(panel, outDir, skinId, mode, QStringLiteral("analysis"), QStringLiteral("normal")) ? 0 : 1;
		delete panel;
	}

	// Window chrome: the custom title bar over a dummy host. The Korean text
	// in the title is deliberate - it makes Hangul clipping/shaping defects
	// (reported from the field as "설정" rendering like "ㅅ정") visible in the
	// gallery on every machine, including CI.
	{
		QWidget host;
		host.setWindowTitle(QStringLiteral("Equalizer APO Configuration Editor — 설정.txt"));
		TitleBar* bar = new TitleBar(&host, nullptr);
		bar->resize(960, bar->sizeHint().height());
		bar->show();
		QApplication::processEvents();
		failures += saveGrab(bar, outDir, skinId, mode, QStringLiteral("titlebar"), QStringLiteral("normal")) ? 0 : 1;
		delete bar;
	}

	// Menu bar replica with the real top-level titles plus a Korean sample.
	{
		QMenuBar* menuBar = new QMenuBar(nullptr);
		menuBar->setObjectName(QStringLiteral("GalleryMenuBar"));
		menuBar->addMenu(QStringLiteral("File"));
		menuBar->addMenu(QStringLiteral("Edit"));
		menuBar->addMenu(QStringLiteral("View"));
		menuBar->addMenu(QStringLiteral("Settings"));
		menuBar->addMenu(QStringLiteral("Troubleshooting"));
		menuBar->addMenu(QStringLiteral("설정"));
		menuBar->resize(960, menuBar->sizeHint().height());
		menuBar->show();
		QApplication::processEvents();
		failures += saveGrab(menuBar, outDir, skinId, mode, QStringLiteral("menubar"), QStringLiteral("normal")) ? 0 : 1;
		delete menuBar;
	}

	// An open dropdown menu with representative content: modern tinted icons,
	// a checkable item, a separator, a disabled item and a Korean label.
	{
		const QColor ink(SkinManager::instance()->tokens().text);
		QMenu* menu = new QMenu();
		menu->setObjectName(QStringLiteral("GalleryMenu"));
		menu->addAction(TintedIcon::make(QStringLiteral(":/icons/modern/cut.svg"), ink, 18), QStringLiteral("Cut"));
		menu->addAction(TintedIcon::make(QStringLiteral(":/icons/modern/copy.svg"), ink, 18), QStringLiteral("Copy"));
		menu->addAction(TintedIcon::make(QStringLiteral(":/icons/modern/paste.svg"), ink, 18), QStringLiteral("Paste"));
		menu->addSeparator();
		QAction* checkable = menu->addAction(QStringLiteral("설정 항목 (Instant mode)"));
		checkable->setCheckable(true);
		checkable->setChecked(true);
		QAction* disabled = menu->addAction(TintedIcon::make(QStringLiteral(":/icons/modern/trash.svg"), ink, 18), QStringLiteral("Delete"));
		disabled->setEnabled(false);
		menu->show();
		QApplication::processEvents();
		failures += saveGrab(menu, outDir, skinId, mode, QStringLiteral("menu"), QStringLiteral("normal")) ? 0 : 1;
		delete menu;
	}

	// The Settings menu as MainWindow.ui builds it, with the checkable
	// "Automatic updates" item and the two submenus that hold the engine
	// options, and then each submenu on its own with its options in their
	// default state (the efficiency-core option is off by default, and is
	// shown here although a processor without such cores hides it). The labels go through the window's
	// catalogue, so EAPO_GALLERY_LANG shows the translated menu; without it
	// no catalogue is installed and they stay English. A plain function, not
	// tr, so lupdate does not list this file as a second home of the strings.
	{
		const auto label = [](const char* text) { return QCoreApplication::translate("MainWindow", text); };
		QMenu* menu = new QMenu();
		menu->setObjectName(QStringLiteral("GalleryMenu"));
		menu->addAction(label("APO settings"));
		menu->addAction(label("Open configuration folder"));
		menu->addAction(label("Open program folder"));
		menu->addSeparator();
		menu->addMenu(label("Language"));
		QAction* automatic = menu->addAction(label("Automatic updates"));
		automatic->setCheckable(true);
		automatic->setChecked(true);
		menu->addSeparator();
		menu->addMenu(label("Convolution processing options"));
		menu->addMenu(label("CPU management options"));
		menu->addMenu(label("EQ ASIO Loopback channels"));
		menu->addSeparator();
		menu->addAction(label("Reset all global preferences"));
		menu->addAction(label("Reset all file-specific preferences"));
		menu->show();
		QApplication::processEvents();
		failures += saveGrab(menu, outDir, skinId, mode, QStringLiteral("menu"), QStringLiteral("settings")) ? 0 : 1;
		delete menu;

		struct EngineOption { const char* text; bool checked; };
		struct Submenu { const char* state; EngineOption options[2]; };
		for (const Submenu& submenu : {
			Submenu{"convolutionoptions", {{"Ignore silence in convolution", true}, {"Multi-core convolution processing", true}}},
			Submenu{"cpuoptions", {{"Adjust the minimum CPU speed while audio plays", true}, {"Process audio on efficiency cores only", false}}}})
		{
			QMenu* options = new QMenu();
			options->setObjectName(QStringLiteral("GalleryMenu"));
			for (const EngineOption& engineOption : submenu.options)
			{
				QAction* option = options->addAction(label(engineOption.text));
				option->setCheckable(true);
				option->setChecked(engineOption.checked);
			}
			options->show();
			QApplication::processEvents();
			failures += saveGrab(options, outDir, skinId, mode, QStringLiteral("menu"), QString::fromLatin1(submenu.state)) ? 0 : 1;
			delete options;
		}

		// The number of EQ ASIO Loopback channels: one of nine, none by default.
		QMenu* channels = new QMenu();
		channels->setObjectName(QStringLiteral("GalleryMenu"));
		QActionGroup* group = new QActionGroup(channels);
		const auto counted = [](const char* text, const char* note) { return QCoreApplication::translate("MainWindow", text, note); };
		for (int count = 0; count <= 8; count++)
		{
			QAction* choice = channels->addAction(count == 0 ? label("None") : counted("%0", "loopback channels").arg(count));
			choice->setCheckable(true);
			choice->setChecked(count == 0);
			group->addAction(choice);
		}
		channels->show();
		QApplication::processEvents();
		failures += saveGrab(channels, outDir, skinId, mode, QStringLiteral("menu"), QStringLiteral("asioloopback")) ? 0 : 1;
		delete channels;
	}

	// The Troubleshooting menu as MainWindow.ui builds it.
	{
		QMenu* menu = new QMenu();
		menu->setObjectName(QStringLiteral("GalleryMenu"));
		const auto label = [](const char* text) { return QCoreApplication::translate("MainWindow", text); };
		menu->addAction(label("Open benchmark"));
		menu->addAction(label("Restart Windows audio service"));
		QAction* reload = menu->addAction(label("Reload plug-ins that crashed while processing"));
		reload->setCheckable(true);
		menu->addMenu(label("ASIO buffer"));
		menu->addAction(label("Check for updates"));
		menu->addAction(label("Report a problem"));
		menu->show();
		QApplication::processEvents();
		failures += saveGrab(menu, outDir, skinId, mode, QStringLiteral("menu"), QStringLiteral("troubleshooting")) ? 0 : 1;
		delete menu;

		// The buffer size the ASIO entries suggest: the device's and the
		// host's own by default, or one of nine sizes.
		QMenu* buffer = new QMenu();
		buffer->setObjectName(QStringLiteral("GalleryMenu"));
		QActionGroup* group = new QActionGroup(buffer);
		for (const int frames : {0, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096})
		{
			QAction* choice = buffer->addAction(frames == 0 ? label("Follow the device and the host") : QString::number(frames));
			choice->setCheckable(true);
			choice->setChecked(frames == 0);
			group->addAction(choice);
		}
		buffer->show();
		QApplication::processEvents();
		failures += saveGrab(buffer, outDir, skinId, mode, QStringLiteral("menu"), QStringLiteral("asiobuffer")) ? 0 : 1;
		delete buffer;
	}

	// The question the Editor asks at startup when audiodg still runs an
	// older engine than the installed one (MainWindow::doChecks).
	{
		QMessageBox box(QMessageBox::Question, QStringLiteral("Audio engine out of date"),
			QStringLiteral("The audio engine is still running Equalizer APO 2.64.0, but 2.65.0 is installed. "
				"Windows audio has to restart before the new version takes over.\n\n"
				"Restart Windows audio now? Sound stops for a few seconds."),
			QMessageBox::Yes | QMessageBox::No);
		box.setDefaultButton(QMessageBox::Yes);
		box.show();
		QApplication::processEvents();
		failures += saveGrab(&box, outDir, skinId, mode, QStringLiteral("enginerestart"), QStringLiteral("prompt")) ? 0 : 1;
		box.hide();
	}
}

// The insertion chrome between and after the cards.
void renderInsertionScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	// List-level insertion chrome (shared insertion contract,
	// docs/skins/README.md), judged per skin like the toolbar: the trailing
	// add row at rest and under the cursor, and the first-boundary seam in
	// its hover reveal (at rest it deliberately paints nothing, so a rest
	// shot would only ever be a blank strip).
	{
		AddCardRow addRow;
		addRow.resize(960, addRow.sizeHint().height());
		addRow.show();
		QApplication::processEvents();
		// The offscreen platform parks the cursor at (0,0), which lands inside
		// this window and delivers a synthetic Enter on show, and window
		// activation hands the row keyboard focus - both dress the "normal"
		// shot as hover+focus. Clear both so the at-rest state is what gets
		// judged.
		QEvent addRowLeave(QEvent::Leave);
		QApplication::sendEvent(&addRow, &addRowLeave);
		addRow.clearFocus();
		QApplication::processEvents();
		failures += saveGrab(&addRow, outDir, skinId, mode, QStringLiteral("addrow"), QStringLiteral("normal")) ? 0 : 1;
		QEnterEvent addRowEnter(QPointF(480, 10), QPointF(480, 10), QPointF(480, 10));
		QApplication::sendEvent(&addRow, &addRowEnter);
		QApplication::processEvents();
		failures += saveGrab(&addRow, outDir, skinId, mode, QStringLiteral("addrow"), QStringLiteral("hover")) ? 0 : 1;
		QEvent addRowLeaveAgain(QEvent::Leave);
		QApplication::sendEvent(&addRow, &addRowLeaveAgain);
		addRow.setPreviewFocused(true);
		QApplication::processEvents();
		failures += saveGrab(&addRow, outDir, skinId, mode, QStringLiteral("addrow"), QStringLiteral("focused")) ? 0 : 1;
	}
	{
		FilterInsertSeam seam;
		seam.resize(960, 10);
		seam.show();
		QEnterEvent seamEnter(QPointF(20, 5), QPointF(20, 5), QPointF(20, 5));
		QApplication::sendEvent(&seam, &seamEnter);
		QApplication::processEvents();
		failures += saveGrab(&seam, outDir, skinId, mode, QStringLiteral("seam"), QStringLiteral("hover")) ? 0 : 1;
	}
}

// The toast in its three messages.
void renderToastScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	// The auto-update toast over a plain palette host, with the real message
	// template so per-skin QSS is judged against representative text.
	{
		QWidget host;
		host.resize(960, 90);
		host.setAutoFillBackground(true);
		UpdateToast* toast = new UpdateToast(&host);
		host.show();
		toast->showMessage(QStringLiteral("Update 2.99.0 has been downloaded and will be applied when you close the editor."), 0);
		QApplication::processEvents();
		failures += saveGrab(toast, outDir, skinId, mode, QStringLiteral("toast"), QStringLiteral("normal")) ? 0 : 1;
	}

	// The same toast carrying the load notice: a line whose filter could not be
	// set up kept the whole configuration from being applied. No skin styles it
	// apart from the update notice yet; this shot is the baseline for that round.
	{
		QWidget host;
		host.resize(960, 90);
		host.setAutoFillBackground(true);
		UpdateToast* toast = new UpdateToast(&host);
		host.show();
		toast->showMessage(QStringLiteral("This configuration was not applied: the filter on line 12 of room.txt could not be prepared. Equalizer APO keeps playing the previous settings."), 0);
		QApplication::processEvents();
		failures += saveGrab(toast, outDir, skinId, mode, QStringLiteral("loadnotice"), QStringLiteral("normal")) ? 0 : 1;
	}

	// The removal notice (#456): the toast with its one action button, which
	// takes the Undo action's own label.
	{
		QWidget host;
		host.resize(960, 90);
		host.setAutoFillBackground(true);
		UpdateToast* toast = new UpdateToast(&host);
		host.show();
		toast->showMessage(QStringLiteral("Filter removed."), 0, QStringLiteral("Undo"), QStringLiteral("Ctrl+Z"), []() {});
		QApplication::processEvents();
		failures += saveGrab(toast, outDir, skinId, mode, QStringLiteral("removalnotice"), QStringLiteral("normal")) ? 0 : 1;
	}
}

// Every stateful form control the skins restyle, in every state that has
// its own QSS rule: check/partial/disabled checkboxes and radio buttons.
// This is the shot that catches a stylesheet whose checked box is only a
// filled square (the engine replaces native indicator drawing, so the
// check glyph must come from the sheet itself).
void renderFormControlsScene(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	QWidget controls;
	controls.setAutoFillBackground(true);
	QHBoxLayout* controlsLayout = new QHBoxLayout(&controls);
	controlsLayout->setContentsMargins(16, 12, 16, 12);
	controlsLayout->setSpacing(18);

	QCheckBox* checkedBox = new QCheckBox(QStringLiteral("Checked"), &controls);
	checkedBox->setChecked(true);
	controlsLayout->addWidget(checkedBox);

	QCheckBox* uncheckedBox = new QCheckBox(QStringLiteral("Unchecked"), &controls);
	controlsLayout->addWidget(uncheckedBox);

	QCheckBox* partialBox = new QCheckBox(QStringLiteral("Partial"), &controls);
	partialBox->setTristate(true);
	partialBox->setCheckState(Qt::PartiallyChecked);
	controlsLayout->addWidget(partialBox);

	QCheckBox* disabledBox = new QCheckBox(QStringLiteral("Disabled"), &controls);
	disabledBox->setChecked(true);
	disabledBox->setEnabled(false);
	controlsLayout->addWidget(disabledBox);

	QRadioButton* radioOn = new QRadioButton(QStringLiteral("Radio on"), &controls);
	radioOn->setChecked(true);
	controlsLayout->addWidget(radioOn);

	QRadioButton* radioOff = new QRadioButton(QStringLiteral("Radio off"), &controls);
	// Two radios in one widget share a button group; keep the second one
	// out of it so the first stays checked.
	radioOff->setAutoExclusive(false);
	controlsLayout->addWidget(radioOff);

	controlsLayout->addStretch(1);
	controls.resize(760, controls.sizeHint().height());
	controls.show();
	QApplication::processEvents();
	failures += saveGrab(&controls, outDir, skinId, mode, QStringLiteral("controls"), QStringLiteral("normal")) ? 0 : 1;
}

// What prepareFileDialog promises beyond the look (issue #508): no "new
// folder" button, and a right-click that asks for the shell menu of what is
// under it - the row, or the folder when the click lands on empty space -
// without Qt's own menu opening as well. The shell menu itself is not shown:
// the presenter seam records the request instead.
int checkFileDialogContract(QFileDialog& dialog, QTreeView* view, const QString& skinId)
{
	int failures = 0;
	const QToolButton* newFolder = dialog.findChild<QToolButton*>(QStringLiteral("newFolderButton"));
	if (newFolder != nullptr && newFolder->isVisibleTo(&dialog))
	{
		qWarning("SkinGallery: %s file dialog still shows the new-folder button", qPrintable(skinId));
		failures++;
	}
	if (view == nullptr || view->model() == nullptr || view->model()->rowCount(view->rootIndex()) < 1)
	{
		qWarning("SkinGallery: %s file dialog has no rows to right-click", qPrintable(skinId));
		return failures + 1;
	}

	QList<FileDialogShellMenu::Request> requests;
	FileDialogShellMenu::setPresenterForTest(
		[&requests](QFileDialog&, const FileDialogShellMenu::Request& request) { requests.append(request); });
	// Qt's own handler, were it still connected, would sit in QMenu::exec;
	// this closes such a menu so the run fails instead of hanging.
	bool strayMenu = false;
	QTimer strayWatch;
	QObject::connect(&strayWatch, &QTimer::timeout, &strayWatch, [&strayMenu]()
		{
			if (QWidget* popup = QApplication::activePopupWidget())
			{
				strayMenu = true;
				popup->close();
			}
		});
	strayWatch.start(50);

	const QModelIndex firstRow = view->model()->index(0, 0, view->rootIndex());
	const QString firstPath = QDir::toNativeSeparators(firstRow.data(QFileSystemModel::FilePathRole).toString());
	emit view->customContextMenuRequested(view->visualRect(firstRow).center());
	// Below the last row: the folder background.
	emit view->customContextMenuRequested(QPoint(view->viewport()->width() / 2, view->viewport()->height() - 2));
	QApplication::processEvents(QEventLoop::AllEvents, 120);
	strayWatch.stop();
	FileDialogShellMenu::setPresenterForTest({});

	const QString folder = QDir::toNativeSeparators(dialog.directory().absolutePath());
	if (strayMenu)
	{
		qWarning("SkinGallery: %s file dialog still opens Qt's own context menu", qPrintable(skinId));
		failures++;
	}
	if (requests.size() != 2
		|| requests[0].items != QStringList{ firstPath } || firstPath.isEmpty() || requests[0].folder != folder
		|| !requests[1].items.isEmpty() || requests[1].folder != folder)
	{
		qWarning("SkinGallery: %s file dialog right-click asked for the wrong shell menu (%lld requests)",
			qPrintable(skinId), static_cast<long long>(requests.size()));
		failures++;
	}
	return failures;
}

// The skinned file dialog (FileDialogs::prepareFileDialog): Qt's widget
// dialog under the app-wide sheet, its navigation buttons dressed through
// ISkin::styleFileDialog. The fixture's pinned timestamps keep the Detail
// columns deterministic, and the sidebar is overridden with fixture-local
// folders so its labels do not depend on this machine's user folders.
void renderFileDialogScene(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	const QString fixturePath = buildFileDialogFixture(galleryFixtureRoot());
	if (fixturePath.isEmpty())
	{
		qWarning("SkinGallery: could not build the file dialog fixture");
		failures += 1;
	}
	else
	{
		QFileDialog dialog(nullptr, QStringLiteral("Open file"), fixturePath, QStringLiteral("*.txt"));
		dialog.setFileMode(QFileDialog::ExistingFiles);
		dialog.setNameFilter(QStringLiteral("E-APO configurations (*.txt)"));
		FileDialogs::prepareFileDialog(dialog);
		dialog.setSidebarUrls({ QUrl::fromLocalFile(QDir(fixturePath).filePath(QStringLiteral("config"))),
			QUrl::fromLocalFile(QDir(fixturePath).filePath(QStringLiteral("IRs"))) });
		dialog.show();
		// QFileSystemModel lists directories on a worker thread; wait for
		// the four fixture rows (config, IRs, demo, voice) to land before
		// grabbing.
		QTreeView* view = dialog.findChild<QTreeView*>(QStringLiteral("treeView"));
		QElapsedTimer listTimer;
		listTimer.start();
		while (listTimer.elapsed() < 3000
			&& (view == nullptr || view->model() == nullptr || view->model()->rowCount(view->rootIndex()) < 4))
			QApplication::processEvents(QEventLoop::AllEvents, 50);
		failures += saveGrab(&dialog, outDir, skinId, mode, QStringLiteral("filedialog"), QStringLiteral("normal")) ? 0 : 1;
		failures += checkFileDialogContract(dialog, view, skinId);
	}
}

// The analysis graph and its metric switch.
void renderGraphScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	int& failures = ctx.failures;
	// The analysis dock's response graph over the deterministic synthetic
	// spectrum (boosts, cuts and a clipping shelf so the over-0dB emphasis
	// shows), at rest and with the pinned cursor readout.
	{
		EqGraphView graph;
		graph.resize(940, 220);
		graph.setResponse(galleryAnalysisResponse(), QStringLiteral("All"));
		graph.show();
		QApplication::processEvents();
		failures += saveGrab(&graph, outDir, skinId, mode, QStringLiteral("graph"), QStringLiteral("normal")) ? 0 : 1;
		graph.setPreviewCursor(0.62);
		QApplication::processEvents();
		failures += saveGrab(&graph, outDir, skinId, mode, QStringLiteral("graph"), QStringLiteral("cursor")) ? 0 : 1;
	}

	// The same graph showing what a magnitude plot cannot: an all-pass's phase
	// and its group delay. The fixture is a real 2nd-order all-pass evaluated
	// from the engine's own coefficients, so these shots show the filter rather
	// than a drawing of one, and the cursor is pinned to prove the readout
	// changes unit with the metric.
	{
		EqGraphView graph;
		graph.resize(940, 220);
		graph.setResponse(galleryAllPassResponse(), QStringLiteral("All"));
		graph.setPreviewCursor(0.62);
		graph.show();
		graph.setMetric(AnalysisMetric::PhaseDegrees);
		QApplication::processEvents();
		failures += saveGrab(&graph, outDir, skinId, mode, QStringLiteral("graph"), QStringLiteral("phase")) ? 0 : 1;
		graph.setMetric(AnalysisMetric::GroupDelayMs);
		QApplication::processEvents();
		failures += saveGrab(&graph, outDir, skinId, mode, QStringLiteral("graph"), QStringLiteral("groupdelay")) ? 0 : 1;
	}

	// The metric switch itself, in its three positions plus hover, so the new
	// segmented control is judged as a control and not only in situ.
	{
		SegmentedControl segment;
		segment.setLabels({ QStringLiteral("Mag"), QStringLiteral("Phase"), QStringLiteral("GD") });
		segment.resize(230, segment.sizeHint().height());
		// Window activation offscreen hands the lone control the keyboard
		// focus after show(). Only the preview hook should request focus.
		segment.setFocusPolicy(Qt::NoFocus);
		segment.show();
		// setPreviewState rather than setCurrentIndex: the indicator animates,
		// and a shot taken while it travels differs from run to run.
		segment.setPreviewState(0, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment"), QStringLiteral("normal")) ? 0 : 1;
		segment.setPreviewState(1, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment"), QStringLiteral("selected")) ? 0 : 1;
		segment.setPreviewState(1, 2);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment"), QStringLiteral("hover")) ? 0 : 1;
		// Focus on the whole control shows on the latched part; with the
		// pointer on another key, each key still has one edge.
		segment.setPreviewFocused(true);
		segment.setPreviewState(1, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment"), QStringLiteral("focused")) ? 0 : 1;
		segment.setPreviewState(1, 2);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment"), QStringLiteral("focushover")) ? 0 : 1;
	}

	// The two-option form every card editor uses (the all-pass ORDER, the
	// Hilbert Direction, the Velvet Mode), in the same five states.
	// The pointer and the focused states rest on the first option with the
	// pointer on the second, the one a click would move to.
	{
		SegmentedControl segment;
		segment.setLabels({ QStringLiteral("Static"), QStringLiteral("Dynamic") });
		segment.resize(160, segment.sizeHint().height());
		segment.setFocusPolicy(Qt::NoFocus);
		segment.show();
		segment.setPreviewState(0, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment2"), QStringLiteral("normal")) ? 0 : 1;
		segment.setPreviewState(1, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment2"), QStringLiteral("selected")) ? 0 : 1;
		segment.setPreviewState(0, 1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment2"), QStringLiteral("hover")) ? 0 : 1;
		segment.setPreviewFocused(true);
		segment.setPreviewState(0, -1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment2"), QStringLiteral("focused")) ? 0 : 1;
		segment.setPreviewState(0, 1);
		QApplication::processEvents();
		failures += saveGrab(&segment, outDir, skinId, mode, QStringLiteral("segment2"), QStringLiteral("focushover")) ? 0 : 1;
		segment.setPreviewFocused(false);
		// After the shots, so they stay the bytes they were: every skin's cells
		// answer a click on them, and Rack, which stacks the two options as an
		// upright toggle with the names beside it, also answers a click on each
		// printed name. The names are found on the control as this run renders
		// it and as screens at 150 % and 200 % render it, so a run at 100 %
		// also checks that a centre read off device pixels is clicked where it
		// lies on the control.
		QList<qreal> legendRatios = { segment.devicePixelRatioF() };
		for (const qreal ratio : { 1.5, 2.0 })
		{
			if (!legendRatios.contains(ratio))
				legendRatios.append(ratio);
		}
		QList<QPointF> legendPoints;
		if (skinId.trimmed() == QStringLiteral("rack"))
		{
			for (const qreal ratio : legendRatios)
			{
				const QList<QPointF> lines = stackedLegendCentres(segment, ratio);
				if (lines.size() != 2)
				{
					qWarning("SkinGallery: segment2 %s_%s: the toggle's two legends were not found at %.2gx",
						qPrintable(skinId), qPrintable(mode), ratio);
					failures++;
					continue;
				}
				legendPoints += lines;
			}
		}
		failures += assertSegmentClicksAnswer(segment, legendPoints, skinId, mode, "segment2");

		// The same control on a rising scale (the Hilbert card's Direction,
		// -90 then +90): stacked, the higher option is on top, so Rack's upper
		// line and upper cell answer for option 1; side by side nothing moves.
		segment.setLabels({ QStringLiteral("-90"), QStringLiteral("+90") });
		segment.setRisingScale(true);
		segment.setPreviewState(0, -1);
		QApplication::processEvents();
		QList<QPointF> risingLegends;
		if (skinId.trimmed() == QStringLiteral("rack"))
		{
			for (const qreal ratio : legendRatios)
			{
				const QList<QPointF> lines = stackedLegendCentres(segment, ratio);
				if (lines.size() != 2)
				{
					qWarning("SkinGallery: segment2 rising %s_%s: the toggle's two legends were not found at %.2gx",
						qPrintable(skinId), qPrintable(mode), ratio);
					failures++;
					continue;
				}
				// Upper line = option 1, lower line = option 0.
				risingLegends += { lines.at(1), lines.at(0) };
			}
		}
		failures += assertSegmentClicksAnswer(segment, risingLegends, skinId, mode, "segment2-rising");
		// And in plain geometry, independent of the shared tiling: stacked, the
		// upper quarter answers 1 and the lower 0; side by side, left 0, right 1.
		{
			const bool stacked = SkinManager::instance()->segmentedControlAxis(2) == Qt::Vertical;
			const QSizeF size(segment.size());
			const QPointF first = stacked ? QPointF(size.width() / 2.0, size.height() * 0.75) : QPointF(size.width() * 0.25, size.height() / 2.0);
			const QPointF second = stacked ? QPointF(size.width() / 2.0, size.height() * 0.25) : QPointF(size.width() * 0.75, size.height() / 2.0);
			const QPointF points[2] = { first, second };
			for (int i = 0; i < 2; i++)
			{
				segment.setPreviewState(1 - i, -1);
				QMouseEvent down(QEvent::MouseButtonPress, points[i], segment.mapToGlobal(points[i]), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
				QApplication::sendEvent(&segment, &down);
				QMouseEvent up(QEvent::MouseButtonRelease, points[i], segment.mapToGlobal(points[i]), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
				QApplication::sendEvent(&segment, &up);
				if (segment.currentIndex() != i)
				{
					qWarning("SkinGallery: segment2-rising %s_%s: a click at (%.1f, %.1f) chose option %d, expected %d",
						qPrintable(skinId), qPrintable(mode), points[i].x(), points[i].y(), segment.currentIndex(), i);
					failures++;
				}
			}
			segment.setPreviewState(0, -1);
		}
	}
}

// The Copy channel fold over a synthetic 7.1 endpoint. The row matrix's
// card path is deliberately deviceless, so the device-channel seeding
// (and therefore the fold: collapsed rows, the reveal control, the
// add-channel entry) never shows there. Four states: the routed line
// collapsed to its two involved channels, the same line fully expanded,
// the add-channel editor open with a name typed, and an empty Copy
// showing its two representative channels.
void renderCopyFoldScene(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	auto surround = std::make_shared<GalleryAPOInfo>(
		L"Speakers", L"Example Audio 7.1", false, true, 8, 0x63F);
	RowScene scene;
	QList<FilterCardRow*> rows = scene.buildRows(configPath,
		{ QStringLiteral("Copy: VC=0.5*L+0.5*R R=L"), QStringLiteral("Copy:") },
		surround, 0x63F);
	if (rows.size() != 2)
	{
		qWarning("SkinGallery: copy fold scene expected 2 rows, got %lld (%s %s)",
			static_cast<long long>(rows.size()), qPrintable(skinId), qPrintable(mode));
		failures += 4;
	}
	else
	{
		FilterTable* table = scene.table();
		auto settle = [&]() {
			QApplication::processEvents();
			if (table != nullptr && table->layout() != nullptr)
				table->layout()->activate();
			QApplication::processEvents();
		};
		failures += assertNoHorizontalScrollBar(rows[0], skinId, mode, QStringLiteral("copyfold"), QStringLiteral("normal"));
		failures += saveGrab(rows[0], outDir, skinId, mode, QStringLiteral("copyfold"), QStringLiteral("normal")) ? 0 : 1;
		failures += saveGrab(rows[1], outDir, skinId, mode, QStringLiteral("copyfold"), QStringLiteral("empty")) ? 0 : 1;
		RoutingView* view = rows[0]->findChild<RoutingView*>();
		if (view == nullptr)
		{
			qWarning("SkinGallery: copy fold scene has no routing view (%s %s)",
				qPrintable(skinId), qPrintable(mode));
			failures += 2;
		}
		else
		{
			view->galleryShowcase(QStringLiteral("expanded"));
			settle();
			failures += assertNoHorizontalScrollBar(rows[0], skinId, mode, QStringLiteral("copyfold"), QStringLiteral("expanded"));
			failures += assertBodyInsideCard(rows[0], skinId, mode, QStringLiteral("copyfold"), QStringLiteral("expanded"));
			failures += saveGrab(rows[0], outDir, skinId, mode, QStringLiteral("copyfold"), QStringLiteral("expanded")) ? 0 : 1;
			view->galleryShowcase(QStringLiteral("addChannel"));
			settle();
			failures += saveGrab(rows[0], outDir, skinId, mode, QStringLiteral("copyfold"), QStringLiteral("editor")) ? 0 : 1;
			// The inline source editor on the routed line's first summand,
			// next to the open prompt. Only the minimal step list has one;
			// the other renderers edit in place and record the same view
			// again here, which keeps the shot-count contract uniform.
			view->galleryShowcase(QStringLiteral("editSource:VC"));
			settle();
			failures += saveGrab(rows[0], outDir, skinId, mode, QStringLiteral("copyfold"), QStringLiteral("sourceeditor")) ? 0 : 1;
		}
	}
}

// MultiConvolution shares Copy's target-channel fold, but its source side
// is the selected WAV's fixed channel list. This 4-channel BRIR over a 7.1
// endpoint proves both halves of that contract in every renderer: the
// collapsed card lists only mapped L/R outputs while retaining source
// ports 0..3, and the reveal control expands all eight outputs.
void renderMultiConvFoldScene(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	auto surround = std::make_shared<GalleryAPOInfo>(
		L"Speakers", L"Example Audio 7.1", false, true, 8, 0x63F);
	RowScene scene;
	QList<FilterCardRow*> rows = scene.buildRows(configPath,
		{ QStringLiteral("MultiConvolution: L=0+1 R=2+3 brir.wav") },
		surround, 0x63F);
	if (rows.size() != 1)
	{
		qWarning("SkinGallery: MultiConvolution fold scene expected 1 row, got %lld (%s %s)",
			static_cast<long long>(rows.size()), qPrintable(skinId), qPrintable(mode));
		failures += 2;
	}
	else
	{
		FilterTable* table = scene.table();
		auto settle = [&]() {
			QApplication::processEvents();
			if (table != nullptr && table->layout() != nullptr)
				table->layout()->activate();
			QApplication::processEvents();
		};
		failures += assertNoHorizontalScrollBar(rows[0], skinId, mode,
			QStringLiteral("multiconvfold"), QStringLiteral("normal"));
		failures += saveGrab(rows[0], outDir, skinId, mode,
			QStringLiteral("multiconvfold"), QStringLiteral("normal")) ? 0 : 1;
		// MultiConvolution rebuilds its routing view after file metadata
		// and device channels arrive. The superseded view is hidden and
		// deleteLater'd, but processEvents does not guarantee deferred
		// deletion here; choose the live visible child explicitly.
		RoutingView* view = nullptr;
		for (RoutingView* candidate : rows[0]->findChildren<RoutingView*>())
			if (candidate->isVisible())
				view = candidate;
		if (view == nullptr)
		{
			qWarning("SkinGallery: MultiConvolution fold scene has no routing view (%s %s)",
				qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			view->galleryShowcase(QStringLiteral("expanded"));
			settle();
			failures += assertNoHorizontalScrollBar(rows[0], skinId, mode,
				QStringLiteral("multiconvfold"), QStringLiteral("expanded"));
			failures += assertBodyInsideCard(rows[0], skinId, mode,
				QStringLiteral("multiconvfold"), QStringLiteral("expanded"));
			failures += saveGrab(rows[0], outDir, skinId, mode,
				QStringLiteral("multiconvfold"), QStringLiteral("expanded")) ? 0 : 1;
		}
	}
}

// The channel-mapping section of the Send and MultiConvolution cards with its
// fold closed: the section head keeps its caption and prints the routing as
// the line writes it. The third row is a Send line whose routing is longer
// than the card is wide, which the summary must elide instead of widening the
// card (the no-horizontal-scrollbar check is the gate for that).
void renderRoutingSectionScene(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	const QStringList states = { QStringLiteral("send"), QStringLiteral("multiconvolution"),
		QStringLiteral("long") };
	auto surround = std::make_shared<GalleryAPOInfo>(
		L"Speakers", L"Example Audio 7.1", false, true, 8, 0x63F);
	RowScene scene;
	QList<FilterCardRow*> rows = scene.buildRows(configPath,
		{ QStringLiteral("Send: {0d6a0000-0000-4000-8000-000000000002} L=L+0.5*R R=R Latency=20"),
		  QStringLiteral("MultiConvolution: L=0+1 R=2+3 brir.wav"),
		  QStringLiteral("Send: {0d6a0000-0000-4000-8000-000000000002}"
			  " L=0.5*L+0.5*C+0.35*SL+0.35*RL+0.25*LFE+0.1*R+0.1*SR+0.1*RR"
			  " R=0.5*R+0.5*C+0.35*SR+0.35*RR+0.25*LFE+0.1*L+0.1*SL+0.1*RL") },
		surround, 0x63F);
	if (rows.size() != states.size())
	{
		qWarning("SkinGallery: routing fold scene expected %lld rows, got %lld (%s %s)",
			static_cast<long long>(states.size()), static_cast<long long>(rows.size()),
			qPrintable(skinId), qPrintable(mode));
		failures += int(states.size());
		return;
	}

	FilterTable* table = scene.table();
	auto settle = [&]() {
		QApplication::processEvents();
		if (table != nullptr && table->layout() != nullptr)
			table->layout()->activate();
		QApplication::processEvents();
	};
	for (int i = 0; i < rows.size(); i++)
	{
		RoutingSectionHead* head = rows[i]->findChild<RoutingSectionHead*>();
		if (head == nullptr || !head->isVisibleTo(rows[i]))
		{
			qWarning("SkinGallery: routing fold scene '%s' has no section head (%s %s)",
				qPrintable(states[i]), qPrintable(skinId), qPrintable(mode));
			failures++;
			continue;
		}
		head->foldButton()->click();
		settle();
		if (!head->isFolded())
		{
			qWarning("SkinGallery: routing fold scene '%s' did not fold (%s %s)",
				qPrintable(states[i]), qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		failures += assertNoHorizontalScrollBar(rows[i], skinId, mode, QStringLiteral("routingfold"), states[i]);
		failures += saveGrab(rows[i], outDir, skinId, mode, QStringLiteral("routingfold"), states[i]) ? 0 : 1;
	}
}

// Review tool: whole documents named by a spec file, each rendered as one
// table capture (EAPO_GALLERY_PROBE), so a change to card chrome can be
// judged on a full configuration instead of one row at a time. Each card's
// height is logged on a PROBE line, which makes a height change measurable.
// One spec per line:
//   name|channel count|channel mask (hex)|viewport width|line 1;;line 2;;...
// A channel count above 0 gives the table a synthetic device of that
// layout.
void renderProbeScenes(SkinRenderContext& ctx)
{
	QFile specFile(qEnvironmentVariable("EAPO_GALLERY_PROBE"));
	if (!specFile.open(QIODevice::ReadOnly))
	{
		qWarning("SkinGallery: cannot read the probe spec");
		ctx.failures++;
		return;
	}
	const QStringList specs = QString::fromUtf8(specFile.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	for (const QString& specLine : specs)
	{
		const QStringList parts = specLine.trimmed().split(QLatin1Char('|'));
		if (parts.size() != 5)
			continue;
		const int channels = parts[1].toInt();
		const unsigned long mask = parts[2].toULong(nullptr, 16);
		const int width = parts[3].toInt();
		const QList<QString> lines = parts[4].split(QStringLiteral(";;"));
		std::shared_ptr<GalleryAPOInfo> device;
		if (channels > 0)
			device = std::make_shared<GalleryAPOInfo>(L"Speakers", L"Probe Audio", false, true, channels, mask);
		RowScene scene(QSize(width, 720));
		QList<FilterCardRow*> rows = scene.buildGateRows(ctx.configPath, lines, device, mask);
		FilterTable* table = scene.table();
		for (int pass = 0; pass < 6; pass++)
		{
			QApplication::processEvents();
			if (table != nullptr && table->layout() != nullptr)
				table->layout()->activate();
		}
		QApplication::processEvents();
		QStringList heights;
		int bars = 0;
		for (FilterCardRow* row : rows)
		{
			heights.append(QString::number(row->height()));
			for (const QScrollBar* bar : row->findChildren<QScrollBar*>())
				if (bar->orientation() == Qt::Horizontal && bar->isVisible())
					bars++;
		}
		qWarning("PROBE %s %s %s: rows %s, table %dx%d, sideways bars %d", qPrintable(ctx.skinId), qPrintable(ctx.mode),
			qPrintable(parts[0]), qPrintable(heights.join(QLatin1Char(','))),
			table != nullptr ? table->width() : -1, table != nullptr ? table->height() : -1, bars);
		if (table != nullptr)
			saveGrab(table, ctx.outDir, ctx.skinId, ctx.mode, QStringLiteral("probe"), parts[0]);
	}
}

// Whole-table shots whose presentation spans rows.
void renderTableScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	// The dynamic-commands logic block (If/ElseIf/Else/EndIf/Eval), captured
	// as one whole-table shot so the scope presentation that spans rows
	// (rails, brackets, the relay bus) is judged in context. The offscreen
	// gallery runs no analysis, so the engine load facts every skin's
	// presentation reads (branch lamps, TRUE/FALSE readouts, cancelled rows)
	// are injected synthetically: the outer If is taken, the nested If is
	// false, the ElseIf chain is short-circuited and the Else is dead.
	{
		RowScene scene;
		scene.buildRows(configPath, {
			QStringLiteral("Eval: bassBoost = 6"),
			QStringLiteral("If: outputChannelCount >= 6"),
			QStringLiteral("Preamp: -3 dB"),
			QStringLiteral("If: sampleRate > 48000"),
			QStringLiteral("Delay: 0.25 ms"),
			QStringLiteral("EndIf:"),
			QStringLiteral("ElseIf: outputChannelCount == 4"),
			QStringLiteral("Preamp: -1.5 dB"),
			QStringLiteral("Else:"),
			QStringLiteral("Preamp: 0 dB"),
			QStringLiteral("EndIf:"),
			QStringLiteral("Delay: 5 ms")
		});
		FilterTable* table = scene.table();
		if (table == nullptr)
		{
			qWarning("SkinGallery: logic scene has no table (%s %s)", qPrintable(skinId), qPrintable(mode));
			failures += 1;
		}
		else
		{
			auto fact = [](int line, ConfigLoadTraceEntry::Kind kind, ConfigLoadTraceEntry::Result result,
				bool active, const wchar_t* text = L"") {
				ConfigLoadTraceEntry entry;
				entry.line = line;
				entry.kind = kind;
				entry.result = result;
				entry.active = active;
				entry.text = text;
				return entry;
			};
			table->setLoadTraceFacts({
				fact(1, ConfigLoadTraceEntry::Kind::Eval, ConfigLoadTraceEntry::Result::NotEvaluated, false, L"6"),
				fact(2, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::True, true),
				fact(4, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::False, false),
				fact(5, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false),
				fact(7, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::NotEvaluated, false),
				fact(8, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false),
				fact(9, ConfigLoadTraceEntry::Kind::ElseBranch, ConfigLoadTraceEntry::Result::NotEvaluated, false),
				fact(10, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false)
			});
			QApplication::processEvents();
			failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("logic"), QStringLiteral("normal")) ? 0 : 1;
		}
	}

	// A line whose filter could not be set up (a plug-in that does not load),
	// so the engine rolled the whole configuration back. The fact is injected
	// the way the logic scene injects its facts. No skin paints it yet: the row
	// carries it only as a tooltip, so this shot pins the row as it looks today.
	{
		RowScene scene(QSize(960, 240));
		scene.buildRows(configPath, {
			QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71"),
			QStringLiteral("VSTPlugin: Library missing.dll")
		});
		FilterTable* table = scene.table();
		if (table == nullptr)
		{
			qWarning("SkinGallery: setup error scene has no table (%s %s)", qPrintable(skinId), qPrintable(mode));
			failures += 1;
		}
		else
		{
			ConfigLoadTraceEntry setupError;
			setupError.line = 2;
			setupError.kind = ConfigLoadTraceEntry::Kind::SetupError;
			setupError.error = true;
			setupError.text = L"could not be set up (test), so the configuration was not applied";
			table->setLoadTraceFacts({setupError});
			QApplication::processEvents();
			failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("setuperror"), QStringLiteral("normal")) ? 0 : 1;
		}
	}

	// A Channel: selection group, captured as one whole-table shot: member
	// rows inherit the selection's badges (channel identity on every member,
	// where the rail only shows extent), the Copy member keeps its own
	// destination badges, and Channel: ALL returns the tail to unbadged.
	{
		RowScene scene(QSize(960, 560));
		scene.buildRows(configPath, {
			QStringLiteral("Channel: L R"),
			QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71"),
			QStringLiteral("Delay: 5 ms"),
			QStringLiteral("Copy: SL=L SR=R"),
			QStringLiteral("Channel: ALL"),
			QStringLiteral("Preamp: -3 dB")
		});
		FilterTable* table = scene.table();
		if (table == nullptr)
		{
			qWarning("SkinGallery: channel scope scene has no table (%s %s)", qPrintable(skinId), qPrintable(mode));
			failures += 1;
		}
		else
		{
			QApplication::processEvents();
			failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("channelscope"), QStringLiteral("normal")) ? 0 : 1;
		}
	}
}

// The Velvet card at full and at compact dock width.
void renderVelvetScenes(SkinRenderContext& ctx)
{
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	// The expanded state is part of the card contract: all expert controls
	// remain reachable without changing the compact default presentation.
	{
		RowScene scene;
		const QList<FilterCardRow*> rows = scene.buildRows(configPath, {
			QStringLiteral("Velvet: Mode=Dynamic Amount=100% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136")
		});
		if (rows.size() != 1)
		{
			qWarning("SkinGallery: Velvet advanced scene has no row (%s %s)",
				qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			QToolButton* toggle = rows[0]->findChild<QToolButton*>(QStringLiteral("VelvetAdvancedToggle"));
			if (toggle == nullptr)
			{
				qWarning("SkinGallery: Velvet advanced toggle missing (%s %s)",
					qPrintable(skinId), qPrintable(mode));
				failures++;
			}
			else
			{
				toggle->setChecked(true);
				QApplication::processEvents();
				if (rows[0]->layout() != nullptr)
					rows[0]->layout()->activate();
				QApplication::processEvents();
				failures += assertNoHorizontalScrollBar(rows[0], skinId, mode,
					QStringLiteral("velvet-advanced"), QStringLiteral("normal"));
				failures += saveGrab(rows[0], outDir, skinId, mode,
					QStringLiteral("velvet-advanced"), QStringLiteral("normal")) ? 0 : 1;
			}
		}
	}

	// A compact dock width catches accidental horizontal minimums in the
	// parameter row. The primary controls must wrap/contract without forcing a
	// horizontal scrollbar; advanced controls stay folded.
	{
		RowScene scene(QSize(520, 640));
		const QList<FilterCardRow*> rows = scene.buildRows(configPath, {
			QStringLiteral("Velvet: Mode=Dynamic Amount=100% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136")
		});
		if (rows.size() != 1)
		{
			qWarning("SkinGallery: Velvet narrow scene has no row (%s %s)",
				qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			failures += assertNoHorizontalScrollBar(rows[0], skinId, mode,
				QStringLiteral("velvet-narrow"), QStringLiteral("normal"));
			failures += saveGrab(rows[0], outDir, skinId, mode,
				QStringLiteral("velvet-narrow"), QStringLiteral("normal")) ? 0 : 1;
		}
	}
}

// Keyboard focus inside the card list. The card is focused through the same
// public path a click on it takes (FilterTable::selectOnlyFromCard), which is
// what CommandRowInfo.focused reads; the plot takes the widget's preview
// hook, because which offscreen widget holds the real focus depends on window
// activation.
void renderFocusScenes(SkinRenderContext& ctx)
{
	const QList<GalleryRow> galleryLines = galleryRows();
	QList<QString> lines;
	for (const GalleryRow& row : galleryLines)
		lines.append(row.line);

	RowScene scene;
	const QList<FilterCardRow*> allRows = scene.buildRows(ctx.configPath, lines);
	FilterTable* table = scene.table();
	if (allRows.size() != galleryLines.size() || table == nullptr
		|| table->documentItems().size() != galleryLines.size())
	{
		qWarning("SkinGallery: focus scenes could not build the rows (%s %s)",
			qPrintable(ctx.skinId), qPrintable(ctx.mode));
		ctx.failures++;
		return;
	}
	const auto rowIndex = [&galleryLines](const QString& name) {
		for (int i = 0; i < galleryLines.size(); i++)
		{
			if (galleryLines[i].name == name)
				return i;
		}
		return -1;
	};
	const int filterRow = rowIndex(QStringLiteral("filter"));
	const int graphicRow = rowIndex(QStringLiteral("graphiceq"));
	GraphicEQPlotWidget* plot = graphicRow >= 0 ? allRows[graphicRow]->findChild<GraphicEQPlotWidget*>() : nullptr;
	if (filterRow < 0 || plot == nullptr)
	{
		qWarning("SkinGallery: focus scenes are missing a row (%s %s)",
			qPrintable(ctx.skinId), qPrintable(ctx.mode));
		ctx.failures++;
		return;
	}

	table->selectOnlyFromCard(table->documentItems().at(filterRow));
	QApplication::processEvents();
	ctx.failures += saveGrab(allRows[filterRow], ctx.outDir, ctx.skinId, ctx.mode,
		QStringLiteral("focus"), QStringLiteral("card")) ? 0 : 1;

	plot->setPreviewFocused(true);
	QApplication::processEvents();
	ctx.failures += saveGrab(allRows[graphicRow], ctx.outDir, ctx.skinId, ctx.mode,
		QStringLiteral("focus"), QStringLiteral("geqplot")) ? 0 : 1;
}

// The rowScenarios() scenes, for a skin that draws Modern rows.
void renderRowScenes(SkinRenderContext& ctx)
{
	if (!SkinManager::instance()->supportsRowMode())
		return;
	const QDir& outDir = ctx.outDir;
	const QString& skinId = ctx.skinId;
	const QString& mode = ctx.mode;
	const QString& configPath = ctx.configPath;
	int& failures = ctx.failures;
	// saveGrab runs the button names and the control contract; the layout
	// checks the card scenes call beside it run on every row of these scenes,
	// the whole-table ones included.
	const auto checkRowLayout = [&](const QList<FilterCardRow*>& rows, const QString& name, const QString& state) {
		for (FilterCardRow* row : rows)
		{
			failures += assertNoHorizontalScrollBar(row, skinId, mode, name, state);
			failures += assertSpinBoxTextVisible(row, skinId, mode, name, state);
			failures += assertBodyInsideCard(row, skinId, mode, name, state);
			failures += assertEditorNotCut(row, skinId, mode, name, state);
			failures += assertButtonLabelsWhole(row, skinId, mode, name, state);
			failures += assertRowTitleWhole(row, skinId, mode, name, state);
		}
	};

	// Every gallery row as a row, in its normal state, from one table as the
	// card shots come from one table.
	{
		const QList<GalleryRow> galleryLines = galleryRows();
		QList<QString> lines;
		for (const GalleryRow& row : galleryLines)
			lines.append(row.line);
		RowScene scene;
		const QList<FilterCardRow*> rows = scene.buildRows(configPath, lines, nullptr, 0, FilterTable::ModernRows);
		if (rows.size() != galleryLines.size())
		{
			qWarning("SkinGallery: expected %lld rows in rows, got %lld (%s %s)",
				static_cast<long long>(galleryLines.size()), static_cast<long long>(rows.size()),
				qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			for (int i = 0; i < rows.size(); i++)
			{
				const QString name = QStringLiteral("rows-") + galleryLines[i].name;
				const QString state = QStringLiteral("normal");
				checkRowLayout({ rows[i] }, name, state);
				failures += saveGrab(rows[i], outDir, skinId, mode, name, state) ? 0 : 1;
			}
		}
	}

	// A short mixed document as one table: the spacing between rows of
	// different heights, a Copy row, and an If block whose scope gutter runs
	// beside rows. The outer condition is taken and the Else is not, injected
	// as the logic scene injects its facts.
	{
		RowScene scene;
		const QList<FilterCardRow*> rows = scene.buildRows(configPath, {
			QStringLiteral("Preamp: -6 dB"),
			QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71"),
			QStringLiteral("If: outputChannelCount >= 6"),
			QStringLiteral("Delay: 5 ms"),
			QStringLiteral("Else:"),
			QStringLiteral("Filter 2: ON HSC Fc 8000 Hz Gain -2.5 dB Q 0.71"),
			QStringLiteral("EndIf:"),
			QStringLiteral("Copy: SL=L SR=R")
		}, nullptr, 0, FilterTable::ModernRows);
		FilterTable* table = scene.table();
		if (table == nullptr)
		{
			qWarning("SkinGallery: rows table scene has no table (%s %s)", qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			ConfigLoadTraceEntry taken;
			taken.line = 3;
			taken.kind = ConfigLoadTraceEntry::Kind::Condition;
			taken.result = ConfigLoadTraceEntry::Result::True;
			taken.active = true;
			ConfigLoadTraceEntry dead;
			dead.line = 5;
			dead.kind = ConfigLoadTraceEntry::Kind::ElseBranch;
			dead.result = ConfigLoadTraceEntry::Result::NotEvaluated;
			ConfigLoadTraceEntry skipped;
			skipped.line = 6;
			skipped.kind = ConfigLoadTraceEntry::Kind::SkippedLine;
			skipped.result = ConfigLoadTraceEntry::Result::NotEvaluated;
			table->setLoadTraceFacts({ taken, dead, skipped });
			QApplication::processEvents();
			checkRowLayout(rows, QStringLiteral("rows-table"), QStringLiteral("normal"));
			failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("rows-table"), QStringLiteral("normal")) ? 0 : 1;
		}
	}

	// The narrowest lines a row has to hold: the ten seats and the add field
	// of a Channel line on an 8-channel device with one virtual channel (ALL,
	// the eight speakers and VC, which the Copy line above it makes), a
	// Filter line indented under it (its editor loses the indent and the room
	// of two channel badges), and the same seats with ALL written. A card
	// has room for them; a row's editor is some 240 px narrower. Without the
	// virtual channel the line has nine seats and fits in every skin.
	{
		auto surround = std::make_shared<GalleryAPOInfo>(L"Speakers", L"Example Audio 7.1", false, true, 8, 0x63F);
		RowScene scene;
		const QList<FilterCardRow*> rows = scene.buildRows(configPath, {
			QStringLiteral("Copy: VC=0.5*L+0.5*R"),
			QStringLiteral("Channel: L R"),
			QStringLiteral("Filter 1: ON PK Fc 4000 Hz Gain -3 dB Q 4.5"),
			QStringLiteral("Channel: all")
		}, surround, 0x63F, FilterTable::ModernRows);
		FilterTable* table = scene.table();
		if (table == nullptr || rows.size() != 4)
		{
			qWarning("SkinGallery: rows channels8 scene could not build its table (%s %s)", qPrintable(skinId), qPrintable(mode));
			failures++;
		}
		else
		{
			QApplication::processEvents();
			checkRowLayout(rows, QStringLiteral("rows-channels8"), QStringLiteral("normal"));
			failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("rows-channels8"), QStringLiteral("normal")) ? 0 : 1;
		}
	}

	// The row's own states, each on the middle line of a three-line table, so
	// the picture shows whether the neighbours cover a side of the subject's
	// frame and where a drop lands between two rows.
	const QString filterLine = QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71");
	const auto stateScene = [&](const QString& state, const QString& subject,
		const std::function<void(QScrollArea&, FilterTable*, const QList<FilterCardRow*>&)>& stage) {
		RowScene scene(QSize(960, 400));
		const QList<FilterCardRow*> rows = scene.buildRows(configPath,
			{ QStringLiteral("Preamp: -3 dB"), subject, QStringLiteral("Delay: 5 ms") }, nullptr, 0, FilterTable::ModernRows);
		FilterTable* table = scene.table();
		if (table == nullptr || rows.size() != 3 || table->documentItems().size() != 3)
		{
			qWarning("SkinGallery: rows state %s could not build its table (%s %s)", qPrintable(state),
				qPrintable(skinId), qPrintable(mode));
			failures++;
			return;
		}
		stage(scene.scrollArea(), table, rows);
		QApplication::processEvents();
		checkRowLayout(rows, QStringLiteral("rows-states"), state);
		failures += saveGrab(table, outDir, skinId, mode, QStringLiteral("rows-states"), state) ? 0 : 1;
	};
	// Selected and current, the result of a click on the row.
	stateScene(QStringLiteral("selected"), filterLine, [](QScrollArea&, FilterTable* table, const QList<FilterCardRow*>&) {
		table->selectOnlyFromCard(table->documentItems().at(1));
	});
	// The keyboard inside the row: a control of its editor holds the focus,
	// and the list's focus marker moves to the row without selecting it (the
	// path a Tab into the row takes).
	stateScene(QStringLiteral("focused"), filterLine, [](QScrollArea& scrollArea, FilterTable* table,
		const QList<FilterCardRow*>& rows) {
		scrollArea.activateWindow();
		QApplication::processEvents();
		if (QComboBox* control = rows[1]->findChild<QComboBox*>())
			control->setFocus(Qt::TabFocusReason);
		table->focusFromCard(table->documentItems().at(1));
	});
	stateScene(QStringLiteral("hover"), filterLine, [](QScrollArea&, FilterTable*, const QList<FilterCardRow*>& rows) {
		setHoverEquivalent(rows[1], true);
	});
	// A Filter line switched off: the product comments the line out.
	stateScene(QStringLiteral("poweredoff"), QStringLiteral("# ") + filterLine,
		[](QScrollArea&, FilterTable*, const QList<FilterCardRow*>&) {});
	// A comment line of the user's own: the note, which has no power switch.
	stateScene(QStringLiteral("comment"), QStringLiteral("# Living room preset - tuned by ear"),
		[](QScrollArea&, FilterTable*, const QList<FilterCardRow*>&) {});
	// A line whose filter could not be set up, injected as the setuperror
	// scene injects it.
	stateScene(QStringLiteral("loaderror"), QStringLiteral("VSTPlugin: Library missing.dll"),
		[](QScrollArea&, FilterTable* table, const QList<FilterCardRow*>&) {
			ConfigLoadTraceEntry setupError;
			setupError.line = 2;
			setupError.kind = ConfigLoadTraceEntry::Kind::SetupError;
			setupError.error = true;
			setupError.text = L"could not be set up (test), so the configuration was not applied";
			table->setLoadTraceFacts({ setupError });
		});
	// A line dragged over the table, held over the upper half of the middle
	// row: the table shows where it would land. Synthetic drag events, no
	// pointer; the table reads the data only while it handles them.
	stateScene(QStringLiteral("drop"), filterLine, [](QScrollArea&, FilterTable* table, const QList<FilterCardRow*>& rows) {
		// The main window opens the table to drops (MainWindow.Device.cpp);
		// without it Qt hands the drag events to the parent.
		table->setAcceptDrops(true);
		QMimeData mime;
		mime.setText(QStringLiteral("Delay: 1 ms"));
		const QPointF at(rows[1]->mapTo(table, QPoint(rows[1]->width() / 2, rows[1]->height() / 4)));
		QDragEnterEvent enter(at, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(table, &enter);
		QDragMoveEvent move(at, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(table, &move);
	});
}

// View > Interface as MainWindow::setupRedesignActions builds it, rebuilt
// here the way the other menu scenes rebuild theirs: the two checkable
// parents with their submenus (Modern rows current), Legacy editor, Dark
// theme and the entries after it. The skin names come from the main window's
// own table. The checked entry of the open submenu is the first skin that
// draws rows, so every skin shows how its sheet draws a checked entry with
// its shortcut text there.
void renderInterfaceMenuScene(SkinRenderContext& ctx)
{
	QMenu menu;
	menu.setObjectName(QStringLiteral("GalleryMenu"));
	QMenu* cards = menu.addMenu(QStringLiteral("Modern cards"));
	QMenu* rows = menu.addMenu(QStringLiteral("Modern rows"));
	for (QMenu* submenu : { cards, rows })
	{
		submenu->setObjectName(QStringLiteral("GalleryMenu"));
		submenu->menuAction()->setCheckable(true);
	}
	rows->menuAction()->setChecked(true);
	const QStringList ids = SkinThemeData::ids();
	bool rowChecked = false;
	for (int i = 0; i < ids.size(); i++)
	{
		const QString name = MainWindow::interfaceSkinName(ids[i]);
		cards->addAction(name)->setCheckable(true);
		if (!SkinManager::instance()->skinSupportsRows(ids[i]))
			continue;
		// The current presentation's entries show the skin shortcut after a
		// tab (MainWindow::syncInterfaceMenu).
		QAction* row = rows->addAction(name + QLatin1Char('\t')
			+ QKeySequence(QStringLiteral("Ctrl+Alt+%1").arg(i + 1)).toString(QKeySequence::NativeText));
		row->setCheckable(true);
		row->setChecked(!rowChecked);
		rowChecked = true;
	}
	menu.addAction(QStringLiteral("Legacy editor"))->setCheckable(true);
	menu.addSeparator();
	QAction* darkTheme = menu.addAction(QStringLiteral("Dark theme"));
	darkTheme->setCheckable(true);
	darkTheme->setChecked(SkinManager::instance()->isDark());
	darkTheme->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+D")));
	menu.addSeparator();
	menu.addMenu(QStringLiteral("Knob gain range"));
	QAction* fullscreen = menu.addAction(QStringLiteral("Fullscreen graph"));
	fullscreen->setCheckable(true);
	fullscreen->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+F")));
	menu.addSeparator();
	menu.addAction(QStringLiteral("Native title bar"))->setCheckable(true);
	menu.addAction(QStringLiteral("Windows file dialog"))->setCheckable(true);

	menu.popup(QPoint(0, 0));
	QApplication::processEvents();
	ctx.failures += saveGrab(&menu, ctx.outDir, ctx.skinId, ctx.mode, QStringLiteral("interfacemenu"),
		QStringLiteral("open")) ? 0 : 1;

	// The submenu opens the way the keyboard opens it (Right on the active
	// parent), so Qt places it. The entry the keyboard lands on is released
	// again, so the checked entry is drawn at rest.
	menu.setActiveAction(rows->menuAction());
	QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
	QApplication::sendEvent(&menu, &right);
	QApplication::processEvents();
	if (!rows->isVisible())
	{
		qWarning("SkinGallery: the Modern rows submenu did not open (%s %s)", qPrintable(ctx.skinId),
			qPrintable(ctx.mode));
		ctx.failures++;
		menu.hide();
		return;
	}
	rows->setActiveAction(nullptr);
	QApplication::processEvents();
	ctx.failures += saveWindowsGrab({ &menu, rows }, ctx.outDir, ctx.skinId, ctx.mode, QStringLiteral("interfacemenu"),
		QStringLiteral("submenu")) ? 0 : 1;
	rows->hide();
	menu.hide();
	QApplication::processEvents();
}

// The main window's top (title bar, menu bar, toolbar) on a QMainWindow laid
// out as MainWindow lays itself out, painting its edge with the main
// window's own call (WindowOutline::paint).
class OutlinedWindowReplica : public QMainWindow
{
public:
	using QMainWindow::QMainWindow;
	bool outlined = false;
	bool active = true;

protected:
	void paintEvent(QPaintEvent* event) override
	{
		QMainWindow::paintEvent(event);
		if (outlined)
			WindowOutline::paint(this, active);
	}
};

// A plain window behind the Editor, in the colours File Explorer has in
// the same Windows finish: a white or near-black surface with a few rows of
// grey placeholder names. It has no edge of its own, as the window it
// stands for has none where the Editor overlaps it.
class NeighbourWindowReplica : public QWidget
{
public:
	explicit NeighbourWindowReplica(bool dark)
		: dark(dark)
	{
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.fillRect(rect(), dark ? QColor(0x19, 0x19, 0x19) : QColor(0xff, 0xff, 0xff));
		const QColor name = dark ? QColor(0x4a, 0x4a, 0x4a) : QColor(0xd6, 0xd6, 0xd6);
		for (int y = 24, row = 0; y + 8 < height(); y += 26, row++)
		{
			painter.fillRect(24, y, 160 + (row * 37) % 120, 8, name);
			painter.fillRect(width() - 220, y, 96, 8, name);
		}
	}

private:
	bool dark;
};

// The edge the main window draws where Windows 10 draws none
// (MainWindow::outlinesWindow), judged where it matters: the Editor in
// front of a window of the same finish, the way it stands over File
// Explorer. The window has margin on all four sides, so every edge meets
// the window behind it. The offscreen platform has no compositor, so the
// shadow Windows draws around the real window is not in the picture.
void renderWindowEdgeScene(SkinRenderContext& ctx)
{
	struct EdgeState
	{
		QString name;
		bool outlined = false;
		bool active = false;
	};
	const EdgeState states[] = {
		{ QStringLiteral("active"), true, true },
		{ QStringLiteral("inactive"), true, false },
		{ QStringLiteral("noedge"), false, true },
	};
	for (const EdgeState& state : states)
	{
		NeighbourWindowReplica neighbour(ctx.mode == QStringLiteral("dark"));
		neighbour.resize(1180, 600);
		OutlinedWindowReplica* window = new OutlinedWindowReplica(&neighbour);
		// QMainWindow makes itself a window of its own; this one stands
		// inside the neighbour's picture.
		window->setWindowFlags(Qt::Widget);
		window->outlined = state.outlined;
		window->active = state.active;
		const int edge = state.outlined ? 1 : 0;
		window->setContentsMargins(edge, edge, edge, edge);
		window->setWindowTitle(QStringLiteral("Equalizer APO Configuration Editor"));

		// The title strip and the menu bar share the menu-widget slot, as in
		// MainWindow::setupWindowChrome.
		QWidget* chromeHost = new QWidget(window);
		chromeHost->setObjectName(QStringLiteral("WindowChromeHost"));
		chromeHost->setAttribute(Qt::WA_StyledBackground, true);
		QVBoxLayout* chromeLayout = new QVBoxLayout(chromeHost);
		chromeLayout->setContentsMargins(0, 0, 0, 0);
		chromeLayout->setSpacing(0);
		chromeLayout->addWidget(new TitleBar(window, chromeHost));
		QMenuBar* menuBar = new QMenuBar(chromeHost);
		menuBar->addMenu(QStringLiteral("File"));
		menuBar->addMenu(QStringLiteral("Edit"));
		menuBar->addMenu(QStringLiteral("View"));
		menuBar->addMenu(QStringLiteral("Settings"));
		menuBar->addMenu(QStringLiteral("Troubleshooting"));
		chromeLayout->addWidget(menuBar);
		window->setMenuWidget(chromeHost);
		window->addToolBar(buildToolbarReplica(nullptr));
		window->setCentralWidget(new QWidget(window));
		window->setGeometry(100, 56, 980, 488);
		window->show();

		neighbour.show();
		QApplication::processEvents();
		ctx.failures += saveGrab(&neighbour, ctx.outDir, ctx.skinId, ctx.mode, QStringLiteral("windowedge"),
			state.name) ? 0 : 1;
	}
}

void renderTabBarScene(SkinRenderContext& ctx)
{
	const QString states[] = { QStringLiteral("normal"), QStringLiteral("closehover") };
	for (const QString& state : states)
	{
		QMainWindow window;
		QTabWidget* tabs = buildDocumentTabsReplica(&window);
		window.setCentralWidget(tabs);
		window.resize(560, 96);
		window.show();
		QApplication::processEvents();
		if (state == QStringLiteral("normal"))
		{
			ctx.failures += checkTabCloseInsideTabs(tabs, "SkinGallery",
				QStringLiteral("%1/%2").arg(ctx.skinId, ctx.mode));
		}
		else
		{
			QTabBar* bar = tabs->tabBar();
			const QTabBar::ButtonPosition side = static_cast<QTabBar::ButtonPosition>(
				bar->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr, bar));
			if (QWidget* button = bar->tabButton(bar->currentIndex(), side))
				setHoverEquivalent(button, true);
		}
		ctx.failures += saveGrab(&window, ctx.outDir, ctx.skinId, ctx.mode, QStringLiteral("tabbar"), state) ? 0 : 1;
	}
}

// Impulse responses at another sample rate than the device: the 44100 Hz
// fixtures (writeConvolutionRateFixtures) on a stereo 48000 Hz endpoint, as
// cards and, for a skin that draws Modern rows, as rows.
void renderConvolutionRateScenes(SkinRenderContext& ctx)
{
	const QList<QString> lines = {
		QStringLiteral("Convolution: rate44k_late.wav"),
		QStringLiteral("Convolution: rate44k_burst.wav"),
		QStringLiteral("MultiConvolution: L=0 R=1 rate44k_burst.wav") };
	const QStringList states = { QStringLiteral("centred"), QStringLiteral("padded"),
		QStringLiteral("multipadded") };
	const auto render = [&](FilterTable::RenderMode renderMode, const QString& name) {
		auto stereo = std::make_shared<GalleryAPOInfo>(L"Speakers", L"Example Audio", false, true, 2, 0x3);
		RowScene scene;
		const QList<FilterCardRow*> rows = scene.buildRows(ctx.configPath, lines, stereo, 0x3, renderMode);
		if (rows.size() != lines.size())
		{
			qWarning("SkinGallery: %s scene expected %lld rows, got %lld (%s %s)", qPrintable(name),
				static_cast<long long>(lines.size()), static_cast<long long>(rows.size()),
				qPrintable(ctx.skinId), qPrintable(ctx.mode));
			ctx.failures++;
			return;
		}
		for (int i = 0; i < rows.size(); i++)
		{
			ctx.failures += assertNoHorizontalScrollBar(rows[i], ctx.skinId, ctx.mode, name, states[i]);
			ctx.failures += assertBodyInsideCard(rows[i], ctx.skinId, ctx.mode, name, states[i]);
			ctx.failures += saveGrab(rows[i], ctx.outDir, ctx.skinId, ctx.mode, name, states[i]) ? 0 : 1;
		}
	};
	render(FilterTable::ModernCards, QStringLiteral("convrate"));
	if (SkinManager::instance()->supportsRowMode())
		render(FilterTable::ModernRows, QStringLiteral("rows-convrate"));
}

int renderSkin(const QDir& outDir, const QString& skinId, const QString& configPath, bool dark)
{
	SkinManager::instance()->applySkin(skinId, dark);
	if (SkinManager::instance()->currentSkinId() != skinId)
	{
		// Skins::byId silently falls back to studio for unknown ids; a typo in
		// --skin-gallery-skins must fail loudly instead of producing duplicate
		// studio shots under a wrong name.
		qWarning("SkinGallery: unknown skin id '%s'", qPrintable(skinId));
		return 1;
	}

	const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
	SkinRenderContext ctx{ outDir, skinId, mode, configPath };
	// The review probe renders only the spec's documents; the registered
	// scenes are not rendered, so the run's missing-output checks report
	// them and the exit status is non-zero by design.
	if (qEnvironmentVariableIsSet("EAPO_GALLERY_PROBE"))
	{
		renderProbeScenes(ctx);
		return ctx.failures;
	}
	ctx.failures += renderStates(outDir, skinId, mode, configPath, galleryRows(), false);
	ctx.failures += renderStates(outDir, skinId, mode, configPath, galleryRows(), true);

	renderPickerScenes(ctx);
	renderRoutingDialogScenes(ctx);
	renderChromeScenes(ctx);
	renderInsertionScenes(ctx);
	renderToastScenes(ctx);
	renderFormControlsScene(ctx);
	renderFileDialogScene(ctx);
	renderGraphScenes(ctx);
	renderCopyFoldScene(ctx);
	renderMultiConvFoldScene(ctx);
	renderRoutingSectionScene(ctx);
	renderTableScenes(ctx);
	renderVelvetScenes(ctx);
	ctx.failures += renderReferenceCheckingScenes(outDir, skinId, mode, configPath);
	renderFocusScenes(ctx);
	// Scenes registered after the ones above, so adding them changes none of
	// the earlier captures.
	renderRowScenes(ctx);
	renderInterfaceMenuScene(ctx);
	renderWindowEdgeScene(ctx);
	renderTabBarScene(ctx);
	renderConvolutionRateScenes(ctx);
	// Keyboard focus lights a cap's outline on four sides, where the skin
	// promises closed outlines (writes no capture); a skin that draws rows
	// passes the same test once more in rows.
	ctx.failures += checkFocusLightsOutlines(configPath, skinId, mode);
	if (SkinManager::instance()->supportsRowMode())
		ctx.failures += checkFocusLightsOutlines(configPath, skinId, mode, FilterTable::ModernRows);
	return ctx.failures;
}
}

namespace SkinGallery
{
// Heritage (legacy rows) verification: the mode is a single unskinned
// presentation, so instead of the per-skin per-row matrix it renders two
// whole-table dumps (active and commented rows) for eyeball regression checks.
// Triggered by EAPO_GALLERY_LEGACY=1, used by the local runner scripts.
int renderHeritage(const QDir& outDir, const QString& configPath)
{
	SkinManager::instance()->applyHeritage();

	int failures = 0;
	for (int commented = 0; commented <= 1; commented++)
	{
		QList<QString> lines;
		for (const GalleryRow& row : galleryRows())
			lines.append(commented ? QStringLiteral("# ") + row.line : row.line);

		RowScene scene;
		scene.buildRows(configPath, lines);
		scene.scrollArea().show();
		QCoreApplication::processEvents();

		QPixmap dump = scene.scrollArea().widget()->grab();
		const QString fileName = outDir.filePath(QStringLiteral("heritage_%1.png")
				.arg(commented ? QStringLiteral("disabled") : QStringLiteral("normal")));
		if (dump.isNull() || !dump.save(fileName))
		{
			qWarning("SkinGallery: could not write %s", qPrintable(fileName));
			failures++;
		}
	}
	return failures;
}

int run(const QStringList& arguments)
{
	const int flagIndex = arguments.indexOf(QStringLiteral("--skin-gallery"));
	if (flagIndex < 0 || flagIndex + 1 >= arguments.size())
	{
		qWarning("Usage: Editor --skin-gallery <outDir> [--skin-gallery-skins id,id,...] [--list-mode cards|rows]");
		return 2;
	}
	GateVerdict verdict("SkinGallery");

	QDir outDir(arguments.at(flagIndex + 1));
	if (!outDir.mkpath(QStringLiteral(".")))
	{
		verdict.fail(QStringLiteral("cannot create output directory %1").arg(outDir.absolutePath()));
		return verdict.finish();
	}

	QStringList skinIds;
	const int skinsIndex = arguments.indexOf(QStringLiteral("--skin-gallery-skins"));
	if (skinsIndex >= 0 && skinsIndex + 1 < arguments.size())
	{
		skinIds = arguments.at(skinsIndex + 1).split(QLatin1Char(','), Qt::SkipEmptyParts);
	}
	else
	{
		for (ISkin* skin : Skins::all())
			skinIds.append(skin->id());
	}

	// The gallery renders untranslated English by default (deterministic
	// output for the pixel gates). EAPO_GALLERY_LANG installs a shipped
	// catalog instead, for judging translated typography - the type-scale
	// round asked how the Korean strings read under the new sizes.
	const QByteArray galleryLang = qgetenv("EAPO_GALLERY_LANG").trimmed();
	if (!galleryLang.isEmpty())
	{
		QTranslator* translator = new QTranslator(qApp);
		if (translator->load(QStringLiteral(":/translations/Editor_") + QString::fromLatin1(galleryLang)))
			QCoreApplication::installTranslator(translator);
		else
			qWarning("SkinGallery: no catalog for EAPO_GALLERY_LANG=%s", galleryLang.constData());
	}

	// The reference cards probe target files; the gallery provides synthetic
	// ones and installs its policy so the cards skip the audio-service ACL
	// probe, which has no meaningful answer for freshly written scratch files.
	installGalleryFileReferencePolicy();
	QDir fixtureRoot = galleryFixtureRoot();
	if (fixtureRoot.exists() && !fixtureRoot.removeRecursively())
	{
		verdict.fail(QStringLiteral("cannot clear the fixture directory %1").arg(fixtureRoot.absolutePath()));
		return verdict.finish();
	}
	const QString configPath = fixtureRoot.mkpath(QStringLiteral(".")) ? buildReferenceFiles(fixtureRoot) : QString();
	if (configPath.isEmpty())
	{
		verdict.fail(QStringLiteral("cannot write reference target files under %1").arg(fixtureRoot.absolutePath()));
		return verdict.finish();
	}

	if (qEnvironmentVariableIsSet("EAPO_GALLERY_LEGACY"))
	{
		// Heritage mode is skin-independent; render its two dumps and return
		// through main's shared worker shutdown.
		verdict.add(renderHeritage(outDir, configPath));
		return verdict.finish();
	}
	for (const QString& skinId : skinIds)
	{
		verdict.add(renderSkin(outDir, skinId.trimmed(), configPath, true));
		verdict.add(renderSkin(outDir, skinId.trimmed(), configPath, false));
	}
	// The rack reference cards' labels print whole whenever the label strip
	// got the width they asked for.
	for (const QString& skinId : skinIds)
	{
		if (skinId.trimmed() == QStringLiteral("rack"))
			verdict.add(checkEngravedLabelFit());
	}
	// Tooltips wear the skin's type, not the system message font.
	verdict.add(checkTooltipFaces(skinIds));

	// Self-check the shot count so a silently dropped skin, row or state fails
	// the run even when every attempted grab succeeded. galleryRows() drives the
	// row term, so adding a gallery row updates this expectation automatically
	// and no external (build.yml) count needs to be touched.
	// A skin that draws rows adds rowScenarios() in both modes.
	const int extraShots = fixedScenarioShotCount();
	const int perSkinMode = static_cast<int>(galleryRows().size()) * kStatesPerRow + extraShots;
	const int rowShots = rowScenarioShotCount();
	int rowSkins = 0;
	for (const QString& skinId : skinIds)
		rowSkins += SkinManager::instance()->skinSupportsRows(skinId.trimmed()) ? 1 : 0;
	const int expected = static_cast<int>(skinIds.size()) * 2 * perSkinMode + rowSkins * 2 * rowShots;
	const int actual = static_cast<int>(outDir.entryList(QStringList{QStringLiteral("*.png")}, QDir::Files).size());
	if (actual != expected)
	{
		qWarning("SkinGallery: expected %d shots (%d skins x 2 modes x (%d rows x %d + %d extras) + %d row skins x 2 modes x %d), wrote %d",
			expected, static_cast<int>(skinIds.size()), static_cast<int>(galleryRows().size()), kStatesPerRow, extraShots,
			rowSkins, rowShots, actual);
		verdict.add(1);
	}
	for (const QString& skinId : skinIds)
	{
		QList<GalleryScenario> scenarios = galleryScenarios();
		if (SkinManager::instance()->skinSupportsRows(skinId.trimmed()))
			scenarios.append(rowScenarios());
		for (const QString& mode : { QStringLiteral("dark"), QStringLiteral("light") })
		{
			for (const GalleryScenario& scenario : scenarios)
			{
				for (const QString& state : scenario.states)
				{
					const QString fileName = QStringLiteral("%1_%2_%3_%4.png")
						.arg(skinId.trimmed(), mode, scenario.id, state);
					if (!outDir.exists(fileName))
					{
						qWarning("SkinGallery: registered scenario output is missing: %s",
							qPrintable(fileName));
						verdict.add(1);
					}
				}
			}
		}
	}

	// The scenes this gallery knows to differ between two runs of the same
	// build, one "<file name>: <reason>" per line, so a pixel comparison
	// (tools/Compare-SkinGallery.ps1) can tell known noise from a regression.
	// The list is written even when empty: its presence says it was checked.
	{
		QFile list(outDir.filePath(QStringLiteral("nondeterministic.txt")));
		if (!list.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
		{
			qWarning("SkinGallery: could not write nondeterministic.txt");
			verdict.add(1);
		}
		else if (!skinIds.isEmpty())
		{
			// renderSkin() renders dark first, so the first skin's dark dialog is
			// the first QFileDialog the process opens.
			list.write(QStringLiteral("%1_dark_filedialog_normal.png: the first file dialog a run opens "
				"loads the fixture directory asynchronously, so on a busy machine it is sometimes "
				"grabbed with its Back button enabled or before the file rows arrive\n")
				.arg(skinIds.first().trimmed()).toUtf8());
			// Seen only in full runs while the machine was busy: the slope combo
			// boxes of the expanded routing dialog differ by a few pixels.
			bool rackRendered = false;
			for (const QString& id : skinIds)
				rackRendered = rackRendered || id.trimmed() == QStringLiteral("rack");
			if (rackRendered)
			{
				for (const QString& mode : { QStringLiteral("dark"), QStringLiteral("light") })
					list.write(QStringLiteral("rack_%1_srdialog_expanded.png: the slope combo boxes of "
						"the expanded routing dialog sometimes differ by a few pixels when the machine "
						"is busy\n").arg(mode).toUtf8());
			}
		}
	}

	// --skin-gallery is a headless one-shot: by this point every screenshot has
	// been rendered and flushed to disk. Return the verdict so main can stop the
	// shared background workers before static destruction (audit #467 TD-33).
	return verdict.finish();
}
}
