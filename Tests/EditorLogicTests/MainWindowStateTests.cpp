/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

// The decision tables and the document state MainWindow writes into its
// widgets (audit #422 D4, D5), pinned without a window.

#include "EditorLogicTestSupport.h"

#include "Editor/MainWindowParts/OpenDocument.h"
#include "Editor/analysis/AnalysisPanelState.h"
#include "Editor/widgets/DeviceFormatBadgeState.h"
#include "services/settings/EditorSettings.h"
#include <QDir>
#include <QTemporaryDir>
#include <QVector>
#include <utility>

namespace
{
const QString dash = QString::fromUtf8("\xE2\x80\x94");

bool isSeverity(AnalysisPanelState::Severity actual, AnalysisPanelState::Severity expected)
{
	return actual == expected;
}
}

TEST_CASE(EditorLogicTests, testSelectedDeviceSettingsMigrateNamesAndSurviveRename)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "temporary settings directory exists");
	QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
	QList<EditorSettings::DeviceChoice> devices = {
		{ QStringLiteral("{aaaaaaaa-0000-0000-0000-000000000001}"), QStringLiteral("Speakers Old Name"), false },
		{ QStringLiteral("{bbbbbbbb-0000-0000-0000-000000000002}"), QStringLiteral("Microphone"), true }
	};
	settings.setValue(QStringLiteral("selectedDevice"), QStringLiteral("speakers old name"));
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), 0, "legacy display name matches without case sensitivity");
	expectEqual(settings.value(QStringLiteral("selectedDevice")).toString(), devices[0].guid, "first read migrates the stored name to GUID");
	devices[0].name = QStringLiteral("Speakers Renamed in Windows");
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), 0, "renaming the endpoint does not lose selection");
	EditorSettings::writeSelectedDevice(settings, devices[1]);
	expectEqual(settings.value(QStringLiteral("selectedDevice")).toString(), devices[1].guid, "writes store the GUID");
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), 1, "capture selection round trips");

	devices.append({ devices[1].guid, QStringLiteral("Same ASIO driver playback"), false });
	EditorSettings::writeSelectedDevice(settings, devices[2]);
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), 2, "ASIO directions sharing a CLSID remain distinct");
	devices.append({ QString(), QStringLiteral("Output A1 Voicemeeter"), false });
	EditorSettings::writeSelectedDevice(settings, devices[3]);
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), 3, "Voicemeeter without a GUID retains its existing name identity");
	settings.setValue(QStringLiteral("selectedDevice"), QStringLiteral("missing device"));
	expectEqual(EditorSettings::readSelectedDevice(settings, devices), -1, "unknown selection leaves the caller's default alone");
	expectEqual(settings.value(QStringLiteral("selectedDevice")).toString(), QStringLiteral("missing device"), "unmatched settings are not rewritten");
}

// The analysis dock's height is stored as what the user dragged on top of the
// height its controls need. A stored value is taken as it is. Without one, the
// first start after an update, a restored height the old layout could reach by
// itself fits the contents, and a taller one keeps its height.
TEST_CASE(EditorLogicTests, testAnalysisDockExtraHeightKeepsAChosenHeightAndFitsALegacyOne)
{
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(70), 500, 238), 70, "a stored extra is the user's");
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(0), 500, 238), 0, "a stored zero parks the dock whatever height was restored");
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(-5), 500, 238), 0, "a stored extra below zero parks the dock");

	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(), 306, 238), 0, "a restored height the old layout could reach fits the contents");
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(), EditorSettings::LegacyAnalysisDockCeiling, 238), 0,
		"the ceiling itself still counts as the old layout's doing");
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(), EditorSettings::LegacyAnalysisDockCeiling + 1, 238),
		EditorSettings::LegacyAnalysisDockCeiling + 1 - 238, "a dock dragged above the ceiling keeps its height");
	expectEqual(EditorSettings::analysisDockExtraHeight(QVariant(QStringLiteral("tall")), 480, 238), 242,
		"a stored value that is not a number counts as none");
}

