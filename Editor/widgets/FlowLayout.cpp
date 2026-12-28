/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Canonical Qt FlowLayout (wrapping layout) example, trimmed for the cards.
	See FlowLayout.h.
*/

#include "FlowLayout.h"

#include <QWidget>

FlowLayout::FlowLayout(QWidget* parent, int margin, int hSpacing, int vSpacing)
	: QLayout(parent), m_hSpace(hSpacing), m_vSpace(vSpacing)
{
	setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::FlowLayout(int margin, int hSpacing, int vSpacing)
	: m_hSpace(hSpacing), m_vSpace(vSpacing)
{
	setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::~FlowLayout()
{
	// Delete the owned items directly rather than through the virtual takeAt(),
	// which must not be dispatched from a destructor. This is the concrete
	// most-derived layout and owns every item in itemList.
	for (QLayoutItem* item : itemList)
		delete item;
	itemList.clear();
}

void FlowLayout::setLinesCentred(bool centred)
{
	m_linesCentred = centred;
	invalidate();
}

void FlowLayout::setColumnsAligned(bool aligned)
{
	m_columnsAligned = aligned;
	invalidate();
}

void FlowLayout::addItem(QLayoutItem* item)
{
	itemList.append(item);
}

int FlowLayout::horizontalSpacing() const
{
	if (m_hSpace >= 0)
		return m_hSpace;
	return smartSpacing(QStyle::PM_LayoutHorizontalSpacing);
}

int FlowLayout::verticalSpacing() const
{
	if (m_vSpace >= 0)
		return m_vSpace;
	return smartSpacing(QStyle::PM_LayoutVerticalSpacing);
}

int FlowLayout::count() const
{
	return itemList.size();
}

QLayoutItem* FlowLayout::itemAt(int index) const
{
	return itemList.value(index);
}

QLayoutItem* FlowLayout::takeAt(int index)
{
	if (index >= 0 && index < itemList.size())
		return itemList.takeAt(index);
	return nullptr;
}

Qt::Orientations FlowLayout::expandingDirections() const
{
	return Qt::Orientations();
}

bool FlowLayout::hasHeightForWidth() const
{
	return true;
}

int FlowLayout::heightForWidth(int width) const
{
	return doLayout(QRect(0, 0, width, 0), true);
}

void FlowLayout::setGeometry(const QRect& rect)
{
	QLayout::setGeometry(rect);
	doLayout(rect, false);
}

QSize FlowLayout::sizeHint() const
{
	// Once a real width has been assigned, report the height the flow
	// actually needs at that width. QWidget::sizeHint computes the
	// height-for-width at the hint's own width, and minimumSize() is only
	// one item wide - every further item would then be counted as its own
	// wrap line, inflating the hint to a stacked-column height and padding
	// the hosting card body with dead space.
	const QRect g = geometry();
	if (g.isValid())
		return QSize(g.width(), heightForWidth(g.width()));
	return minimumSize();
}

QSize FlowLayout::minimumSize() const
{
	QSize size;
	for (const QLayoutItem* item : itemList)
		size = size.expandedTo(item->minimumSize());

	const QMargins margins = contentsMargins();
	size += QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
	return size;
}

int FlowLayout::layOutColumns(const QRect& rect, bool testOnly) const
{
	QList<QLayoutItem*> shown;
	QSize cell;
	for (QLayoutItem* item : itemList)
	{
		if (item->widget() != nullptr && item->widget()->isHidden())
			continue;
		shown.append(item);
		cell = cell.expandedTo(item->sizeHint());
	}
	const QRect area = rect.marginsRemoved(contentsMargins());
	const int spaceX = horizontalSpacing();
	int columns = qMax(1, int(shown.size()));
	while (columns > 1 && (shown.size() % columns != 0 || columns * (cell.width() + spaceX) - spaceX > area.width()))
		columns--;
	const int lines = (int(shown.size()) + columns - 1) / columns;
	if (!testOnly)
	{
		for (int index = 0; index < shown.size(); ++index)
		{
			const QSize size(cell.width(), shown[index]->sizeHint().height());
			const QPoint corner = area.topLeft() + QPoint(index % columns * (cell.width() + spaceX),
				index / columns * (cell.height() + verticalSpacing()) + (m_linesCentred ? (cell.height() - size.height()) / 2 : 0));
			shown[index]->setGeometry(QRect(corner, size));
		}
	}
	return rect.height() - area.height() + qMax(0, lines * (cell.height() + verticalSpacing()) - verticalSpacing());
}

int FlowLayout::doLayout(const QRect& rect, bool testOnly) const
{
	if (m_columnsAligned)
		return layOutColumns(rect, testOnly);

	int left, top, right, bottom;
	getContentsMargins(&left, &top, &right, &bottom);
	const QRect effectiveRect = rect.adjusted(+left, +top, -right, -bottom);
	int x = effectiveRect.x();
	int y = effectiveRect.y();
	int lineHeight = 0;
	int lineStart = 0;

	for (int index = 0; index < itemList.size(); ++index)
	{
		const QLayoutItem* item = itemList[index];
		const QWidget* widget = item->widget();
		if (widget != nullptr && widget->isHidden())
			continue;

		int spaceX = horizontalSpacing();
		int nextX = x + item->sizeHint().width() + spaceX;
		if (nextX - spaceX > effectiveRect.right() && lineHeight > 0)
		{
			if (!testOnly)
				placeLine(lineStart, index, effectiveRect.x(), y, lineHeight);
			lineStart = index;
			int spaceY = verticalSpacing();
			x = effectiveRect.x();
			y = y + lineHeight + spaceY;
			nextX = x + item->sizeHint().width() + spaceX;
			lineHeight = 0;
		}

		x = nextX;
		lineHeight = qMax(lineHeight, item->sizeHint().height());
	}
	if (!testOnly)
		placeLine(lineStart, itemList.size(), effectiveRect.x(), y, lineHeight);
	return y + lineHeight - rect.y() + bottom;
}

void FlowLayout::placeLine(int first, int last, int x, int y, int lineHeight) const
{
	for (int index = first; index < last; ++index)
	{
		QLayoutItem* item = itemList[index];
		const QWidget* widget = item->widget();
		if (widget != nullptr && widget->isHidden())
			continue;
		const QSize size = item->sizeHint();
		const int offset = m_linesCentred ? (lineHeight - size.height()) / 2 : 0;
		item->setGeometry(QRect(QPoint(x, y + offset), size));
		x += size.width() + horizontalSpacing();
	}
}

int FlowLayout::smartSpacing(QStyle::PixelMetric pm) const
{
	QObject* parent = this->parent();
	if (parent == nullptr)
		return -1;
	if (parent->isWidgetType())
	{
		QWidget* pw = static_cast<QWidget*>(parent);
		return pw->style()->pixelMetric(pm, nullptr, pw);
	}
	return static_cast<QLayout*>(parent)->spacing();
}
