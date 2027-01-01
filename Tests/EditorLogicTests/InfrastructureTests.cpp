/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorLogicTestSupport.h"

#include <new>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include "services/diagnostics/CrashHandler.h"
#include "version.h"
#include <stdexcept>

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include "Editor/widgets/cards/ReferenceProbeRequests.h"
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

#include "Benchmark/BatchPlan.h"
#include "Benchmark/OutputFormat.h"
#include "Editor/EditorGateArguments.h"
#include "Editor/helpers/AnalysisWorkerRecovery.h"
#include "Editor/helpers/BackgroundProbe.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/widgets/EditableValueText.h"
#include "Editor/widgets/cards/FileReferenceController.h"
#include "runtime/memory/AlignedMemory.h"
#include "runtime/lifetime/ScopeExit.h"
#include "runtime/concurrency/ShutdownSequence.h"

TEST_CASE(EditorLogicTests, testEditorCheckRunRecognizesEverySupportedFlagSpelling)
{
	const QStringList checkFlags = {
		QStringLiteral("--analysis-layout-test"),
		QStringLiteral("--analysis-dock-test")
	};
	expectTrue(EditorGateArguments::isCheckRun({
		QStringLiteral("Editor.exe"), QStringLiteral("--analysis-layout-test") }, checkFlags),
		"a bare check flag marks the run as a check");
	expectTrue(EditorGateArguments::isCheckRun({
		QStringLiteral("Editor.exe"), QStringLiteral("--analysis-layout-test=shot.png") }, checkFlags),
		"a check flag joined to its value marks the run as a check");
	expectTrue(EditorGateArguments::isCheckRun({
		QStringLiteral("Editor.exe"), QStringLiteral("--analysis-layout-test"), QStringLiteral("shot.png") }, checkFlags),
		"a check flag followed by its value marks the run as a check");
	expectFalse(EditorGateArguments::isCheckRun({
		QStringLiteral("Editor.exe"), QStringLiteral("--unknown-test") }, checkFlags),
		"an unknown flag does not mark the run as a check");
	expectFalse(EditorGateArguments::isCheckRun({
		QStringLiteral("Editor.exe"), QStringLiteral("--analysis-layout-test-extra") }, checkFlags),
		"a known flag that prefixes another name does not match it");
	expectFalse(EditorGateArguments::isCheckRun({ QStringLiteral("Editor.exe") }, checkFlags),
		"a run without a check flag is not a check");
}

TEST_CASE(EditorLogicTests, testLibraryWarningFollowsOnlyTheCurrentFileProbeAnswer)
{
	QObject context;
	LibraryAccessProbe access;
	QEventLoop wait;
	int answers = 0;
	auto answered = [&] { ++answers; wait.quit(); };
	access.check(&context, "old.dll", [] { return true; }, answered);
	access.check(&context, "new.dll", [] { return false; }, answered);
	expectFalse(access.unreadable(), "no library warning appears before the probe answers");
	expectEqual(answers, 0, "library checks do not deliver synchronously on the UI thread");
	if (!answers)
	{
		QTimer::singleShot(20000, &wait, &QEventLoop::quit);
		wait.exec();
	}
	expectEqual(answers, 1, "only the current library's answer reaches the row");
	expectTrue(access.unreadable(), "the probe's denied answer shows the library warning");
	access.check(&context, QString(), [] { return false; }, answered);
	expectFalse(access.unreadable(), "clearing the path removes the warning");
}