TEST_CASE(EditorLogicTests, testPreferenceKeysKeepPersistedSpellings)
{
	const std::pair<const char*, const char*> names[] = {
		{ EditorSettings::Keys::ListMode, "interface/listMode" },
		{ EditorSettings::Keys::RetiredLegacyRows, "interface/legacyRows" },
		{ EditorSettings::Keys::GraphDockPosition, "interface/graphDockPosition" },
		{ EditorSettings::Keys::AnalysisDockExtraHeight, "analysis/dockExtraHeight" },
		{ EditorSettings::Keys::Geometry, "geometry" },
		{ EditorSettings::Keys::WindowState, "windowState" },
		{ EditorSettings::Keys::InstantMode, "instantMode" },
		{ EditorSettings::Keys::AutomaticUpdates, "update/automatic" },
		{ EditorSettings::Keys::SelectedDevice, "selectedDevice" },
		{ EditorSettings::Keys::SelectedChannelMask, "selectedChannelMask" },
		{ EditorSettings::Keys::AnalysisStartFrom, "analysis/startFrom" },
		{ EditorSettings::Keys::AnalysisChannel, "analysis/channel" },
		{ EditorSettings::Keys::AnalysisResolution, "analysis/resolution" },
		{ EditorSettings::Keys::OpenFiles, "openFiles" },
		{ EditorSettings::Keys::TabIndex, "tabIndex" },
		{ EditorSettings::Keys::RecentFiles, "recentFiles" }
	};
	for (const auto& name : names)
		expectEqual(QString::fromLatin1(name.first), QString::fromLatin1(name.second), "named key retains its stored spelling");
}

TEST_CASE(EditorLogicTests, testListModeWordsRoundTrip)
{
	const std::optional<EditorSettings::ListMode> cards =
		EditorSettings::listModeFromWord(EditorSettings::listModeWord(EditorSettings::ListMode::Cards));
	expectTrue(cards.has_value() && *cards == EditorSettings::ListMode::Cards,
		QStringLiteral("the cards word round trips"));
	const std::optional<EditorSettings::ListMode> legacy =
		EditorSettings::listModeFromWord(EditorSettings::listModeWord(EditorSettings::ListMode::LegacyEditor));
	expectTrue(legacy.has_value() && *legacy == EditorSettings::ListMode::LegacyEditor,
		QStringLiteral("the legacy editor word round trips"));
	const auto rows = EditorSettings::listModeFromWord(QStringLiteral("rows"));
	expectTrue(rows.has_value(), QStringLiteral("rows is a known list-mode word"));
	if (rows.has_value())
		expectEqual(EditorSettings::listModeWord(*rows), QStringLiteral("rows"), "the rows word round trips");
	expectFalse(EditorSettings::listModeFromWord(QStringLiteral("future-mode")).has_value(),
		QStringLiteral("an unknown list-mode word is rejected"));
	expectFalse(EditorSettings::listModeFromWord(QString()).has_value(),
		QStringLiteral("an empty list-mode word is rejected"));
}

TEST_CASE(EditorLogicTests, testListModeSettingReadsWordsAndRetiredBoolean)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "temporary settings directory exists");
	QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);

	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("cards are the default when neither list-mode key exists"));

	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("cards"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("the cards word selects cards"));
	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("legacy"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor,
		QStringLiteral("the legacy word selects the legacy editor"));
	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("rows"));
	expectEqual(EditorSettings::listModeWord(EditorSettings::readListMode(settings)), QStringLiteral("rows"),
		"the rows word selects rows");
	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("future-mode"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("an unknown word falls back to cards"));

	settings.remove(QLatin1String(EditorSettings::Keys::ListMode));
	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), true);
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor,
		QStringLiteral("the retired true boolean migrates to the legacy editor"));
	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), false);
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("the retired false boolean migrates to cards"));

	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), true);
	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("cards"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("the new cards word wins over a retired true boolean"));
	settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("unknown"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("an unknown new word does not revive the retired boolean"));
}

TEST_CASE(EditorLogicTests, testListModeSettingWritesWordsAndRetiresBoolean)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "temporary settings directory exists");
	QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);

	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), true);
	EditorSettings::writeListMode(settings, EditorSettings::ListMode::Cards);
	expectEqual(settings.value(QLatin1String(EditorSettings::Keys::ListMode)).toString(), QStringLiteral("cards"),
		"writing cards stores its word");
	expectFalse(settings.contains(QLatin1String(EditorSettings::Keys::RetiredLegacyRows)),
		QStringLiteral("writing cards removes the retired boolean"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Cards,
		QStringLiteral("written cards read back as cards"));

	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), true);
	EditorSettings::writeListMode(settings, EditorSettings::ListMode::Rows);
	expectEqual(settings.value(QLatin1String(EditorSettings::Keys::ListMode)).toString(), QStringLiteral("rows"),
		"writing rows stores its word");
	expectFalse(settings.contains(QLatin1String(EditorSettings::Keys::RetiredLegacyRows)),
		QStringLiteral("writing rows removes the retired boolean"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::Rows,
		QStringLiteral("written rows read back as rows"));

	settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), false);
	EditorSettings::writeListMode(settings, EditorSettings::ListMode::LegacyEditor);
	expectEqual(settings.value(QLatin1String(EditorSettings::Keys::ListMode)).toString(), QStringLiteral("legacy"),
		"writing the legacy editor stores its word");
	expectFalse(settings.contains(QLatin1String(EditorSettings::Keys::RetiredLegacyRows)),
		QStringLiteral("writing the legacy editor removes the retired boolean"));
	expectTrue(EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor,
		QStringLiteral("the written legacy editor reads back"));
}

