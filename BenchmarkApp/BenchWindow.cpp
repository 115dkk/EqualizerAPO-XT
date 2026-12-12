/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchWindow.h"

#include <cmath>

#include <QBoxLayout>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>

#include "BenchRunner.h"
#include "diagnostics/benchmark/MeasurementRecord.h"
#include "version.h"

#include "DeviceSelector/DeviceCaption.h"
#include "DeviceSelector/DisclosureHeader.h"
#include "DeviceSelector/SkinButton.h"
#include "platform/qt/HoverProgress.h"
#include "skins/BenchSkinPainter.h"

namespace
{
}

namespace
{
QVector<BenchLineNote> lineNotes(const std::vector<eapo::bench::ConfigLineNote>& notes)
{
	QVector<BenchLineNote> list;
	for (const eapo::bench::ConfigLineNote& note : notes)
	{
		list.append(BenchLineNote{ QString::fromStdWString(note.file), note.line, QString::fromStdWString(note.text),
			QString::fromStdWString(note.statement) });
	}
	return list;
}
}

BenchPart::BenchPart(Kind partKind, QWidget* parent)
	: QWidget(parent), kind(partKind)
{
	setAttribute(Qt::WA_NoSystemBackground, true);
	hover = new HoverProgress(this, [this]() {
		update();
	});
}

void BenchPart::setScene(const BenchScene* newScene)
{
	scene = newScene;
	updateGeometry();
	update();
}

QSize BenchPart::sizeHint() const
{
	const BenchSkinPainter* skin = BenchSkinPainter::active();
	switch (kind)
	{
	case Kind::Subject:
		return QSize(scene != nullptr ? skin->subjectWidth(scene->subject, font(), DeviceSkinPainter::activeTokens()) : 200,
			skin->subjectHeight(font()));
	case Kind::Progress:
		return QSize(600, skin->progressHeight(font()));
	case Kind::Chart:
		return QSize(600, skin->chartHeight());
	default:
		return QSize(600, heightForWidth(600));
	}
}

QSize BenchPart::minimumSizeHint() const
{
	return QSize(kind == Kind::Subject ? sizeHint().width() : 320, kind == Kind::Readouts ? 0 : sizeHint().height());
}

bool BenchPart::hasHeightForWidth() const
{
	return kind == Kind::Readouts;
}

int BenchPart::heightForWidth(int width) const
{
	if (kind != Kind::Readouts)
		return sizeHint().height();
	const int count = scene != nullptr ? int(scene->readouts.size()) : 0;
	return BenchSkinPainter::active()->readoutsHeight(width, count, font());
}

void BenchPart::paintEvent(QPaintEvent*)
{
	if (scene == nullptr)
		return;
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	const BenchSkinPainter* skin = BenchSkinPainter::active();
	const SkinTokens& tokens = DeviceSkinPainter::activeTokens();
	switch (kind)
	{
	case Kind::Subject:
		skin->paintSubject(painter, rect(), scene->subject, font(), tokens);
		break;
	case Kind::Progress:
		skin->paintProgress(painter, rect(), scene->progress, scene->progressText, font(), tokens);
		break;
	case Kind::Chart:
	{
		BenchChartState state = scene->chart;
		state.hover = hover->value();
		skin->paintChart(painter, rect(), state, font(), tokens);
		break;
	}
	case Kind::Readouts:
		skin->paintReadouts(painter, rect(), scene->readouts, font(), tokens);
		break;
	}
}

void BenchPart::enterEvent(QEnterEvent* event)
{
	if (kind == Kind::Chart)
		hover->animateTo(1.0, 150);
	QWidget::enterEvent(event);
}

void BenchPart::leaveEvent(QEvent* event)
{
	if (kind == Kind::Chart)
		hover->animateTo(0.0, 110);
	QWidget::leaveEvent(event);
}

BenchBare::BenchBare(QWidget* parent)
	: QWidget(parent)
{
	setAttribute(Qt::WA_NoSystemBackground, true);
}

