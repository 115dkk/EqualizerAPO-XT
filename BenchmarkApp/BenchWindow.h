/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The benchmark window. From the top: what is measured and the Measure
	button, the verdict, the time each block took, the numbers, and what can
	be saved. Every part is painted by the active skin; the window owns the
	arrangement, which is the same in every skin.
*/

#pragma once

#include <functional>

#include <QDialog>
#include <QWidget>

#include "BenchModel.h"
#include "BenchScenes.h"
#include "BenchTarget.h"
#include "diagnostics/benchmark/MeasurementSession.h"

class BenchRunner;
class DisclosureHeader;
class HoverProgress;
class QComboBox;
class QLabel;
class QTimer;
class SkinButton;

// A part whose pixels belong to BenchSkinPainter. Which method paints it is
// the part's kind.
class BenchPart : public QWidget
{
	Q_OBJECT

public:
	enum class Kind
	{
		Subject,
		Progress,
		Chart,
		Readouts
	};

	BenchPart(Kind kind, QWidget* parent = nullptr);

	void setScene(const BenchScene* scene);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override;
	int heightForWidth(int width) const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;

private:
	Kind kind;
	const BenchScene* scene = nullptr;
	HoverProgress* hover = nullptr;
};

// A container that paints nothing, so the window's ground shows through it.
// A plain QWidget takes the sheets' QWidget background as an opaque box.
class BenchBare : public QWidget
{
	Q_OBJECT

public:
	explicit BenchBare(QWidget* parent = nullptr);

protected:
	void paintEvent(QPaintEvent* event) override;
};

// The panel that carries the verdict's sentences (DeviceSkinPainter's panel).
class BenchVerdict : public QWidget
{
	Q_OBJECT

public:
	explicit BenchVerdict(QWidget* parent = nullptr);

	void setState(const DevicePanelState& state);
	bool hasHeightForWidth() const override;
	int heightForWidth(int width) const override;
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	DevicePanelState state;
};

class BenchWindow : public QDialog
{
	Q_OBJECT

public:
	explicit BenchWindow(QWidget* parent = nullptr);

	// A canned scene, for the shots. Nothing is measured.
	void setScene(const BenchScene& scene);
	// For the shots: the conditions section unfolded.
	void openConditions();
	// What to measure. The first measurement starts when the window shows.
	void setTarget(const BenchTarget& target);
	// How to look for the device again when it was not found.
	void setReconnect(std::function<BenchTarget()> resolve);

	// What the two Save buttons do once a file is chosen. The probe calls
	// them with its own paths.
	void setLength(int seconds);
	void saveResponseTo(const QString& wavPath);
	bool saveRecordTo(const QString& jsonPath);
	bool isBusy() const;

signals:
	// A measurement or a save has ended and the window shows what it came to.
	void settled();

protected:
	void paintEvent(QPaintEvent* event) override;
	void showEvent(QShowEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void closeEvent(QCloseEvent* event) override;

private:
	void measureClicked();
	void startMeasurement();
	void poll();
	void sessionFinished();
	void saveResponseClicked();
	void responseFinished();
	void saveRecordClicked();
	unsigned chosenBufferFrames() const;
	BenchScene restingScene() const;
	BenchFigures figuresOf(const eapo::bench::SessionResult& result) const;

	BenchScene scene;
	// Null in the shots: the window then only shows what setScene gave it.
	BenchRunner* runner = nullptr;
	QTimer* pollTimer = nullptr;
	BenchTarget target;
	std::function<BenchTarget()> reconnect;
	bool startedOnce = false;
	// The conditions of the run that is shown.
	unsigned runBufferFrames = 0;
	double runSeconds = 30.0;
	QString measuredAtUtc;
	// The measured scene a save's progress is shown over.
	BenchScene measuredScene;
	QString responseFolder;
	double responseLimitSeconds = 10.0;
	QComboBox* lengthChoice = nullptr;
	QComboBox* bufferChoice = nullptr;
	QLabel* bufferLabel = nullptr;
	QComboBox* limitChoice = nullptr;
	BenchVerdict* notice = nullptr;
	BenchPart* subject = nullptr;
	SkinButton* measure = nullptr;
	BenchVerdict* verdict = nullptr;
	BenchPart* progress = nullptr;
	BenchPart* chart = nullptr;
	BenchPart* readouts = nullptr;
	SkinButton* saveResponse = nullptr;
	SkinButton* saveRecord = nullptr;
	DisclosureHeader* conditionsHeader = nullptr;
	QWidget* conditions = nullptr;
};