TEST_CASE(EditorLogicTests, testListModeIsAdoptedOnceForAStoreWithoutOne)
{
	const auto storedWord = [](const QSettings& settings) {
		return settings.value(QLatin1String(EditorSettings::Keys::ListMode)).toString();
	};

	{
		QTemporaryDir temp;
		requireTrue(temp.isValid(), "temporary settings directory exists");
		QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::Rows,
			QStringLiteral("an empty store is a new installation and starts in rows"));
		expectEqual(storedWord(settings), QStringLiteral("rows"), "the adopted rows word is stored");
		EditorSettings::writeSkinChoice(settings, { QStringLiteral("studio"), true });
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::Rows,
			QStringLiteral("the second start reads the stored word and does not decide again"));
	}
	{
		// What the original Equalizer APO's editor leaves in the same key.
		QTemporaryDir temp;
		requireTrue(temp.isValid(), "temporary settings directory exists");
		QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
		settings.setValue(QLatin1String(EditorSettings::Keys::Geometry), QByteArray("geometry"));
		settings.setValue(QLatin1String(EditorSettings::Keys::RecentFiles), QStringList{ QStringLiteral("config.txt") });
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::Rows,
			QStringLiteral("values outside the interface group do not make an existing user"));
		expectEqual(storedWord(settings), QStringLiteral("rows"), "rows are stored for a user of the original editor");
	}
	for (const char* key : { EditorSettings::Keys::Skin, EditorSettings::Keys::Dark, EditorSettings::Keys::NativeTitleBar })
	{
		QTemporaryDir temp;
		requireTrue(temp.isValid(), "temporary settings directory exists");
		QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
		settings.setValue(QLatin1String(key), QStringLiteral("studio"));
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::Cards,
			QStringLiteral("a store with an interface value keeps cards: %1").arg(QLatin1String(key)));
		expectEqual(storedWord(settings), QStringLiteral("cards"), "the kept cards word is stored");
	}
	{
		QTemporaryDir temp;
		requireTrue(temp.isValid(), "temporary settings directory exists");
		QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
		settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("legacy"));
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::LegacyEditor,
			QStringLiteral("a stored legacy word is not replaced"));
		expectEqual(storedWord(settings), QStringLiteral("legacy"), "the stored legacy word stays");

		settings.setValue(QLatin1String(EditorSettings::Keys::ListMode), QStringLiteral("future-mode"));
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::Cards,
			QStringLiteral("a word of a newer build reads as cards"));
		expectEqual(storedWord(settings), QStringLiteral("future-mode"), "a word of a newer build is not overwritten");
	}
	{
		QTemporaryDir temp;
		requireTrue(temp.isValid(), "temporary settings directory exists");
		QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);
		settings.setValue(QLatin1String(EditorSettings::Keys::RetiredLegacyRows), true);
		expectTrue(EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::LegacyEditor,
			QStringLiteral("the retired boolean alone decides for a store that has it"));
		expectFalse(settings.contains(QLatin1String(EditorSettings::Keys::ListMode)),
			QStringLiteral("adopting does not write a word over the retired boolean"));
	}
}

TEST_CASE(EditorLogicTests, testAutomaticUpdateSettingDefaultsAndRoundTrips)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "temporary settings directory exists");
	QSettings settings(temp.filePath(QStringLiteral("preferences.ini")), QSettings::IniFormat);

	expectTrue(EditorSettings::readAutomaticUpdates(settings),
		QStringLiteral("automatic updates default on when the preference is absent"));
	EditorSettings::writeAutomaticUpdates(settings, false);
	expectFalse(EditorSettings::readAutomaticUpdates(settings),
		QStringLiteral("the disabled automatic-update preference round trips"));
	settings.remove(QLatin1String(EditorSettings::Keys::AutomaticUpdates));
	expectTrue(EditorSettings::readAutomaticUpdates(settings),
		QStringLiteral("removing the automatic-update preference restores the default"));
	settings.setValue(QLatin1String(EditorSettings::Keys::AutomaticUpdates), QString());
	expectTrue(EditorSettings::readAutomaticUpdates(settings),
		QStringLiteral("a value that is not boolean-like restores the default"));
}