void BenchBare::paintEvent(QPaintEvent*)
{
}

BenchVerdict::BenchVerdict(QWidget* parent)
	: QWidget(parent)
{
	setAttribute(Qt::WA_NoSystemBackground, true);
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

void BenchVerdict::setState(const DevicePanelState& newState)
{
	state = newState;
	updateGeometry();
	update();
}

bool BenchVerdict::hasHeightForWidth() const
{
	return true;
}

int BenchVerdict::heightForWidth(int width) const
{
	return DeviceSkinPainter::active()->panelHeight(width, state, font(), DeviceSkinPainter::activeTokens());
}

QSize BenchVerdict::sizeHint() const
{
	return QSize(600, heightForWidth(600));
}

void BenchVerdict::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	DeviceSkinPainter::active()->paintPanel(painter, rect(), state, font(), DeviceSkinPainter::activeTokens());
}

BenchWindow::BenchWindow(QWidget* parent)
	: QDialog(parent)
{
	// A window of its own, not a dialog over something: it can be minimized
	// and has no "?" button.
	setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint
		| Qt::WindowCloseButtonHint);
	setWindowTitle(QStringLiteral("EQ APO XT Benchmark"));
	const BenchSkinPainter* skin = BenchSkinPainter::active();

	QVBoxLayout* column = new QVBoxLayout(this);
	column->setContentsMargins(skin->windowMargins());
	column->setSpacing(skin->partGap());

	QHBoxLayout* head = new QHBoxLayout;
	head->setSpacing(18);
	subject = new BenchPart(BenchPart::Kind::Subject, this);
	subject->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	head->addWidget(subject, 0, Qt::AlignVCenter);
	measure = new SkinButton(Bench::tr("Measure"), true, this);
	head->addWidget(measure, 0, Qt::AlignVCenter);
	head->addStretch(1);
	column->addLayout(head);

	verdict = new BenchVerdict(this);
	column->addWidget(verdict);

	progress = new BenchPart(BenchPart::Kind::Progress, this);
	progress->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	column->addWidget(progress);

	chart = new BenchPart(BenchPart::Kind::Chart, this);
	chart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	column->addWidget(chart);

	readouts = new BenchPart(BenchPart::Kind::Readouts, this);
	QSizePolicy readoutPolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	readoutPolicy.setHeightForWidth(true);
	readouts->setSizePolicy(readoutPolicy);
	column->addWidget(readouts);

	QHBoxLayout* actions = new QHBoxLayout;
	actions->setSpacing(10);
	saveResponse = new SkinButton(Bench::tr("Save impulse response..."), false, this);
	saveRecord = new SkinButton(Bench::tr("Save record..."), false, this);
	actions->addWidget(saveResponse);
	actions->addWidget(saveRecord);
	actions->addStretch(1);
	column->addLayout(actions);

	notice = new BenchVerdict(this);
	column->addWidget(notice);
	notice->hide();

	conditionsHeader = new DisclosureHeader(this);
	conditionsHeader->setTitle(Bench::tr("Conditions"));
	column->addWidget(conditionsHeader);

	conditions = new BenchBare(this);
	QHBoxLayout* form = new QHBoxLayout(conditions);
	form->setContentsMargins(26, 0, 0, 4);
	form->setSpacing(8);
	const auto addChoice = [&](const QString& caption, QLabel** label = nullptr) {
		QLabel* text = new QLabel(caption, conditions);
		form->addWidget(text);
		if (label != nullptr)
			*label = text;
		QComboBox* combo = new QComboBox(conditions);
		form->addWidget(combo);
		form->addSpacing(14);
		return combo;
	};
	lengthChoice = addChoice(Bench::tr("Length"));
	for (int seconds : { 10, 30, 60, 300 })
		lengthChoice->addItem(Bench::tr("%1 seconds").arg(seconds), seconds);
	lengthChoice->setCurrentIndex(1);
	// Only where the user chooses the buffer: an endpoint's is Windows' own.
	bufferChoice = addChoice(Bench::tr("Buffer"), &bufferLabel);
	bufferChoice->addItem(Bench::tr("As the device asks (%1 samples)").arg(480), 0);
	limitChoice = addChoice(Bench::tr("Impulse response up to"));
	for (int seconds : { 5, 10, 30, 60 })
		limitChoice->addItem(Bench::tr("%1 seconds").arg(seconds), seconds);
	limitChoice->setCurrentIndex(1);
	form->addStretch(1);
	column->addWidget(conditions);
	conditions->hide();
	connect(conditionsHeader, &DisclosureHeader::toggled, conditions, &QWidget::setVisible);

	column->addStretch(1);

	connect(measure, &QAbstractButton::clicked, this, &BenchWindow::measureClicked);
	connect(saveResponse, &QAbstractButton::clicked, this, &BenchWindow::saveResponseClicked);
	connect(saveRecord, &QAbstractButton::clicked, this, &BenchWindow::saveRecordClicked);

	// After the last window-flag change: the chrome creates the native window.
	DeviceCaption::mount(this);
}

