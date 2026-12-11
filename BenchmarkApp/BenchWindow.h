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

#include <QDialog>
#include <QWidget>

#include "BenchModel.h"

class DisclosureHeader;
class HoverProgress;
class QVBoxLayout;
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

	void setScene(const BenchScene& scene);
	// For the shots: the conditions section unfolded.
	void openConditions();

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	BenchScene scene;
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