TEST_CASE(EditorLogicTests, testAnalysisPanelStateCoversEveryOutcome)
{
	using Severity = AnalysisPanelState::Severity;

	{
		AnalysisPanelFacts facts;
		facts.setupFailed = true;
		facts.setupErrorLine = 7;
		facts.setupErrorFileName = QStringLiteral("config.txt");
		facts.errorText = QStringLiteral("ignored while the load rolled back");
		facts.peakGain = 3.0;
		const AnalysisPanelState state = AnalysisPanelState::describe(facts);
		expectEqual(state.notice, QStringLiteral("This configuration was not applied: the filter on line 7 of config.txt "
			"could not be prepared. Equalizer APO keeps playing the previous settings."),
			"a setup error raises the window notice");
		expectTrue(state.clearGraph, "a configuration that does not play shows no curve");
		expectEqual(state.peakText, QStringLiteral("Not applied"), "the peak readout says not applied");
		expectEqual(state.peakToolTip, state.notice, "the peak readout carries the notice");
		expectTrue(isSeverity(state.peakSeverity, Severity::Critical), "not applied is critical");
		expectEqual(state.latencyText, dash, "no latency for a rolled-back load");
		expectEqual(state.initializationText, dash, "no initialization time for a rolled-back load");
		expectEqual(state.cpuText, dash, "no CPU figure for a rolled-back load");
		expectTrue(isSeverity(state.cpuSeverity, Severity::Normal), "the missing CPU figure is quiet");
		expectFalse(state.latencyToolTip.has_value(), "the latency tooltip is left alone");
	}

	{
		AnalysisPanelFacts facts;
		facts.errorText = QStringLiteral("device vanished");
		const AnalysisPanelState state = AnalysisPanelState::describe(facts);
		expectTrue(state.notice.isEmpty(), "a failed analysis hides the window notice");
		expectFalse(state.clearGraph, "a failed analysis keeps the response it published");
		expectEqual(state.peakText, QStringLiteral("Analysis failed"), "the peak readout says the analysis failed");
		expectEqual(state.peakToolTip, QStringLiteral("device vanished"), "the reason rides the tooltip");
		expectTrue(isSeverity(state.peakSeverity, Severity::Critical), "a failed analysis is critical");
		expectEqual(state.latencyText, dash, "no latency for a failed analysis");
		expectEqual(state.initializationText, dash, "no initialization time for a failed analysis");
		expectEqual(state.cpuText, dash, "no CPU figure for a failed analysis");
		expectFalse(state.latencyToolTip.has_value(), "the latency tooltip is left alone");
	}

	{
		AnalysisPanelFacts facts;
		facts.peakGain = -1.24;
		facts.initializationTime = 12.34;
		facts.sampleRate = 48000;
		facts.processedFrames = 0;
		const AnalysisPanelState state = AnalysisPanelState::describe(facts);
		expectTrue(state.notice.isEmpty() && !state.clearGraph, "a quiet result shows its curve");
		expectEqual(state.peakText, QStringLiteral("-1.2 dB"), "the peak gain with one decimal");
		expectTrue(state.peakToolTip.isEmpty(), "a quiet result clears the peak tooltip");
		expectTrue(isSeverity(state.peakSeverity, Severity::Normal), "a negative peak is normal");
		expectEqual(state.initializationText, QStringLiteral("12.3 ms"), "the initialization time");
		expectEqual(state.latencyText, dash, "no latency without a measured run");
		expectEqual(state.cpuText, dash, "no CPU figure without a measured run");
		expectTrue(isSeverity(state.cpuSeverity, Severity::Normal), "the missing CPU figure is quiet");
		expectFalse(state.latencyToolTip.has_value(), "the latency tooltip is left alone");
	}

	{
		AnalysisPanelFacts facts;
		facts.peakGain = 0.5;
		facts.initializationTime = 1.0;
		facts.sampleRate = 48000;
		facts.processedFrames = 48000;
		facts.latencyFrames = 480;
		facts.processingTime = 100.0;
		AnalysisPanelState state = AnalysisPanelState::describe(facts);
		expectTrue(isSeverity(state.peakSeverity, Severity::Critical), "a positive peak gain is critical");
		expectEqual(state.latencyText, QStringLiteral("10.0 ms"), "latency in milliseconds");
		expectTrue(state.latencyToolTip.has_value(), "a measured run explains its latency");
		expectEqual(state.latencyToolTip.value_or(QString()),
			QStringLiteral("10.0 ms (480 samples) of latency the analyzer removed before measuring"),
			"the latency tooltip carries the sample count");
		expectEqual(state.cpuText, QStringLiteral("10.0 %"), "CPU load of 100 ms per second");
		expectTrue(isSeverity(state.cpuSeverity, Severity::Normal), "below 20 % is normal");

		facts.processingTime = 200.0;
		state = AnalysisPanelState::describe(facts);
		expectTrue(isSeverity(state.cpuSeverity, Severity::Warning), "20 % is a warning");
		facts.processingTime = 500.0;
		state = AnalysisPanelState::describe(facts);
		expectTrue(isSeverity(state.cpuSeverity, Severity::Critical), "50 % is critical");
	}

	expectEqual(QString::fromLatin1(AnalysisPanelState::severityName(Severity::Normal)), QStringLiteral("normal"),
		"the skins style normal");
	expectEqual(QString::fromLatin1(AnalysisPanelState::severityName(Severity::Warning)), QStringLiteral("warning"),
		"the skins style warning");
	expectEqual(QString::fromLatin1(AnalysisPanelState::severityName(Severity::Critical)), QStringLiteral("critical"),
		"the skins style critical");
}