void BenchWindow::setScene(const BenchScene& newScene)
{
	scene = newScene;
	subject->setScene(&scene);
	chart->setScene(&scene);
	progress->setScene(&scene);
	readouts->setScene(&scene);
	verdict->setState(scene.verdict);
	verdict->setVisible(!scene.verdict.title.isEmpty());
	notice->setState(scene.notice);
	notice->setVisible(!scene.notice.title.isEmpty());
	const bool loading = scene.stage == BenchScene::Stage::Loading;
	const bool running = scene.stage == BenchScene::Stage::Running;
	const bool busy = loading || running || scene.saving;
	chart->setVisible(scene.stage != BenchScene::Stage::Failed && !loading);
	readouts->setVisible(!scene.readouts.isEmpty());
	progress->setVisible(busy);
	measure->setText(busy ? Bench::tr("Stop") : scene.reconnect ? Bench::tr("Reconnect") : Bench::tr("Measure"));
	// A configuration that is loading cannot be interrupted: the engine
	// returns when it has read it.
	measure->setEnabled(!loading && (scene.subject.hasDevice() || scene.reconnect));
	const bool measurable = scene.stage == BenchScene::Stage::Idle || scene.stage == BenchScene::Stage::Done;
	saveResponse->setEnabled(!busy && measurable && scene.subject.hasDevice());
	saveRecord->setEnabled(!busy && (runner == nullptr ? scene.stage == BenchScene::Stage::Done : scene.recordable));
	if (lengthChoice != nullptr)
	{
		lengthChoice->setEnabled(!busy);
		bufferChoice->setEnabled(!busy);
		limitChoice->setEnabled(!busy);
	}
}

void BenchWindow::setReconnect(std::function<BenchTarget()> resolve)
{
	reconnect = std::move(resolve);
}

void BenchWindow::openConditions()
{
	conditionsHeader->setChecked(true);
	conditions->show();
}

void BenchWindow::setTarget(const BenchTarget& newTarget)
{
	target = newTarget;
	if (runner == nullptr)
	{
		runner = new BenchRunner(this);
		connect(runner, &BenchRunner::sessionFinished, this, &BenchWindow::sessionFinished);
		connect(runner, &BenchRunner::responseFinished, this, &BenchWindow::responseFinished);
		pollTimer = new QTimer(this);
		pollTimer->setInterval(50);
		connect(pollTimer, &QTimer::timeout, this, &BenchWindow::poll);
	}

	bufferChoice->clear();
	if (target.deviceBufferFrames != 0)
		bufferChoice->addItem(Bench::tr("As the device asks (%1 samples)").arg(target.deviceBufferFrames), 0);
	for (unsigned frames : { 64u, 128u, 256u, 512u, 1024u, 2048u, 4096u })
		bufferChoice->addItem(Bench::tr("%1 samples").arg(frames), frames);
	if (target.deviceBufferFrames == 0)
		bufferChoice->setCurrentIndex(3);
	bufferChoice->setVisible(target.asio);
	bufferLabel->setVisible(target.asio);

	runBufferFrames = chosenBufferFrames();
	runSeconds = lengthChoice->currentData().toDouble();
	setScene(restingScene());
}