TEST_CASE(EditorLogicTests, testFileAndElevationJobsDoNotBlockDeviceProbesOrShutdown)
{
	std::promise<void> fileStarted;
	std::future<void> fileStartedFuture = fileStarted.get_future();
	std::promise<void> releaseFile;
	std::shared_future<void> releaseFileFuture = releaseFile.get_future().share();
	std::promise<void> fileFinished;
	std::future<void> fileFinishedFuture = fileFinished.get_future();
	std::promise<void> deviceFinished;
	std::future<void> deviceFinishedFuture = deviceFinished.get_future();
	QObject context;

	BackgroundProbe::run(BackgroundProbe::Kind::File, &context, [&]() {
		fileStarted.set_value();
		releaseFileFuture.wait();
		fileFinished.set_value();
	}, [] {});
	// The waits are long because the suite shares a contended runner and also
	// runs under AddressSanitizer; each ends at once when the code is right.
	// The test leaves both queues stopped: it must stay the only user of
	// BackgroundProbe in this process, or run last among them.
	const bool started = fileStartedFuture.wait_for(std::chrono::seconds(20)) == std::future_status::ready;
	expectTrue(started, "the blocked file probe starts");
	if (!started)
	{
		releaseFile.set_value();
		BackgroundProbe::shutdown();
		return;
	}

	BackgroundProbe::run(BackgroundProbe::Kind::Device, &context,
		[&]() { deviceFinished.set_value(); }, [] {});
	expectTrue(deviceFinishedFuture.wait_for(std::chrono::seconds(20)) == std::future_status::ready,
		"a device probe completes while the file probe is blocked");

	std::promise<void> elevationStarted;
	std::promise<void> releaseElevation;
	std::promise<void> elevationFinished;
	std::promise<void> secondDeviceFinished;
	BackgroundProbe::run(BackgroundProbe::Kind::Elevation, &context, [&] {
		elevationStarted.set_value();
		releaseElevation.get_future().wait();
		elevationFinished.set_value();
	}, [] {});
	expectTrue(elevationStarted.get_future().wait_for(std::chrono::seconds(20)) == std::future_status::ready,
		"an elevation request starts while a file probe is blocked");
	BackgroundProbe::run(&context, [&] { secondDeviceFinished.set_value(); }, [] {});
	expectTrue(secondDeviceFinished.get_future().wait_for(std::chrono::seconds(20)) == std::future_status::ready,
		"a device probe completes while elevation is blocked");

	const auto shutdownStart = std::chrono::steady_clock::now();
	const bool stopped = BackgroundProbe::shutdown();
	const auto shutdownMs = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - shutdownStart).count();
	expectTrue(stopped, "shutdown abandons blocked file and elevation jobs");
	// A shutdown that waited for the file probe would take the full
	// kShutdownTimeoutMs (5 s) and report false.
	expectTrue(shutdownMs < 4000, "shutdown does not wait for the blocked file and elevation jobs");

	releaseElevation.set_value();
	expectTrue(elevationFinished.get_future().wait_for(std::chrono::seconds(20)) == std::future_status::ready,
		"the abandoned elevation request can finish after shutdown");
	releaseFile.set_value();
	expectTrue(fileFinishedFuture.wait_for(std::chrono::seconds(20)) == std::future_status::ready,
		"the abandoned test probe can finish before the suite exits");
}

TEST_CASE(EditorLogicTests, testShutdownSequenceAppliesOnlyAfterEveryWait)
{
	std::vector<std::wstring> calls;
	const bool finished = ShutdownSequence::run({
		{ [] { return L"plug-in loader"; }, [&] { calls.push_back(L"loader"); return true; } },
		{ [] { return L"background probe"; }, [&] { calls.push_back(L"probe"); return true; } },
		{ [] { return L"update download"; }, [&] { calls.push_back(L"download"); return true; } }
	}, 17, [&] { calls.push_back(L"apply"); },
		[&](const std::wstring&) { calls.push_back(L"log"); },
		[&](int) { calls.push_back(L"exit"); });
	expectTrue(finished, QStringLiteral("completed shutdown returns normally"));
	expectTrue(calls == std::vector<std::wstring>{L"loader", L"probe", L"download", L"apply"},
		QStringLiteral("update applies only after the ordered waits; no timeout log or exit"));
}

