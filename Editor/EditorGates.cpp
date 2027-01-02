/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorGates.h"

#include "EditorGateArguments.h"

#include <cstdio>
#include <share.h>
#include <string>
#include <utility>

#include <QByteArray>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>

#include "Editor/MainWindow.h"
#include "Editor/SkinManager.h"
#include "Editor/SkinGallery.h"
#include "Editor/diagnostics/FrameHitTestProbe.h"
#include "Editor/diagnostics/SkinSwitchStorm.h"
#include "Editor/gallery/GateHarness.h"
#include "services/diagnostics/CrashHandler.h"
#include "Editor/import/LegacyMigration.h"
#include "Editor/skins/SkinThemeData.h"
#include "services/logging/Logging.h"
#include "services/settings/EditorSettings.h"

namespace
{
std::optional<EditorSettings::ListMode> activeListMode;
std::optional<QString> activeWindowSkin;
bool windowSkinAsked = false;
// Skins this run built a list for: the ones that drew rows, and the ones that
// fell back to cards because they have no rows.
QSet<QString> rowSkins;
QSet<QString> fallbackSkins;

const char kUsage[] = "Usage: Editor <headless-check> [--list-mode <cards|rows>] [--window-skin <id>]";

// The value of a "--name value" or "--name=value" option; engaged when the
// option is present, empty when its value is missing.
std::optional<QString> optionWord(const QStringList& arguments, const QString& name)
{
	for (int i = 1; i < arguments.size(); i++)
	{
		if (arguments[i] == name)
			return arguments.value(i + 1);
		if (arguments[i].startsWith(name + QLatin1Char('=')))
			return arguments[i].mid(name.size() + 1);
	}
	return std::nullopt;
}

QString sortedList(const QSet<QString>& ids)
{
	QStringList list(ids.begin(), ids.end());
	list.sort();
	return list.join(QStringLiteral(", "));
}

// What the run's options came to, on top of the check's own verdict. Rows
// that no skin drew and a window skin that no window took both mean the run
// did not test what its command line says, so neither may exit 0.
int listModeVerdict(int code)
{
	if (activeWindowSkin.has_value() && !windowSkinAsked)
	{
		qWarning("ListMode: FAIL --window-skin %s was given, and this check opens no Editor window that takes it",
			qPrintable(*activeWindowSkin));
		code = code != 0 ? code : 1;
	}
	if (activeListMode != EditorSettings::ListMode::Rows)
		return code;
	qWarning("ListMode: rows in %s; cards in %s",
		rowSkins.isEmpty() ? "no skin" : qPrintable(sortedList(rowSkins)),
		fallbackSkins.isEmpty() ? "no skin" : qPrintable(sortedList(fallbackSkins)));
	if (rowSkins.isEmpty())
	{
		qWarning("ListMode: FAIL rows were requested, and no skin of this run drew them");
		code = code != 0 ? code : 1;
	}
	return code;
}

FILE* openHeadlessLog()
{
	const QString requestedPath = qEnvironmentVariable("EAPO_GATE_LOG");
	FILE* stream = nullptr;
	if (!requestedPath.isEmpty())
	{
		const std::wstring path = requestedPath.toStdWString();
		stream = _wfsopen(path.c_str(), L"wt, ccs=UTF-8", _SH_DENYWR);
	}
	if (stream == nullptr)
		stream = _wfsopen(L"NUL", L"wt, ccs=UTF-8", _SH_DENYWR);
	return stream;
}

void redirectHeadlessLog()
{
	// A list-rebuild gate can emit thousands of lines. Keep one stream for the
	// process so gates neither reopen Editor.log per line nor write user data.
	static FILE* stream = openHeadlessLog();
	if (stream != nullptr)
		Logging::useStream(stream, true, false, false);
	else
		Logging::useFile(L"NUL", true, false, false);
}

enum class Stage
{
	Headless,
	Armed
};

using HeadlessRunner = int (*)(const QStringList& arguments);
using ArmRunner = void (*)(MainWindow& window, const QCommandLineParser& parser);

struct GateEntry
{
	const char* flag;
	Stage stage;
	const char* valueName;
	bool testWindow;
	HeadlessRunner runHeadless;
	ArmRunner arm;
};

int runInterfaceMenuTest(const QStringList&)
{
	return SkinGallery::runInterfaceMenuTest();
}

int runScrollBench(const QStringList&)
{
	return SkinGallery::runScrollBench();
}

int runPowerToggleTest(const QStringList&)
{
	return SkinGallery::runPowerToggleTest();
}

int runRoutingEditTest(const QStringList&)
{
	return SkinGallery::runRoutingEditTest();
}

int runCloseSaveTest(const QStringList&)
{
	return SkinGallery::runCloseSaveTest();
}

int runCloseSaveSweep(const QStringList& arguments)
{
	return SkinGallery::runCloseSaveSweep(arguments);
}

int runVstUntouchedTest(const QStringList&)
{
	return SkinGallery::runVstUntouchedTest();
}

int runVstSelfTest(const QStringList&)
{
	// Every part always runs so one log shows every loss at once.
	const int roundTrip = SkinGallery::runVstRoundTripSelfTest();
	const int fill = SkinGallery::runVstFillSelfTest();
	const int upmixerStart = SkinGallery::runVstUpmixerStartSelfTest();
	return (roundTrip != 0 || fill != 0 || upmixerStart != 0) ? 1 : 0;
}

int runSkinGallery(const QStringList& arguments)
{
	return SkinGallery::run(arguments);
}

int runKnobSpecimen(const QStringList& arguments)
{
	return SkinGallery::runKnobSpecimen(arguments);
}

int runAnalysisPointerTest(const QStringList& arguments)
{
	return SkinGallery::runAnalysisPointerTest(arguments);
}

// Headless live skin-switch robustness gate (crash + slowness), with the
// offscreen contract of the gallery.
int runSkinSwitchTest(const QStringList& arguments)
{
	return SkinGallery::runSwitchTest(arguments);
}

// Headless card drag-move latency gate (the internal-drag commit path).
int runCardMoveTest(const QStringList& arguments)
{
	return SkinGallery::runCardMoveTest(arguments);
}

// Headless card pointer-selection gate. This exercises both ordinary header
// selection and clicks consumed by an editor control inside a card, then
// compares the model with the card chrome's live state.
int runCardSelectionTest(const QStringList& arguments)
{
	return SkinGallery::runCardSelectionTest(arguments);
}

// Read-only report of what the install hook's config migration would do on
// this machine (classification + manifest); writes nothing.
int runMigrationDryRun(const QStringList&)
{
	return EqAPO::Import::LegacyMigration::dryRun();
}

// Diagnostic self-test: crash deliberately so a field machine can verify
// that the crash handler leaves a dump + report under
// %LOCALAPPDATA%\EqualizerAPO\logs\crash.
int runCrashSelfTest(const QStringList&)
{
	CrashHandler::setBreadcrumb(L"selftest-crash");
	volatile int* fault = nullptr;
	// cppcheck-suppress nullPointer ; the dereference is the whole point of the self-test
	*fault = 1; // intentional access violation
	return 1;
}

// The harness's negative control: a check that must fail. It records one
// failure and returns its verdict's exit code, so a harness that stops
// counting failures, printing the closing line or returning 1 for FAIL
// shows here as an exit 0 (audit #566 TD-38).
int runHarnessNegativeControl(const QStringList&)
{
	SkinGalleryDetail::GateVerdict verdict("HarnessNegativeControl");
	verdict.add(1);
	return verdict.finish();
}

int listGates(const QStringList&)
{
	for (const QString& flag : EditorGates::flags())
	{
		const QByteArray bytes = flag.toUtf8();
		std::fprintf(stdout, "%s\n", bytes.constData());
	}
	std::fflush(stdout);
	return 0;
}

template<typename Function>
void deferArm(MainWindow& window, Function function)
{
	// Plugin-load must start measuring before main loads the positional file.
	// The other probes used to arm immediately after that load, so defer them to
	// the first event-loop turn while main keeps one table-driven arm call.
	QTimer::singleShot(0, &window, [function = std::move(function)]() {
		if (!function())
			QCoreApplication::exit(1);
	});
}

void armPluginLoad(MainWindow& window, const QCommandLineParser&)
{
	if (!SkinGallery::armPluginLoadProbe(window))
		QTimer::singleShot(0, &window, []() { QCoreApplication::exit(1); });
}

// Deterministic real-window regression probe for the analysis dock. It runs
// the same right/bottom layout path as the position combo, records the live
// widget geometry and optionally captures the composed surface. The probe
// itself lives in gallery/GalleryProbes.cpp (audit #275 B7); it arms timers
// that later exit the event loop with the verdict.
void armAnalysisLayout(MainWindow& window, const QCommandLineParser& parser)
{
	const QString screenshot = parser.value(QStringLiteral("analysis-layout-test"));
	deferArm(window, [&window, screenshot]() {
		return SkinGallery::armAnalysisLayoutProbe(window, screenshot);
	});
}

void armAnalysisLatency(MainWindow& window, const QCommandLineParser&)
{
	const QStringList arguments = QCoreApplication::arguments();
	deferArm(window, [&window, arguments]() {
		return SkinGallery::armAnalysisLatencyProbe(window, arguments);
	});
}

// Real-window probe for the custom frame's hit testing under a native child
// cascade (diagnostics/FrameHitTestProbe).
void armFrameHitTest(MainWindow& window, const QCommandLineParser&)
{
	deferArm(window, [&window]() { return FrameHitTestProbe::arm(window); });
}

void armAnalysisDock(MainWindow& window, const QCommandLineParser&)
{
	deferArm(window, [&window]() { return SkinGallery::armAnalysisDockProbe(window); });
}

void armSkinMetrics(MainWindow& window, const QCommandLineParser&)
{
	deferArm(window, [&window]() { return SkinGallery::armSkinMetricsProbe(window); });
}

// Whole-window captures per skin/mode (SkinGallery::armWindowShotProbe).
void armWindowShot(MainWindow& window, const QCommandLineParser&)
{
	const QStringList arguments = QCoreApplication::arguments();
	deferArm(window, [&window, arguments]() {
		return SkinGallery::armWindowShotProbe(window, arguments);
	});
}

// Real-window A/B probe for the panel preview feed. Pair it with
// EAPO_DISABLE_PANEL_FEED=1 for the control run.
void armVstPanelFeed(MainWindow& window, const QCommandLineParser& parser)
{
	const QString duration = parser.value(QStringLiteral("vst-panel-feed-test"));
	deferArm(window, [&window, duration]() {
		return SkinGallery::armVstPanelFeedProbe(window, duration);
	});
}

// Diagnostic switch storm (see diagnostics/SkinSwitchStorm).
void armSkinSwitchStorm(MainWindow& window, const QCommandLineParser&)
{
	deferArm(window, [&window]() {
		SkinSwitchStorm::run(window);
		return true;
	});
}

// EditorOffscreenTest.Tests.ps1 reads these literals.
static const GateEntry kGates[] = {
	{
		"--interface-menu-test",
		Stage::Headless,
		nullptr,
		false,
		runInterfaceMenuTest,
		nullptr
	},
	{
		"--scroll-bench",
		Stage::Headless,
		nullptr,
		false,
		runScrollBench,
		nullptr
	},
	{
		"--power-toggle-test",
		Stage::Headless,
		nullptr,
		false,
		runPowerToggleTest,
		nullptr
	},
	{
		"--routing-edit-test",
		Stage::Headless,
		nullptr,
		false,
		runRoutingEditTest,
		nullptr
	},
	{
		"--close-save-test",
		Stage::Headless,
		nullptr,
		false,
		runCloseSaveTest,
		nullptr
	},
	{
		"--close-save-sweep",
		Stage::Headless,
		"repeats",
		false,
		runCloseSaveSweep,
		nullptr
	},
	{
		"--vst-untouched-test",
		Stage::Headless,
		nullptr,
		false,
		runVstUntouchedTest,
		nullptr
	},
	{
		"--selftest-vst",
		Stage::Headless,
		nullptr,
		false,
		runVstSelfTest,
		nullptr
	},
	{
		"--skin-gallery",
		Stage::Headless,
		"outDir",
		false,
		runSkinGallery,
		nullptr
	},
	{
		"--list-mode",
		Stage::Headless,
		"cards|rows",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-skin",
		Stage::Headless,
		"id",
		false,
		nullptr,
		nullptr
	},
	{
		"--skin-gallery-skins",
		Stage::Headless,
		"ids",
		false,
		nullptr,
		nullptr
	},
	{
		"--knob-specimen",
		Stage::Headless,
		"outDir",
		false,
		runKnobSpecimen,
		nullptr
	},
	{
		"--knob-specimen-skins",
		Stage::Headless,
		"ids",
		false,
		nullptr,
		nullptr
	},
	{
		"--skin-switch-test",
		Stage::Headless,
		nullptr,
		false,
		runSkinSwitchTest,
		nullptr
	},
	{
		"--card-move-test",
		Stage::Headless,
		nullptr,
		false,
		runCardMoveTest,
		nullptr
	},
	{
		"--card-selection-test",
		Stage::Headless,
		"outDir",
		false,
		runCardSelectionTest,
		nullptr
	},
	{
		"--migration-dry-run",
		Stage::Headless,
		nullptr,
		false,
		runMigrationDryRun,
		nullptr
	},
	{
		"--selftest-crash",
		Stage::Headless,
		nullptr,
		false,
		runCrashSelfTest,
		nullptr
	},
	{
		"--list-gates",
		Stage::Headless,
		nullptr,
		false,
		listGates,
		nullptr
	},
	{
		"--harness-negative-control",
		Stage::Headless,
		nullptr,
		false,
		runHarnessNegativeControl,
		nullptr
	},
	{
		"--plugin-load-test",
		Stage::Armed,
		nullptr,
		true,
		nullptr,
		armPluginLoad
	},
	{
		"--analysis-pointer-test",
		Stage::Headless,
		"outDir",
		false,
		runAnalysisPointerTest,
		nullptr
	},
	{
		"--analysis-layout-test",
		Stage::Armed,
		"screenshot",
		true,
		nullptr,
		armAnalysisLayout
	},
	{
		"--analysis-dock-test",
		Stage::Armed,
		nullptr,
		true,
		nullptr,
		armAnalysisDock
	},
	{
		"--analysis-latency-test",
		Stage::Armed,
		"iterations",
		true,
		nullptr,
		armAnalysisLatency
	},
	{
		"--analysis-latency-device",
		Stage::Armed,
		"substring",
		false,
		nullptr,
		nullptr
	},
	{
		"--frame-hittest-test",
		Stage::Armed,
		nullptr,
		true,
		nullptr,
		armFrameHitTest
	},
	// Every real-window probe uses the test window, never saved user state (audit #467 TD-79).
	{
		"--skin-metrics-probe",
		Stage::Armed,
		nullptr,
		true,
		nullptr,
		armSkinMetrics
	},
	{
		"--window-shot",
		Stage::Armed,
		"outDir",
		true,
		nullptr,
		armWindowShot
	},
	// The window-shot sub-options are entries so the parser accepts them.
	{
		"--window-shot-skins",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-modes",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-dock",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-width",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-height",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-dock-size",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--window-shot-select",
		Stage::Armed,
		"value",
		false,
		nullptr,
		nullptr
	},
	{
		"--vst-panel-feed-test",
		Stage::Armed,
		"durationMs",
		true,
		nullptr,
		armVstPanelFeed
	},
	{
		"--skin-switch-storm",
		Stage::Armed,
		nullptr,
		true,
		nullptr,
		armSkinSwitchStorm
	}
};

QString optionName(const GateEntry& entry)
{
	return QString::fromLatin1(entry.flag + 2);
}
}