unsigned BenchWindow::chosenBufferFrames() const
{
	const unsigned chosen = target.asio ? bufferChoice->currentData().toUInt() : 0;
	return chosen != 0 ? chosen : target.bufferFrames();
}

// The window before anything was measured.
BenchScene BenchWindow::restingScene() const
{
	BenchScene s;
	s.subject = BenchScenes::subject(target.configName, QString::fromStdWString(target.setup.connectionName),
		QString::fromStdWString(target.setup.deviceName), unsigned(target.setup.sampleRate), target.setup.outputChannelCount,
		runBufferFrames);
	const double limitMs = target.setup.sampleRate > 0.0f ? runBufferFrames * 1000.0 / target.setup.sampleRate : 10.0;
	s.chart = BenchScenes::chart({}, false, limitMs, runSeconds);
	if (!target.deviceFound)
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

BenchFigures BenchWindow::figuresOf(const eapo::bench::SessionResult& result) const
{
	BenchFigures f;
	f.limitMs = result.limitSeconds * 1000.0;
	f.seconds = runSeconds;
	f.buffers = qint64(result.statistics.count);
	f.measuredSeconds = f.buffers * result.limitSeconds;
	f.buffersOver = qint64(result.batchesOverLimit);
	f.meanMs = result.statistics.mean * 1000.0;
	f.slowestMs = result.statistics.max * 1000.0;
	f.cpuPercent = result.coreLoad * 100.0;
	f.ended = true;
	f.memoryMb = result.peakMemoryBytes / (1024.0 * 1024.0);
	f.delaySamples = result.latencyFrames;
	f.sampleRate = target.setup.sampleRate;
	f.hasPeak = result.output.peak > 0.0f;
	f.peakDb = f.hasPeak ? 20.0 * std::log10(double(result.output.peak)) : 0.0;
	f.clipped = qint64(result.output.samplesAboveFullScale);
	f.asio = target.asio;
	return f;
}

void BenchWindow::showEvent(QShowEvent* event)
{
	QDialog::showEvent(event);
	if (runner != nullptr && !startedOnce)
	{
		startedOnce = true;
		QTimer::singleShot(0, this, &BenchWindow::startMeasurement);
	}
}

// Esc closes a dialog. This is a window of its own with a measurement
// running in it, so the key is left alone.
void BenchWindow::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Escape)
	{
		event->ignore();
		return;
	}
	QDialog::keyPressEvent(event);
}

void BenchWindow::closeEvent(QCloseEvent* event)
{
	if (runner != nullptr)
	{
		pollTimer->stop();
		runner->shutdown();
	}
	QDialog::closeEvent(event);
}

void BenchWindow::measureClicked()
{
	if (runner == nullptr)
		return;
	if (runner->busy())
		runner->stop();
	else if (!target.deviceFound && reconnect)
	{
		setTarget(reconnect());
		startMeasurement();
	}
	else
		startMeasurement();
}

void BenchWindow::startMeasurement()
{
	if (runner == nullptr || runner->busy() || !target.deviceFound)
		return;
	runBufferFrames = chosenBufferFrames();
	runSeconds = lengthChoice->currentData().toDouble();

	eapo::bench::SessionRequest request;
	request.setup = target.setup;
	request.bufferFrames = runBufferFrames;
	request.seconds = runSeconds;

	BenchScene s = restingScene();
	s.stage = BenchScene::Stage::Loading;
	s.progressText = BenchScenes::loadingText();
	setScene(s);
	runner->startSession(request);
	pollTimer->start();
}