TEST_CASE(EditorLogicTests, testShutdownSequenceTimeoutSkipsApplyAndLaterWaits)
{
	for (const int code : {0, 17})
	{
		for (int timeoutIndex = 0; timeoutIndex < 3; ++timeoutIndex)
		{
			int waits = 0;
			int exits = 0;
			int actualCode = -1;
			int applies = 0;
			std::vector<std::wstring> logs;
			std::vector<std::wstring> calls;
			std::wstring loaderName = L"plug-in loader";
			const auto wait = [&] { return waits++ != timeoutIndex; };
			const bool finished = ShutdownSequence::run({
				{ [&] { return loaderName; }, [&] { loaderName = L"loading plug-in C:/fixture/slow.dll"; return wait(); } },
				{ [] { return L"background probe"; }, wait },
				{ [] { return L"update download"; }, wait }
			}, code, [&] { ++applies; }, [&](const std::wstring& line) { logs.push_back(line); calls.push_back(L"log"); },
				[&](int value) { ++exits; actualCode = value; calls.push_back(L"exit"); });
			const std::wstring names[] = {loaderName, L"background probe", L"update download"};
			expectFalse(finished, QStringLiteral("timed-out shutdown cannot continue normally"));
			expectEqual(waits, timeoutIndex + 1, QStringLiteral("no later waits run after the first timeout"));
			expectEqual(applies, 0, QStringLiteral("timeout never applies an update or launches its coordinator"));
			expectEqual(exits, 1, QStringLiteral("timeout requests hard exit exactly once"));
			expectEqual(actualCode, code, QStringLiteral("hard exit preserves the decided process code"));
			expectTrue(logs == std::vector<std::wstring>{L"Shutdown timed out: " + names[timeoutIndex]},
				QStringLiteral("one timeout line names the running worker or plug-in path"));
			expectTrue(calls == std::vector<std::wstring>{L"log", L"exit"}, QStringLiteral("timeout logs before hard exit"));
		}
	}
}

TEST_CASE(EditorLogicTests, testCrashBreadcrumbConcurrentWriters)
{
	const std::wstring first(255, L'A');
	const std::wstring second(255, L'B');
	CrashHandler::setBreadcrumb(first);
	std::atomic<bool> go{false};
	std::atomic<int> finished{0};
	auto write = [&](const std::wstring& value) {
		while (!go.load())
			std::this_thread::yield();
		for (int i = 0; i < 20000; ++i)
			CrashHandler::setBreadcrumb(value);
		++finished;
	};
	std::thread one([&] { write(first); });
	std::thread two([&] { write(second); });
	go.store(true);
	bool complete = true;
	do
	{
		wchar_t snapshot[256];
		CrashHandler::copyBreadcrumb(snapshot);
		const std::wstring value(snapshot);
		complete = complete && (value == first || value == second || value == L"(breadcrumb changing)");
	}
	while (finished.load() != 2);
	one.join();
	two.join();
	expectTrue(complete, QStringLiteral("concurrent breadcrumb snapshot is never a mixed string"));
	CrashHandler::setBreadcrumb(L"opening file config.txt");
	wchar_t snapshot[256];
	CrashHandler::copyBreadcrumb(snapshot);
	expectEqual(QString::fromWCharArray(snapshot), QStringLiteral("opening file config.txt"),
		QStringLiteral("snapshot records the complete last file action"));
}

TEST_CASE(EditorLogicTests, testUnhandledCrashLeavesLocalReport)
{
	QTemporaryDir local;
	requireTrue(local.isValid(), "private child profile");
	QProcess child;
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.insert(QStringLiteral("LOCALAPPDATA"), local.path());
	child.setProcessEnvironment(environment);
	child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--crash-child")});
	requireTrue(child.waitForFinished(), "crashing child exited");
	const QDir crashes(local.filePath(QStringLiteral("EqualizerAPO/logs/crash")));
	const auto reports = crashes.entryList({QStringLiteral("EqualizerAPOHost-*.txt")}, QDir::Files);
	requireTrue(reports.size() == 1, "the host left one local crash report");
	QFile report(crashes.filePath(reports.first()));
	requireTrue(report.open(QIODevice::ReadOnly), "read crash report");
	const auto bytes = report.readAll();
	expectTrue(QString::fromUtf16(reinterpret_cast<const char16_t*>(bytes.constData()), bytes.size() / 2)
		.contains(QStringLiteral("0xE0711001")), "the report identifies the child exception");
}