TEST_CASE(EditorLogicTests, testDeviceFormatBadgeCoversEveryRow)
{
	const QString dot = QString::fromUtf8("\xC2\xB7");

	{
		const DeviceFormatBadgeState badge = DeviceFormatBadgeState::describe(DeviceFormatFacts());
		expectFalse(badge.visible, "no device: no badge");
		expectTrue(badge.text.isEmpty(), "a hidden badge drops its text");
	}

	{
		DeviceFormatFacts facts;
		facts.deviceSelected = true;
		facts.asio = true;
		facts.asioSampleRate = 48000;
		facts.asioChannelCount = 2;
		DeviceFormatBadgeState badge = DeviceFormatBadgeState::describe(facts);
		expectTrue(badge.visible, "an ASIO interface shows its last stream");
		expectEqual(badge.text, QStringLiteral("ASIO %1 48000 Hz %1 2 ch").arg(dot), "the ASIO stream format");
		expectEqual(badge.toolTip, QStringLiteral("The last ASIO stream on this interface ran at 48000 Hz with 2 channels "
			"in this direction. If you have changed the interface since, the next playback through its EQ APO XT entry updates this."), "the ASIO tooltip");
		expectEqual(badge.severity, QStringLiteral("normal"), "an ASIO stream is normal");

		facts.asioSampleRate = 0;
		facts.asioDeviceName = QStringLiteral("Focusrite USB ASIO");
		badge = DeviceFormatBadgeState::describe(facts);
		expectEqual(badge.text, QStringLiteral("ASIO %1 no stream yet").arg(dot), "an ASIO interface before its first stream");
		expectEqual(badge.toolTip, QStringLiteral("No ASIO application has opened this interface through EqualizerAPO yet. "
			"Pick \"Focusrite USB ASIO (EQ APO XT)\" as the ASIO driver in the application."),
			"the tooltip names the driver to pick");
	}

	{
		DeviceFormatFacts facts;
		facts.deviceSelected = true;
		facts.probe.status = AudioFormatProbe::Status::ActiveFloat32;
		facts.probe.sampleRate = 44100;
		facts.probe.channelCount = 2;
		DeviceFormatBadgeState badge = DeviceFormatBadgeState::describe(facts);
		expectTrue(badge.visible, "a native float32 stream shows");
		expectEqual(badge.text, QStringLiteral("EQ active %1 32-bit float").arg(dot), "float32 label");
		expectEqual(badge.toolTip, QStringLiteral("EqualizerAPO is processing this stream natively (IEEE_FLOAT 32-bit, 44100 Hz, 2 ch)."),
			"float32 tooltip");
		expectEqual(badge.severity, QStringLiteral("normal"), "native processing is normal");

		facts.probe.status = AudioFormatProbe::Status::ActiveFloat64;
		badge = DeviceFormatBadgeState::describe(facts);
		expectEqual(badge.text, QStringLiteral("EQ active %1 64-bit float").arg(dot), "float64 label");
		expectEqual(badge.toolTip, QStringLiteral("EqualizerAPO is processing this stream natively (IEEE_FLOAT 64-bit, 44100 Hz, 2 ch)."),
			"float64 tooltip");

		facts.probe.status = AudioFormatProbe::Status::Passthrough;
		facts.probe.subtypeDescription = L"PCM";
		facts.probe.containerBytes = 3;
		badge = DeviceFormatBadgeState::describe(facts);
		expectTrue(badge.visible, "a passthrough stream shows");
		expectEqual(badge.text, QStringLiteral("Passthrough %1 EQ inactive").arg(dot), "passthrough label");
		expectTrue(badge.toolTip.startsWith(QStringLiteral("This device's stream format is PCM (24-bit container).")),
			"the passthrough tooltip names the format");
		expectEqual(badge.severity, QStringLiteral("warning"), "passthrough is a warning");

		facts.probe.status = AudioFormatProbe::Status::Unknown;
		badge = DeviceFormatBadgeState::describe(facts);
		expectFalse(badge.visible, "an endpoint that could not be queried hides the badge");
		expectTrue(badge.text.isEmpty(), "and drops its text");
	}

	// While a probe runs (audit #422 TD-04): the badge never shows one
	// endpoint's format while another endpoint is selected.
	{
		const QString endpointA = QStringLiteral("{0.0.0.00000000}.{aaaaaaaa-0000-0000-0000-000000000001}");
		const QString endpointB = QStringLiteral("{0.0.0.00000000}.{bbbbbbbb-0000-0000-0000-000000000002}");

		expectFalse(DeviceFormatBadgeState::whileProbing(endpointA, endpointA).has_value(),
			"a re-probe of the endpoint the badge describes keeps the badge");

		std::optional<DeviceFormatBadgeState> pending = DeviceFormatBadgeState::whileProbing(endpointA, endpointB);
		expectTrue(pending.has_value(), "a probe of another endpoint replaces the badge");
		expectTrue(pending.has_value() && !pending->visible && pending->text.isEmpty(),
			"with the empty state until its result arrives");

		pending = DeviceFormatBadgeState::whileProbing(QString(), endpointA);
		expectTrue(pending.has_value() && !pending->visible && pending->text.isEmpty(),
			"a badge that describes no endpoint (none, ASIO, or already empty) shows the empty state");
	}
}