void BenchWindow::poll()
{
	if (runner == nullptr || !runner->busy())
		return;
	if (scene.saving)
	{
		scene.progress = runner->responseProgress();
		scene.progressText = BenchScenes::responseProgressText(scene.progress);
		progress->update();
		return;
	}
	const BenchRunner::Live live = runner->live();
	if (!live.measuring)
		return;

	const double sampleRate = target.setup.sampleRate;
	const double limitSeconds = sampleRate > 0.0 ? runBufferFrames / sampleRate : 0.0;
	BenchFigures f;
	f.limitMs = limitSeconds * 1000.0;
	f.seconds = runSeconds;
	f.buffers = live.buffersDone;
	f.measuredSeconds = live.buffersDone * limitSeconds;
	f.buffersOver = live.buffersOver;
	f.meanMs = live.buffersDone > 0 ? live.busySeconds * 1000.0 / live.buffersDone : 0.0;
	f.slowestMs = live.slowestSeconds * 1000.0;
	f.cpuPercent = f.measuredSeconds > 0.0 ? live.busySeconds * 100.0 / f.measuredSeconds : 0.0;
	f.sampleRate = sampleRate;
	f.asio = target.asio;

	BenchScene s = restingScene();
	s.stage = BenchScene::Stage::Running;
	s.chart = BenchScenes::chart(live.slotMs, true, f.limitMs, runSeconds);
	s.progress = runSeconds > 0.0 ? qBound(0.0, f.measuredSeconds / runSeconds, 1.0) : 0.0;
	s.progressText = BenchScenes::progressText(f.measuredSeconds, runSeconds);
	s.readouts = BenchScenes::readouts(f);
	setScene(s);
}

void BenchWindow::sessionFinished()
{
	pollTimer->stop();
	const eapo::bench::SessionResult& result = runner->session();
	BenchScene s = restingScene();
	if (!result.loaded && !result.stopped)
	{
		s.stage = BenchScene::Stage::Failed;
		const QString error = QString::fromStdWString(result.loadError);
		const bool fileItself = !eapo::bench::configurationReadError(target.setup.customPath).empty();
		const BenchLineNote failure{ QString::fromStdWString(result.loadFailure.file), result.loadFailure.line, error };
		s.verdict = fileItself ? BenchScenes::unreadable(error) : BenchScenes::refused(failure, target.configName);
		setScene(s);
		emit settled();
		return;
	}

	const BenchFigures f = figuresOf(result);
	if (f.buffers == 0)
	{
		// Stopped before the first buffer: there is nothing to show.
		setScene(s);
		emit settled();
		return;
	}
	const BenchRunner::Live live = runner->live();
	s.stage = BenchScene::Stage::Done;
	s.chart = BenchScenes::chart(live.slotMs, false, f.limitMs, runSeconds);
	s.readouts = BenchScenes::readouts(f);
	if (result.stopped)
		s.verdict = BenchScenes::stopped(f);
	else
	{
		s.verdict = BenchScenes::verdict(f, result.verdict.dropouts, result.verdict.tight, result.verdict.clipping);
		BenchScenes::noteSkipped(s.verdict, lineNotes(result.skippedLines));
		s.recordable = true;
		measuredAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
	}
	setScene(s);
	emit settled();
}

void BenchWindow::setLength(int seconds)
{
	const int index = lengthChoice->findData(seconds);
	if (index >= 0)
		lengthChoice->setCurrentIndex(index);
}

void BenchWindow::saveResponseClicked()
{
	if (runner == nullptr || runner->busy() || !target.deviceFound)
		return;
	const QFileInfo config(target.configPath);
	const QString suggested = QDir(config.absolutePath()).filePath(config.completeBaseName() + QStringLiteral("-response.wav"));
	const QString path = QFileDialog::getSaveFileName(this, Bench::tr("Save impulse response"), suggested,
		Bench::tr("WAV files (*.wav)"));
	if (!path.isEmpty())
		saveResponseTo(path);
}

