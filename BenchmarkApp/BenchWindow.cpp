/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchWindow.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QPainter>

#include "DeviceSelector/DeviceCaption.h"
#include "DeviceSelector/DisclosureHeader.h"
#include "DeviceSelector/SkinButton.h"
#include "platform/qt/HoverProgress.h"
#include "skins/BenchSkinPainter.h"

namespace
{
QString benchText(const char* text)
{
	return QCoreApplication::translate("Bench", text);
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
	measure = new SkinButton(benchText("Measure"), true, this);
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
	saveResponse = new SkinButton(benchText("Save impulse response..."), false, this);
	saveRecord = new SkinButton(benchText("Save record..."), false, this);
	actions->addWidget(saveResponse);
	actions->addWidget(saveRecord);
	actions->addStretch(1);
	column->addLayout(actions);

	conditionsHeader = new DisclosureHeader(this);
	conditionsHeader->setTitle(benchText("Conditions"));
	column->addWidget(conditionsHeader);

	conditions = new BenchBare(this);
	QHBoxLayout* form = new QHBoxLayout(conditions);
	form->setContentsMargins(26, 0, 0, 4);
	form->setSpacing(8);
	const auto addChoice = [&](const QString& caption, const QString& choice) {
		form->addWidget(new QLabel(caption, conditions));
		QComboBox* combo = new QComboBox(conditions);
		combo->addItem(choice);
		form->addWidget(combo);
		form->addSpacing(14);
	};
	addChoice(benchText("Length"), benchText("%1 seconds").arg(30));
	addChoice(benchText("Test signal"), benchText("Sine sweep"));
	addChoice(benchText("Buffer"), benchText("As the device asks (%1 samples)").arg(480));
	form->addStretch(1);
	column->addWidget(conditions);
	conditions->hide();
	connect(conditionsHeader, &DisclosureHeader::toggled, conditions, &QWidget::setVisible);

	column->addStretch(1);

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
	chart->setVisible(scene.stage != BenchScene::Stage::Failed && scene.stage != BenchScene::Stage::Loading);
	readouts->setVisible(!scene.readouts.isEmpty());
	const bool running = scene.stage == BenchScene::Stage::Running;
	progress->setVisible(running || scene.stage == BenchScene::Stage::Loading);
	measure->setText(running || scene.stage == BenchScene::Stage::Loading ? benchText("Stop") : benchText("Measure"));
	saveResponse->setEnabled(scene.stage == BenchScene::Stage::Idle || scene.stage == BenchScene::Stage::Done);
	saveRecord->setEnabled(scene.stage == BenchScene::Stage::Done);
}

void BenchWindow::openConditions()
{
	conditionsHeader->setChecked(true);
	conditions->show();
}

void BenchWindow::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	BenchSkinPainter::active()->paintGround(painter, rect(), DeviceSkinPainter::activeTokens());
}