TEST_CASE(EditorLogicTests, testCrashArtifactNamesKeepEditorCompatibility)
{
	wchar_t name[128];
	CrashHandler::formatArtifactName(name, L"Editor", 42, 7, L"dmp");
	const QString suffix = QStringLiteral("-%1.%2.%3-42-7").arg(MAJOR).arg(MINOR).arg(REVISION);
	expectEqual(QString::fromWCharArray(name), QStringLiteral("Editor") + suffix + ".dmp",
		QStringLiteral("Editor dump pattern is unchanged"));
	CrashHandler::formatArtifactName(name, L"DeviceSelector", 42, 7, L"txt");
	expectEqual(QString::fromWCharArray(name), QStringLiteral("DeviceSelector") + suffix + ".txt",
		QStringLiteral("DeviceSelector report names its own product"));
}

// The roster is the one list of which skins exist, so what is worth pinning is
// that it is complete and that everything derived from it lands on a real skin.
// Missing a skin used to be silent: resolveId() falls back to Studio, so a skin
// that was registered but forgotten in one of eighteen places was drawn as Studio
// with no error anywhere.
TEST_CASE(EditorLogicTests, testTheSkinRosterIsTheOneList)
{
	const QVector<SkinThemeData::SkinEntry>& roster = SkinThemeData::roster();
	requireTrue(roster.size() >= 5, "the roster carries the five built-in skins");
	expectTrue(roster.first().id == QStringLiteral("studio"),
		"studio is first, which is what an unknown id falls back to and what the default is");

	QSet<QString> seen;
	for (const SkinThemeData::SkinEntry& skin : roster)
	{
		expectFalse(skin.id.isEmpty(), "every entry has an id");
		expectFalse(skin.qssBaseName.isEmpty(), "every entry names its style sheet");
		expectTrue(skin.tokens != nullptr, "every entry carries its token table");
		expectFalse(seen.contains(skin.id),
			QStringLiteral("%1 appears once").arg(skin.id));
		seen.insert(skin.id);

		expectTrue(SkinThemeData::resolveId(skin.id) == skin.id,
			QStringLiteral("%1 is its own canonical id").arg(skin.id));
		expectTrue(SkinThemeData::entry(skin.id).id == skin.id,
			QStringLiteral("%1 resolves back to its own entry").arg(skin.id));
	}

	const QStringList ids = SkinThemeData::ids();
	requireTrue(ids.size() == roster.size(), "ids() has one entry per roster skin, in the same order");
	for (int index = 0; index < ids.size(); index++)
		expectTrue(ids[index] == roster[index].id, "ids() preserves the roster order, which is the display order");

	// The two stored aliases from earlier releases, which are the only ids that
	// cannot be derived from the roster.
	expectTrue(SkinThemeData::resolveId(QStringLiteral("glassy")) == QStringLiteral("studio"),
		"the glassy alias still resolves, because it is what old registries hold");
	expectTrue(SkinThemeData::resolveId(QStringLiteral("industrial")) == QStringLiteral("rack"),
		"and so does industrial");
	expectTrue(SkinThemeData::resolveId(QStringLiteral("soft")) == QStringLiteral("flat"),
		"a registry that stored the Stock Flat skin under its old id still opens it");
	expectTrue(SkinThemeData::entry(QStringLiteral("soft")).id == QStringLiteral("flat"),
		"and gets that skin's sheet and tokens, not Studio's");
	static std::atomic<int> warnings = 0;
	const auto previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg && message.contains(QStringLiteral("no such skin")))
			++warnings;
	});
	SCOPE_EXIT { qInstallMessageHandler(previous); };
	expectTrue(SkinThemeData::resolveId(QStringLiteral("no such skin")) == roster.first().id,
		"an unknown id falls back to the first entry rather than producing no skin at all");
	SkinThemeData::entry(QStringLiteral("no such skin"));
	expectEqual(warnings.load(), 1, "an unknown id is logged once with its original name");
}

