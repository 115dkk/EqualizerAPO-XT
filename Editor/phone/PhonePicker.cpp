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
		PhoneScroll::enable(list->viewport());
	}
	return view;
}
