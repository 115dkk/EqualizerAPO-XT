/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SegmentedControl.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QVariantAnimation>

#include "platform/qt/MotionPreference.h"
#include <QtMath>

#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"

QRectF SegmentedControlState::segmentRect(double index) const
{
	if (labels.isEmpty())
		return QRectF(rect);
	return cellRect(QRectF(rect), int(labels.size()), axis, index, risingScale);
}

QRectF SegmentedControlState::cellRect(const QRectF& rect, int count, Qt::Orientation axis, double index,
	bool risingScale)
{
	if (count <= 0)
		return rect;
	if (axis == Qt::Vertical)
	{
		const double height = rect.height() / static_cast<double>(count);
		const double row = risingScale ? (count - 1) - index : index;
		return QRectF(rect.left(), rect.top() + row * height, rect.width(), height);
	}
	const double width = rect.width() / static_cast<double>(count);
	return QRectF(rect.left() + index * width, rect.top(), width, rect.height());
}

SegmentedControl::SegmentedControl(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("SegmentedControl"));
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
	setAttribute(Qt::WA_Hover, true);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	// A skin may lay the options out differently (ISkin::segmentedControlAxis)
	// and ask for a different size, so a skin switch asks for geometry again.
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		updateGeometry();
		update();
	});
}

void SegmentedControl::setLabels(const QStringList& labels)
{
	segmentLabels = labels;
	if (selected >= segmentLabels.size())
		selected = segmentLabels.isEmpty() ? 0 : segmentLabels.size() - 1;
	selectionPosition = selected;
	hovered = -1;
	pressed = -1;
	updateGeometry();
	update();
}

const QStringList& SegmentedControl::labels() const
{
	return segmentLabels;
}

void SegmentedControl::setCurrentIndex(int index)
{
	if (segmentLabels.isEmpty())
		return;
	const int bounded = qBound(0, index, segmentLabels.size() - 1);
	if (bounded == selected)
		return;
	selected = bounded;
	animateSelectionTo(selected);
	update();
	emit currentIndexChanged(selected);
}

int SegmentedControl::currentIndex() const
{
	return selected;
}

void SegmentedControl::setRisingScale(bool risingScaleValue)
{
	rising = risingScaleValue;
	update();
}

bool SegmentedControl::risingScale() const
{
	return rising;
}

int SegmentedControl::captionSpacing() const
{
	return SkinManager::instance()->segmentedControlAxis(int(segmentLabels.size())) == Qt::Vertical ? 3 : 6;
}

QSize SegmentedControl::sizeHint() const
{
	// The skin's part first (ISkin::segmentedControlSizeHint); an invalid
	// answer keeps the equal padded cells below.
	const QSize skinHint = SkinManager::instance()->segmentedControlSizeHint(segmentLabels, font());
	if (skinHint.isValid())
		return skinHint;
	const QFontMetricsF metrics(font());
	double widest = 0.0;
	for (const QString& label : segmentLabels)
		widest = qMax(widest, metrics.horizontalAdvance(label));
	// Padding per cell, and a height that matches the combo boxes it sits
	// beside; a control bar row cannot afford the 40px a standalone button
	// would take.
	const int cellWidth = qCeil(widest) + 18;
	return QSize(cellWidth * qMax(1, segmentLabels.size()), qCeil(metrics.height()) + 10);
}

QSize SegmentedControl::minimumSizeHint() const
{
	const QFontMetricsF metrics(font());
	QSize minimum(24 * qMax(1, segmentLabels.size()), qCeil(metrics.height()) + 10);
	// A skin's part may be narrower than 24 per option, and it is never
	// squeezed below its own height.
	const QSize skinHint = SkinManager::instance()->segmentedControlSizeHint(segmentLabels, font());
	if (skinHint.isValid())
		minimum = QSize(qMin(minimum.width(), skinHint.width()), skinHint.height());
	return minimum;
}

void SegmentedControl::setPreviewState(int selectedIndex, int hoveredIndex)
{
	if (selectionAnimation != nullptr)
		selectionAnimation->stop();
	selected = segmentLabels.isEmpty() ? 0 : qBound(0, selectedIndex, segmentLabels.size() - 1);
	selectionPosition = selected;
	hovered = hoveredIndex;
	pressed = -1;
	update();
}

void SegmentedControl::setPreviewFocused(bool focused)
{
	previewFocused = focused;
	update();
}