TEST_CASE(EditorLogicTests, testSkinTokensCarryExplicitMode)
{
	const QStringList skinIds = SkinThemeData::ids();
	for (const QString& skinId : skinIds)
	{
		expectTrue(SkinThemeData::tokens(skinId, true).dark,
			QStringLiteral("%1 dark tokens carry dark=true").arg(skinId));
		expectFalse(SkinThemeData::tokens(skinId, false).dark,
			QStringLiteral("%1 light tokens carry dark=false").arg(skinId));
	}
}

// The alpha form a sheet needs to hold a token at partial opacity. QSS has no
// variables and its rgba() takes three numbers, so without this a sheet had to
// write the palette value out by hand and a token change stopped reaching it.
TEST_CASE(EditorLogicTests, testTokenSubstitutionOffersAnAlphaForm)
{
	const SkinTokens tokens = SkinThemeData::tokens(QStringLiteral("studio"), true);
	const QColor accent(tokens.accent);
	requireTrue(accent.isValid(), "the studio accent token parses as a colour");

	const QString resolved = SkinThemeData::substituteTokens(
		QStringLiteral("QWidget { background: rgba(@ACCENT_RGB@, 0.30); color: @ACCENT@; }"), tokens);

	expectTrue(resolved.contains(QStringLiteral("rgba(%1, %2, %3, 0.30)")
			.arg(accent.red()).arg(accent.green()).arg(accent.blue())),
		"the alpha form expands to the token's three channels, so rgba() gets numbers");
	expectTrue(resolved.contains(QStringLiteral("color: ") + tokens.accent),
		"and the plain form still expands to the hex value");
	expectFalse(resolved.contains(QStringLiteral("_RGB")),
		"the longer sentinel is replaced before the shorter one, or the hex value would be left with _RGB stuck to it");

	// A font family is not a colour and has no channels; asking for its alpha form
	// has to leave the sheet alone rather than produce something that would make
	// the whole rule invalid.
	const QString fontSheet = SkinThemeData::substituteTokens(
		QStringLiteral("QWidget { font-family: \"@FONT@\"; }"), tokens);
	expectTrue(fontSheet.contains(tokens.fontFamily), "the font token still resolves");
}

TEST_CASE(EditorLogicTests, testEverySkinSheetResolvesAllThemeTokens)
{
	QDir repoRoot(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath());
	requireTrue(repoRoot.cdUp(), "skin-token test reaches the tests directory");
	requireTrue(repoRoot.cdUp(), "skin-token test reaches the repository root");
	const QStringList skinIds = SkinThemeData::ids();
	const QRegularExpression unresolved(QStringLiteral("@[A-Z_0-9]+@"));
	for (const QString& skinId : skinIds)
	{
		for (bool dark : { false, true })
		{
			const QString resource = SkinThemeData::qssResource(skinId, dark);
			const QString sourcePath = repoRoot.filePath(
				QStringLiteral("Editor/skins/%1/qss/%2")
					.arg(skinId, QFileInfo(resource).fileName()));
			QFile file(sourcePath);
			expectTrue(file.open(QIODevice::ReadOnly | QIODevice::Text),
				QStringLiteral("loads %1 source sheet").arg(resource));
			const QString resolved = SkinThemeData::substituteTokens(
				QString::fromUtf8(file.readAll()), SkinThemeData::tokens(skinId, dark));
			expectFalse(unresolved.match(resolved).hasMatch(),
				QStringLiteral("%1 leaves no unresolved @TOKEN@ sentinel").arg(resource));
		}
	}
}