void BenchWindow::saveResponseTo(const QString& path)
{
	if (runner == nullptr || runner->busy() || !target.deviceFound)
		return;
	runBufferFrames = runBufferFrames != 0 ? runBufferFrames : chosenBufferFrames();
	responseFolder = QFileInfo(path).absolutePath();
	responseLimitSeconds = limitChoice->currentData().toDouble();
	eapo::bench::ImpulseRequest request;
	request.setup = target.setup;
	request.bufferFrames = runBufferFrames;
	request.maxSeconds = responseLimitSeconds;

	measuredScene = scene;
	measuredScene.notice = DevicePanelState();
	BenchScene s = measuredScene;
	s.saving = true;
	s.progress = 0.0;
	s.progressText = BenchScenes::responseProgressText(0.0);
	setScene(s);
	runner->startResponse(request, path);
	pollTimer->start();
}

void BenchWindow::responseFinished()
{
	pollTimer->stop();
	const BenchRunner::ResponseOutcome& outcome = runner->response();
	BenchScene s = measuredScene;
	if (outcome.saved)
	{
		const bool inPlace = QDir(responseFolder) == QDir(QFileInfo(target.configPath).absolutePath());
		s.notice = BenchScenes::responseSaved(outcome.includeName, inPlace, outcome.reachedLimit, responseLimitSeconds);
		// Once on a screen: the measurement above already names them.
		if (!BenchScenes::namesSkipped(s.verdict))
			BenchScenes::noteSkipped(s.notice, lineNotes(outcome.skippedLines));
	}
	else if (outcome.tooLong)
		s.notice = BenchScenes::responseTooLong();
	else if (outcome.diskFull)
		s.notice = BenchScenes::responseDiskFull(outcome.requiredBytes);
	else if (!outcome.stopped)
		s.notice = BenchScenes::saveFailed(outcome.error);
	setScene(s);
	emit settled();
}

void BenchWindow::saveRecordClicked()
{
	if (runner == nullptr || runner->busy() || !scene.recordable)
		return;
	const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
	const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
		.filePath(QStringLiteral("benchmark-%1-%2.json").arg(QFileInfo(target.configPath).completeBaseName(), stamp));
	const QString path = QFileDialog::getSaveFileName(this, Bench::tr("Save record"), suggested, Bench::tr("JSON files (*.json)"));
	if (!path.isEmpty())
		saveRecordTo(path);
}

bool BenchWindow::saveRecordTo(const QString& path)
{
	if (runner == nullptr || runner->busy() || !scene.recordable)
		return false;
	eapo::bench::RecordSubject record;
	record.configPath = target.configPath.toStdWString();
	record.deviceName = target.setup.deviceName;
	record.connectionName = target.setup.connectionName;
	record.deviceGuid = target.setup.deviceGuid;
	record.deviceKind = target.deviceKind.toStdWString();
	record.sampleRate = unsigned(target.setup.sampleRate);
	record.channels = target.setup.outputChannelCount;
	record.bufferFrames = runBufferFrames;
	record.seconds = runSeconds;
	record.productVersion = eapoDisplayVersionW();
	record.measuredAtUtc = measuredAtUtc.toStdWString();
	const std::string json = eapo::bench::recordJson(record, runner->session());

	BenchScene s = scene;
	QFile file(path);
	const bool written = file.open(QIODevice::WriteOnly | QIODevice::Truncate)
		&& file.write(json.data(), qint64(json.size())) == qint64(json.size());
	s.notice = written ? BenchScenes::recordSaved(QFileInfo(path).fileName()) : BenchScenes::saveFailed(file.errorString());
	setScene(s);
	return written;
}

void BenchWindow::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	BenchSkinPainter::active()->paintGround(painter, rect(), DeviceSkinPainter::activeTokens());
}

bool BenchWindow::isBusy() const
{
	return runner != nullptr && runner->busy();
}