int SegmentedControl::indexAt(const QPointF& position) const
{
	if (segmentLabels.isEmpty() || width() <= 0)
		return -1;
	if (!rect().contains(position.toPoint()))
		return -1;
	// The cells as the skin lays them out: the same tiling and the same axis
	// the paint state carries, so a click answers the option drawn under it.
	const int count = int(segmentLabels.size());
	const Qt::Orientation axis = SkinManager::instance()->segmentedControlAxis(count);
	for (int i = 0; i < count; i++)
	{
		if (SegmentedControlState::cellRect(QRectF(rect()), count, axis, i, rising).contains(position))
			return i;
	}
	return count - 1;
}

void SegmentedControl::animateSelectionTo(int index)
{
	if (!isVisible())
	{
		// Nothing to animate on a control nobody is looking at, and animating
		// anyway is not free: a card that sets its initial choice while being
		// built leaves an indicator travelling for 160 ms afterwards, so a
		// screenshot taken in that window catches it part way and differs from
		// run to run. That is how this turned up.
		if (selectionAnimation != nullptr)
			selectionAnimation->stop();
		selectionPosition = index;
		update();
		return;
	}

	if (selectionAnimation == nullptr)
	{
		selectionAnimation = new QVariantAnimation(this);
		selectionAnimation->setEasingCurve(QEasingCurve::OutCubic);
		connect(selectionAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
			selectionPosition = value.toDouble();
			update();
		});
	}
	// Interruptible: retarget from wherever the indicator is, never from the
	// old cell. Clicking through three choices quickly has to look like one
	// travelling indicator, not three restarts.
	selectionAnimation->stop();
	selectionAnimation->setDuration(MotionPreference::duration(160));
	selectionAnimation->setStartValue(selectionPosition);
	selectionAnimation->setEndValue(static_cast<double>(index));
	selectionAnimation->start();
}

void SegmentedControl::paintEvent(QPaintEvent*)
{
	QPainter painter(this);

	SegmentedControlState state;
	state.rect = rect();
	state.labels = segmentLabels;
	state.axis = SkinManager::instance()->segmentedControlAxis(int(segmentLabels.size()));
	state.risingScale = rising;
	state.selectedIndex = selected;
	state.selectionPosition = selectionPosition;
	state.hoveredIndex = hovered;
	state.pressedIndex = pressed;
	state.focused = previewFocused || hasFocus();
	state.enabled = isEnabled();

	SkinManager::instance()->paintSegmentedControl(painter, state);
}

void SegmentedControl::mousePressEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton || !isEnabled())
	{
		QWidget::mousePressEvent(event);
		return;
	}
	pressed = indexAt(event->position());
	update();
}

void SegmentedControl::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton)
	{
		QWidget::mouseReleaseEvent(event);
		return;
	}
	const int released = indexAt(event->position());
	// A press that wanders off its cell before release selects nothing, the
	// way a button that is dragged away from does not fire.
	const bool committed = pressed >= 0 && released == pressed;
	pressed = -1;
	if (committed)
		setCurrentIndex(released);
	update();
}

void SegmentedControl::mouseMoveEvent(QMouseEvent* event)
{
	const int under = indexAt(event->position());
	if (under != hovered)
	{
		hovered = under;
		update();
	}
	QWidget::mouseMoveEvent(event);
}

void SegmentedControl::leaveEvent(QEvent* event)
{
	if (hovered != -1)
	{
		hovered = -1;
		update();
	}
	QWidget::leaveEvent(event);
}

void SegmentedControl::keyPressEvent(QKeyEvent* event)
{
	// Up and Down move the selection the way the key points. On a rising scale
	// that the skin stacks, the higher index is on top, so Up raises the index;
	// everywhere else Up is the previous option, as Left is.
	const bool upRaises = rising
		&& SkinManager::instance()->segmentedControlAxis(int(segmentLabels.size())) == Qt::Vertical;
	switch (event->key())
	{
	case Qt::Key_Left:
		setCurrentIndex(selected - 1);
		return;
	case Qt::Key_Up:
		setCurrentIndex(upRaises ? selected + 1 : selected - 1);
		return;
	case Qt::Key_Right:
		setCurrentIndex(selected + 1);
		return;
	case Qt::Key_Down:
		setCurrentIndex(upRaises ? selected - 1 : selected + 1);
		return;
	case Qt::Key_Home:
		setCurrentIndex(0);
		return;
	case Qt::Key_End:
		setCurrentIndex(segmentLabels.size() - 1);
		return;
	default:
		break;
	}
	QWidget::keyPressEvent(event);
}

void SegmentedControl::focusInEvent(QFocusEvent* event)
{
	QWidget::focusInEvent(event);
	update();
}

void SegmentedControl::focusOutEvent(QFocusEvent* event)
{
	QWidget::focusOutEvent(event);
	update();
}