TEST_CASE(EditorLogicTests, testDocumentStateOwnsTitleAndDirtyFlag)
{
	DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\EqualizerAPO\\config\\config.txt"));
	expectFalse(document.dirty(), "a loaded document starts saved");
	expectEqual(document.tabText(), QStringLiteral("config.txt"), "a saved tab shows the title alone");
	expectEqual(document.path(), QStringLiteral("C:\\EqualizerAPO\\config\\config.txt"), "the path is the tooltip");

	expectFalse(document.edited(false, true), "without instant mode an edit is not saved at once");
	expectTrue(document.dirty(), "the edit marks the document unsaved");
	expectEqual(document.tabText(), QStringLiteral("config.txt*"), "an unsaved tab carries one '*'");
	document.edited(false, true);
	expectEqual(document.tabText(), QStringLiteral("config.txt*"), "a second edit adds no second '*'");

	document.setDirty(false);
	expectEqual(document.tabText(), QStringLiteral("config.txt"), "saving takes the '*' away");

	expectTrue(document.edited(true, true), "instant mode saves an edit through the debounce");
	expectFalse(document.dirty(), "an instantly saved edit leaves the tab without '*'");
	expectFalse(document.edited(true, false), "a new document cannot be saved instantly");
	expectTrue(document.dirty(), "so the edit marks it unsaved");

	document.savedAs(QStringLiteral("other.txt"), QStringLiteral("C:\\EqualizerAPO\\config\\other.txt"));
	expectFalse(document.dirty(), "saved under a new name, the document is saved");
	expectEqual(document.tabText(), QStringLiteral("other.txt"), "the tab shows the new name");
	expectEqual(document.path(), QStringLiteral("C:\\EqualizerAPO\\config\\other.txt"), "the tooltip shows the new path");

	DocumentState fresh(QStringLiteral("Unsaved"), QString());
	expectTrue(fresh.path().isEmpty(), "a new document has no path");
	expectTrue(DocumentState::instantSaveDebounceMs > 0, "instant saves coalesce edits");
}