std::optional<EditorSettings::ListMode> EditorGates::headlessListMode()
{
	return activeListMode;
}

std::optional<QString> EditorGates::headlessWindowSkin()
{
	windowSkinAsked = true;
	return activeWindowSkin;
}

void EditorGates::noteListModeSkin(const QString& skinId)
{
	if (activeListMode != EditorSettings::ListMode::Rows)
		return;
	if (SkinManager::instance()->skinSupportsRows(skinId))
	{
		rowSkins.insert(skinId);
		return;
	}
	if (!fallbackSkins.contains(skinId))
	{
		fallbackSkins.insert(skinId);
		qWarning("ListMode: %s does not support rows; using cards (not row coverage)", qPrintable(skinId));
	}
}

std::optional<int> EditorGates::runHeadless(const QStringList& arguments)
{
	EditorSettings::ListMode requestedMode = EditorSettings::ListMode::Cards;
	const std::optional<QString> modeWord = optionWord(arguments, QStringLiteral("--list-mode"));
	if (modeWord.has_value())
	{
		const auto mode = EditorSettings::listModeFromWord(*modeWord);
		if (!mode.has_value() || *mode == EditorSettings::ListMode::LegacyEditor)
		{
			qWarning("%s", kUsage);
			return 2;
		}
		requestedMode = *mode;
	}
	const std::optional<QString> windowSkin = optionWord(arguments, QStringLiteral("--window-skin"));
	if (windowSkin.has_value() && !SkinThemeData::ids().contains(*windowSkin))
	{
		qWarning("%s", kUsage);
		qWarning("--window-skin: unknown skin '%s' (known: %s)", qPrintable(*windowSkin),
			qPrintable(SkinThemeData::ids().join(QStringLiteral(", "))));
		return 2;
	}
	for (const GateEntry& entry : kGates)
	{
		if (entry.stage == Stage::Headless && entry.runHeadless != nullptr
			&& EditorGateArguments::isCheckRun(arguments, { QString::fromLatin1(entry.flag) }))
		{
			redirectHeadlessLog();
			// The check's own preferences, thrown away with it: nothing a headless
			// check opens reaches the user's registry. A check window replaces this
			// with a store in its own configuration folder (audit #566 TD-50).
			QTemporaryDir checkStore;
			EditorSettings::setTestStoreFile(checkStore.filePath(QStringLiteral("editor-test.ini")));
			activeListMode = requestedMode;
			activeWindowSkin = windowSkin;
			windowSkinAsked = false;
			rowSkins.clear();
			fallbackSkins.clear();
			const auto reset = qScopeGuard([] {
				activeListMode.reset();
				activeWindowSkin.reset();
				EditorSettings::setTestStoreFile(QString());
			});
			return listModeVerdict(entry.runHeadless(arguments));
		}
	}
	if (modeWord.has_value() || windowSkin.has_value())
	{
		qWarning("%s", kUsage);
		return 2;
	}
	return std::nullopt;
}

