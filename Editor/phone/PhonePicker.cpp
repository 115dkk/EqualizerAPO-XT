/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhonePicker.h"

#include "PhoneLayout.h"
#include "PhoneScroll.h"

#include <QAbstractItemView>
#include <QLineEdit>
#include <QPointer>
#include <QScrollArea>
#include <QStyledItemDelegate>

#include "Editor/widgets/FilterPickerView.h"

namespace
{
// Gives every selectable row of a picker list at least the phone's touch
// height and leaves the painting to the skin's delegate; headings keep
// their own height.
class PhoneRowDelegate : public QStyledItemDelegate
{
public:
	PhoneRowDelegate(QAbstractItemDelegate* skin, QObject* parent)
		: QStyledItemDelegate(parent), skin(skin)
	{
	}

	void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
	{
		if (skin != nullptr)
			skin->paint(painter, option, index);
		else
			QStyledItemDelegate::paint(painter, option, index);
	}

	QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
	{
		QSize size = skin != nullptr ? skin->sizeHint(option, index) : QStyledItemDelegate::sizeHint(option, index);
		if (index.flags().testFlag(Qt::ItemIsSelectable))
			size.setHeight(qMax(size.height(), PhoneLayout::TouchTarget));
		return size;
	}

private:
	QPointer<QAbstractItemDelegate> skin;
};
}

QWidget* PhonePicker::prepare(FilterPickerView* view)
{
	// A finger needs rows of 48 px, and the search field waits for a tap:
	// focused on opening it would raise the keyboard over the list.
	for (QLineEdit* field : view->findChildren<QLineEdit*>())
		field->setFocusPolicy(Qt::ClickFocus);
	for (QAbstractItemView* list : view->findChildren<QAbstractItemView*>())
	{
		list->setItemDelegate(new PhoneRowDelegate(list->itemDelegate(), list));
		list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	}
	// Every list scrolls under a finger: an item view, and as much a plain
	// scroll area such as Minimal's index.
	const QList<QAbstractScrollArea*> lists = view->findChildren<QAbstractScrollArea*>();
	for (QAbstractScrollArea* list : lists)
		PhoneScroll::enable(list->viewport());
	if (!lists.isEmpty())
		return view;

	// A board that paints its rows itself has no list to scroll; Matrix
	// grows its cells to the touch height on a phone and is then taller than
	// a short sheet. It scrolls whole in a scroll area, at the sheet's width,
	// and fills the sheet's height when it is shorter, as it did without the
	// scroll area: it keeps only its minimum height.
	auto* area = new QScrollArea;
	area->setObjectName(QStringLiteral("PhonePickerScroll"));
	area->setFrameShape(QFrame::NoFrame);
	area->setWidgetResizable(true);
	area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	area->setAutoFillBackground(false);
	area->viewport()->setAutoFillBackground(false);
	view->setMinimumWidth(0);
	view->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
	area->setWidget(view);
	PhoneScroll::enable(area->viewport());
	return area;
}