TEST_CASE(EditorLogicTests, testEditableValueTextUsesDisplayedDecimalFormatFirst)
{
	const QLocale german(QLocale::German, QLocale::Germany);
	double value = 0.0;
	expectTrue(parseEditableValueText(QStringLiteral("12.345"), german, &value),
		"dot-decimal text parses under a grouping-dot locale");
	expectNear(value, 12.345, 0.000001,
		"dot-decimal text keeps the displayed C-locale meaning");
	expectTrue(parseEditableValueText(QStringLiteral("12,5"), german, &value),
		"system-locale decimal text remains accepted as a fallback");
	expectNear(value, 12.5, 0.000001,
		"system-locale fallback keeps its decimal meaning");
	expectTrue(parseEditableValueText(QStringLiteral("100,125"), german, &value),
		"a decimal comma before three digits parses");
	expectNear(value, 100.125, 0.000001,
		"a decimal comma before three digits is not a thousands separator");
	expectTrue(parseEditableValueText(QStringLiteral("1,000"), QLocale(QLocale::English, QLocale::UnitedStates), &value),
		"a thousands comma parses where the locale writes one");
	expectNear(value, 1000.0, 0.000001, "a thousands comma keeps its meaning in that locale");
}

TEST_CASE(EditorLogicTests, testBenchmarkBatchPlanUsesOnlyComparableFullBatches)
{
	const BenchmarkBatchPlan partial = planBenchmarkBatches(1000, 480);
	expectEqual(partial.timedFrames, 960u,
		"benchmark times only full fixed-size batches");
	expectEqual(partial.tailFrames, 40u,
		"benchmark processes the partial tail outside the timed batches");
	expectEqual(partial.timedFrames + partial.tailFrames, 1000u,
		"benchmark processes every input frame");

	const BenchmarkBatchPlan exact = planBenchmarkBatches(960, 480);
	expectEqual(exact.timedFrames, 960u,
		"batch-aligned benchmark lengths remain unchanged");
	expectEqual(exact.tailFrames, 0u,
		"batch-aligned benchmark lengths leave no tail");

	const BenchmarkBatchPlan shortInput = planBenchmarkBatches(300, 480);
	expectEqual(shortInput.timedFrames, 0u,
		"an input shorter than one batch has no timed batch");
	expectEqual(shortInput.tailFrames, 300u,
		"an input shorter than one batch is all tail");
}

TEST_CASE(EditorLogicTests, testBenchmarkOutputFormatNames)
{
	requireTrue(parseBenchmarkOutputFormat("pcm16") == BenchmarkOutputFormat::Pcm16,
		"pcm16 names 16-bit PCM");
	requireTrue(parseBenchmarkOutputFormat("pcm24") == BenchmarkOutputFormat::Pcm24,
		"pcm24 names 24-bit PCM");
	requireTrue(parseBenchmarkOutputFormat("float32") == BenchmarkOutputFormat::Float32,
		"float32 names 32-bit float");
	requireTrue(!parseBenchmarkOutputFormat("float").has_value() && !parseBenchmarkOutputFormat("PCM16").has_value()
			&& !parseBenchmarkOutputFormat("").has_value(),
		"unknown or differently cased names are refused rather than guessed");
	requireTrue(benchmarkOutputFormatIsInteger(BenchmarkOutputFormat::Pcm16)
			&& benchmarkOutputFormatIsInteger(BenchmarkOutputFormat::Pcm24)
			&& !benchmarkOutputFormatIsInteger(BenchmarkOutputFormat::Float32),
		"only the PCM formats clip at full scale");
}