bool EditorGates::wantsTestWindow(const QStringList& arguments)
{
	for (const GateEntry& entry : kGates)
	{
		if (entry.testWindow
			&& EditorGateArguments::isCheckRun(arguments, { QString::fromLatin1(entry.flag) }))
			return true;
	}
	return false;
}

void EditorGates::registerOptions(QCommandLineParser& parser)
{
	for (const GateEntry& entry : kGates)
	{
		if (entry.stage != Stage::Armed)
			continue;
		QCommandLineOption option(optionName(entry));
		if (entry.valueName != nullptr)
			option.setValueName(QString::fromLatin1(entry.valueName));
		option.setFlags(QCommandLineOption::HiddenFromHelp);
		parser.addOption(option);
	}
}

bool EditorGates::arm(MainWindow& window, const QCommandLineParser& parser)
{
	const QStringList arguments = QCoreApplication::arguments();
	for (const GateEntry& entry : kGates)
	{
		if (entry.stage == Stage::Armed && entry.arm != nullptr
			&& EditorGateArguments::isCheckRun(arguments, { QString::fromLatin1(entry.flag) }))
		{
			entry.arm(window, parser);
			return true;
		}
	}
	return false;
}

QStringList EditorGates::flags()
{
	QStringList result;
	for (const GateEntry& entry : kGates)
		result.append(QString::fromLatin1(entry.flag));
	return result;
}