TEST_CASE(EditorLogicTests, testDocumentSaveTransitionsCoverEveryReason)
{
	DocumentWriteResult success;
	success.opened = true;

	DocumentWriteResult failure;
	failure.errorMessage = QStringLiteral("access denied");

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		document.setDirty(true);
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::CurrentPath, QString(), success);
		expectEqual(transition.title, QStringLiteral("config.txt"), "current-path save keeps the title");
		expectEqual(transition.path, QStringLiteral("C:\\config\\config.txt"), "current-path save keeps the path");
		expectFalse(transition.dirty, "current-path save success clears the dirty flag");
		expectTrue(transition.restartAnalysis, "current-path save success restarts analysis");
		expectTrue(transition.failure == DocumentSaveFailure::None, "current-path save success has no failure");
	}

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		document.setDirty(true);
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::CurrentPath, QString(), failure);
		expectEqual(transition.path, document.path(), "current-path save failure keeps the path");
		expectTrue(transition.dirty, "current-path save failure keeps the dirty flag");
		expectFalse(transition.restartAnalysis, "current-path save failure does not restart analysis");
		expectTrue(transition.failure == DocumentSaveFailure::WriteError, "current-path save failure reports a write error");
		expectEqual(transition.errorMessage, failure.errorMessage, "current-path save failure keeps the codec error");
	}

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		document.setDirty(true);
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::NewPath, QStringLiteral("C:\\config\\renamed.txt"), success);
		expectEqual(transition.title, QStringLiteral("renamed.txt"), "Save As success changes the title");
		expectEqual(transition.path, QStringLiteral("C:\\config\\renamed.txt"), "Save As success changes the path with the title");
		expectFalse(transition.dirty, "Save As success clears the dirty flag");
		expectTrue(transition.restartAnalysis, "Save As success restarts analysis");
		expectTrue(transition.failure == DocumentSaveFailure::None, "Save As success has no failure");
	}

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		document.setDirty(true);
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::NewPath, QStringLiteral("C:\\config\\renamed.txt"), failure);
		expectEqual(transition.title, document.title(), "Save As failure keeps the title");
		expectEqual(transition.path, document.path(), "Save As failure keeps the old path");
		expectTrue(transition.dirty, "Save As failure keeps the dirty flag");
		expectFalse(transition.restartAnalysis, "Save As failure does not restart analysis");
		expectTrue(transition.failure == DocumentSaveFailure::WriteError, "Save As failure reports a write error");
	}

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		document.setDirty(true);
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::InstantModeFlush, QString(), success);
		expectEqual(transition.path, document.path(), "instant save success keeps the path");
		// The whole document was just written: a dirty flag left by an earlier
		// failed instant save no longer describes it (audit #467 TD-44).
		expectFalse(transition.dirty, "instant save success leaves the document clean");
		expectTrue(transition.restartAnalysis, "instant save success restarts analysis");
		expectTrue(transition.failure == DocumentSaveFailure::None, "instant save success has no failure");
	}

	{
		DocumentState document(QStringLiteral("config.txt"), QStringLiteral("C:\\config\\config.txt"));
		const DocumentSaveTransition transition = DocumentSaveCore::transition(
			document, DocumentSaveReason::InstantModeFlush, QString(), failure);
		expectEqual(transition.path, document.path(), "instant save failure keeps the path");
		expectTrue(transition.dirty, "instant save failure marks the document dirty");
		expectFalse(transition.restartAnalysis, "instant save failure does not restart analysis");
		expectTrue(transition.failure == DocumentSaveFailure::WriteError, "instant save failure reports a write error");
	}
}

TEST_CASE(EditorLogicTests, testDocumentPathsRecognizeOneWindowsFileAcrossSpellings)
{
	expectTrue(DocumentPaths::sameFile(QStringLiteral("C:\\EqualizerAPO\\config\\Config.txt"),
		QStringLiteral("c:\\equalizerapo\\CONFIG\\config.TXT")),
		"Windows document paths ignore case");
	expectTrue(DocumentPaths::sameFile(QStringLiteral("C:\\EqualizerAPO\\config\\config.txt"),
		QStringLiteral("C:/EqualizerAPO/config/config.txt")),
		"Windows document paths normalize separators");
	expectTrue(DocumentPaths::sameFile(QStringLiteral("C:\\EqualizerAPO\\config\\config.txt\\"),
		QStringLiteral("C:\\EqualizerAPO\\config\\config.txt")),
		"Windows document paths ignore a trailing separator");
	expectFalse(DocumentPaths::sameFile(QStringLiteral("C:\\EqualizerAPO\\config\\config.txt"),
		QStringLiteral("C:\\EqualizerAPO\\config\\other.txt")),
		"different document files stay different");
}

TEST_CASE(EditorLogicTests, testOpenDocumentDecisionFindsTheSameFileWithDifferentCase)
{
	const QStringList openPaths = {
		QStringLiteral("C:\\EqualizerAPO\\config\\config.txt"),
		QStringLiteral("C:\\EqualizerAPO\\config\\other.txt")
	};
	expectEqual(DocumentPaths::findOpenDocument(openPaths,
		QStringLiteral("c:\\equalizerapo\\CONFIG\\CONFIG.TXT")), 0,
		"the same file with different case is already open");
}