TEST_CASE(EditorLogicTests, testFileReferenceControllerOwnsPathState)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "file-reference test creates a temporary root");
	QDir root(temp.path());
	requireTrue(root.mkpath(QStringLiteral("config/irs")),
		"file-reference test creates the config dependency directory");
	requireTrue(root.mkpath(QStringLiteral("outside")),
		"file-reference test creates the external directory");
	const QString configPath = root.filePath(QStringLiteral("config/config.txt"));
	const QString impulsePath = root.filePath(QStringLiteral("config/irs/room.wav"));
	QFile impulse(impulsePath);
	requireTrue(impulse.open(QIODevice::WriteOnly),
		"file-reference test creates the resolved dependency");
	impulse.close();

	// The synchronous answer the gallery's policy asks for; the product asks
	// off the UI thread (testFileReferenceControllerChecksPresenceInBackground).
	FileReferenceController::Policy synchronous;
	synchronous.probePresenceInBackground = false;
	FileReferenceController::installPolicy(synchronous);

	FileReferenceController reference(
		ReferenceCardKind::Convolution, QStringLiteral("irs/room.wav"));
	reference.resolveAgainstConfig(configPath);
	ReferenceCardState state = reference.describe(QStringLiteral("No file selected"));
	expectFalse(state.missing, "controller resolves a config-relative reference");
	expectEqual(state.name, QStringLiteral("room.wav"),
		"controller derives the reference display name");
	expectEqual(state.directory, QDir::toNativeSeparators(QStringLiteral("irs")),
		"controller preserves the as-written relative directory");
	expectPath(state.fullPath, impulsePath);

	reference.setWrittenPath(QStringLiteral("irs/missing.wav"));
	reference.resolveAgainstConfig(configPath);
	state = reference.describe(QStringLiteral("No file selected"));
	expectTrue(state.missing, "controller owns and reports an edited missing path");
	expectTrue(state.fullPath.isEmpty(), "missing references do not expose a clickable path");
	FileReferenceController::installPolicy(FileReferenceController::Policy());

	const QString baseDirectory = root.filePath(QStringLiteral("config/deep"));
	const QString farSelection = root.filePath(QStringLiteral("outside/plugin.dll"));
	expectPath(FileReferenceController::displayPathForBaseDirectory(
		baseDirectory, farSelection), farSelection);

	// A picked file becomes the reference by the same rule (the card's VST
	// chooser and chooseExistingFile both go through it).
	reference.adoptChosenFile(farSelection, baseDirectory);
	expectEqual(reference.writtenPath(), QDir::toNativeSeparators(farSelection),
		"a far pick is written absolute");
	expectEqual(reference.resolvedPath(), QDir::toNativeSeparators(farSelection),
		"a pick resolves to the picked file");
	reference.adoptChosenFile(impulsePath, root.filePath(QStringLiteral("config")));
	expectEqual(reference.writtenPath(), QDir::toNativeSeparators(QStringLiteral("irs/room.wav")),
		"a pick beneath the base directory is written relative");
	reference.adoptChosenFile(impulsePath, QString());
	expectEqual(reference.writtenPath(), QDir::toNativeSeparators(impulsePath),
		"a pick without a base directory is written as picked");

	// Both VST rows show a loaded library by one rule (audit #422 TD-56): the
	// cards' climb rule against the VSTPlugins directory, with the absolute
	// fallback keeping the library's own spelling.
	const QString pluginsDirectory = QStringLiteral("C:/Program Files/EqualizerAPO/VSTPlugins");
	expectEqual(FileReferenceController::displayPathForLibrary(
		QStringLiteral("C:\\Program Files\\EqualizerAPO\\VSTPlugins\\Comp\\comp.dll"), pluginsDirectory),
		QStringLiteral("Comp\\comp.dll"), "a library beneath VSTPlugins is shown relative");
	expectEqual(FileReferenceController::displayPathForLibrary(
		QStringLiteral("C:\\Program Files\\EqualizerAPO\\Shared\\comp.dll"), pluginsDirectory),
		QStringLiteral("..\\Shared\\comp.dll"), "one level above VSTPlugins is still relative");
	expectEqual(FileReferenceController::displayPathForLibrary(
		QStringLiteral("C:/Program Files/Common Files/VST3/comp.vst3"), pluginsDirectory),
		QStringLiteral("C:/Program Files/Common Files/VST3/comp.vst3"),
		"a far library keeps its own spelling");
	expectEqual(FileReferenceController::displayPathForLibrary(QString(), pluginsDirectory), QString(),
		"no library shows no path");
}

// The product's describe() does not touch the file system (audit #467 TD-59):
// until askPresence has an answer the card is checking, never missing and
// never a confirmed file; an empty reference is missing without a question.
TEST_CASE(EditorLogicTests, testFileReferenceControllerChecksPresenceInBackground)
{
	QTemporaryDir temp;
	requireTrue(temp.isValid(), "presence test creates a temporary root");
	const QString impulsePath = QDir(temp.path()).filePath(QStringLiteral("room.wav"));
	QFile impulse(impulsePath);
	requireTrue(impulse.open(QIODevice::WriteOnly), "presence test creates the file");
	impulse.close();

	FileReferenceController reference(ReferenceCardKind::Convolution, QStringLiteral("room.wav"));
	reference.resolveAgainstConfig(QDir(temp.path()).filePath(QStringLiteral("config.txt")));
	const ReferenceCardState state = reference.describe(QStringLiteral("No file selected"));
	expectTrue(state.checking, "an existing file is checking until the background answer");
	expectFalse(state.missing, "checking is not missing");
	expectTrue(state.fullPath.isEmpty(), "checking exposes no confirmed path");
	expectEqual(state.name, QStringLiteral("room.wav"), "the name is shown while checking");

	FileReferenceController empty(ReferenceCardKind::Convolution, QString());
	const ReferenceCardState emptyState = empty.describe(QStringLiteral("No file selected"));
	expectTrue(emptyState.missing, "an empty reference is missing at once");
	expectFalse(emptyState.checking, "and nothing is asked about it");
}

// The flow the convolution cards hand to the controller (audit #467 TD-40):
// typed text commits once, and resolution follows the attached configuration.
TEST_CASE(EditorLogicTests, testFileReferenceControllerCommitsForItsCard)
{
	FileReferenceController reference(ReferenceCardKind::Convolution, QStringLiteral("irs/room.wav"));
	expectTrue(reference.resolvedAbsolutePath().isEmpty(), "without a configuration nothing resolves");

	QString configPath = QStringLiteral("C:/EqualizerAPO/config/config.txt");
	int commits = 0;
	reference.attach([&configPath]() { return configPath; }, [&commits]() { ++commits; });
	expectPath(QDir::fromNativeSeparators(reference.resolvedAbsolutePath()),
		QStringLiteral("C:/EqualizerAPO/config/irs/room.wav"));

	reference.commitWrittenPath(QStringLiteral("  other.wav "));
	expectEqual(commits, 1, "typed text commits once");
	expectEqual(reference.writtenPath(), QStringLiteral("other.wav"), "the typed text is trimmed");
	configPath = QStringLiteral("D:/Other/config.txt");
	expectPath(QDir::fromNativeSeparators(reference.resolvedAbsolutePath()), QStringLiteral("D:/Other/other.wav"));
}

TEST_CASE(EditorLogicTests, testAnalysisWorkerRecovery)
{
	bool failurePublished = false;
	try
	{
		const bool succeeded = AnalysisWorkerRecovery::run(
			[] { throw std::bad_alloc(); },
			[&](const char*) { failurePublished = true; });
		expectFalse(succeeded, "failed analysis iteration reported success");
	}
	catch (...)
	{
		harness.fail("analysis iteration exception escaped and would stop the worker");
	}
	expectTrue(failurePublished, "analysis failure was not published");

	bool nextIterationRan = false;
	const bool recovered = AnalysisWorkerRecovery::run(
		[&] { nextIterationRan = true; },
		[](const char*) {});
	expectTrue(recovered, "next analysis iteration did not recover");
	expectTrue(nextIterationRan, "analysis worker did not accept work after a failure");
}

TEST_CASE(EditorLogicTests, testMemoryHelperConstructReleasesStorageWhenConstructorThrows)
{
	struct ThrowingConstructor
	{
		ThrowingConstructor()
		{
			throw std::runtime_error("constructor failure");
		}
	};

	// The counters live in AlignedMemory itself; this binary links Common.lib
	// whole-archive and therefore cannot substitute its own alloc()/free().
	AlignedMemory::resetAllocationCountsForTesting();
	bool threw = false;
	try
	{
		AlignedMemory::construct<ThrowingConstructor>();
	}
	catch (const std::runtime_error&)
	{
		threw = true;
	}

	expectTrue(threw, "construct propagates a constructor exception");
	expectEqual((int)AlignedMemory::allocationCountForTesting(), 1, "construct allocates storage once");
	expectEqual((int)AlignedMemory::freeCountForTesting(), 1, "construct releases storage when construction fails");
}