// The included file was opened from Downloads, then imported from config.txt's
// Include card. The tab kept editing Downloads while config.txt read the copy,
// and its convolution card said the audio service could not read the IR the
// engine was playing from the copy.
TEST_CASE(EditorLogicTests, testOpenTabFollowsAnImportedCopy)
{
	const QString config = QStringLiteral("C:\\Users\\me\\AppData\\Local\\EqualizerAPO-XT\\config\\config.txt");
	const QString original = QStringLiteral("C:\\Users\\me\\Downloads\\22 room.txt");
	const QString copy = QStringLiteral("C:/Users/me/AppData/Local/EqualizerAPO-XT/config/Downloads/22 room.txt");
	const QVector<EqAPO::Import::PlacedFile> placed = {
		{ QStringLiteral("C:/Users/me/Downloads/22 room.txt"), copy },
		{ QStringLiteral("C:/Users/me/Downloads/BRIR/brir.wav"),
			QStringLiteral("C:/Users/me/AppData/Local/EqualizerAPO-XT/config/Downloads/BRIR/brir.wav") }
	};

	expectEqual(DocumentPaths::followImport({ config, original }, placed),
		QStringList({ QString(), QDir::toNativeSeparators(copy) }),
		"the tab with the original moves to the copy, config.txt stays");
	expectEqual(DocumentPaths::followImport({ config, original.toUpper() }, placed),
		QStringList({ QString(), QDir::toNativeSeparators(copy) }),
		"the original is recognized in another spelling");
	expectEqual(DocumentPaths::followImport({ original, QDir::toNativeSeparators(copy) }, placed),
		QStringList({ QString(), QString() }),
		"a copy already open is not opened a second time");
	expectEqual(DocumentPaths::followImport({ copy }, { { copy, copy } }),
		QStringList({ QString() }),
		"a file that was already in place stays");
	expectEqual(DocumentPaths::followImport({ config }, {}),
		QStringList({ QString() }),
		"nothing placed moves nothing");
}

TEST_CASE(EditorLogicTests, testMovedDocumentKeepsItsUnsavedChanges)
{
	DocumentState document(QStringLiteral("room.txt"), QStringLiteral("C:\\Users\\me\\Downloads\\room.txt"));
	document.setDirty(true);
	document.movedTo(QStringLiteral("room.txt"), QStringLiteral("C:\\config\\Downloads\\room.txt"));
	expectEqual(document.path(), QStringLiteral("C:\\config\\Downloads\\room.txt"), "the tab names the copy");
	expectTrue(document.dirty(), "edits the copy does not have yet stay unsaved");
	expectEqual(document.tabText(), QStringLiteral("room.txt*"), "the tab still shows them");

	DocumentState clean(QStringLiteral("a.txt"), QStringLiteral("C:\\a.txt"));
	clean.movedTo(QStringLiteral("b.txt"), QStringLiteral("C:\\config\\b.txt"));
	expectFalse(clean.dirty(), "a saved tab stays saved after the move");
	expectEqual(clean.tabText(), QStringLiteral("b.txt"), "the tab shows the copy's name");
}

TEST_CASE(EditorLogicTests, testPhoneStackRestoresOverHome)
{
	const QString home = QStringLiteral("C:\\EqualizerAPO\\config\\config.txt");
	const QString bass = QStringLiteral("C:\\EqualizerAPO\\config\\bass.txt");
	const QString room = QStringLiteral("C:\\EqualizerAPO\\config\\room.txt");
	expectTrue(DocumentPaths::stackOverHome({ bass, home, room, bass }, home, true) == QStringList({ home, bass, room }),
		"home goes to the bottom and each file is kept once, in its saved order");
	expectTrue(DocumentPaths::stackOverHome({}, home, true) == QStringList({ home }),
		"an empty list restores home alone");
	expectTrue(DocumentPaths::stackOverHome({ home, bass }, home, false) == QStringList({ bass }),
		"a home file that is gone is not restored");
}

TEST_CASE(EditorLogicTests, testRecentFilesRule)
{
	QStringList recent;
	for (int i = 0; i < 12; i++)
		RecentFiles::remember(recent, QStringLiteral("file%1.txt").arg(i));
	expectEqual(static_cast<int>(recent.size()), 10, "the list keeps ten entries");
	expectEqual(recent.first(), QStringLiteral("file11.txt"), "the newest comes first");
	expectEqual(recent.last(), QStringLiteral("file2.txt"), "the oldest beyond ten fall off");

	RecentFiles::remember(recent, QStringLiteral("file5.txt"));
	expectEqual(static_cast<int>(recent.size()), 10, "remembering a listed file keeps the size");
	expectEqual(recent.first(), QStringLiteral("file5.txt"), "a reopened file moves to the front");
	expectEqual(static_cast<int>(recent.count(QStringLiteral("file5.txt"))), 1, "without a duplicate");

	// Closing a tab that was never saved remembers nothing.
	RecentFiles::remember(recent, QString());
	expectEqual(static_cast<int>(recent.size()), 10, "an empty path does not enter the list");
	expectEqual(recent.first(), QStringLiteral("file5.txt"), "and leaves the order alone");
	expectFalse(recent.contains(QString()), "the list holds no empty entry");
	QStringList none;
	RecentFiles::remember(none, QString());
	expectTrue(none.isEmpty(), "an empty path does not start a list either");
}
