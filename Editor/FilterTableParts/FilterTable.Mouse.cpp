/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QDrag>
#include <QMimeData>
#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QToolButton>
#include <QScrollBar>
#include <QToolBar>
#include <QComboBox>
#include <QAbstractSpinBox>
#include <QDial>
#include <QJsonDocument>
#include <QSettings>

#include "services/settings/EditorSettings.h"
#include "FilterTableRow.h"
#include "FilterTableMimeData.h"
#include "Editor/helpers/GUIHelper.h"
#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "services/registry/IRegistry.h"
#include "FilterTable.h"
#include "FilterTemplate.h"
#include "IFilterGUI.h"
#include "IFilterGUIFactory.h"
#ifdef Q_OS_WIN
#include "devices/DeviceAPOInfo.h"
#else
#include "devices/AbstractAPOInfo.h"
#include <memory>
#endif
#include "Editor/widgets/FilterCardModel.h"
#include "Editor/widgets/FilterPickerView.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/phone/PhoneLayout.h"

using std::list;
using std::max;
using std::min;
using std::move;
using std::replace;
using std::shared_ptr;
using std::string;
using std::vector;
using std::wstring;


void FilterTable::selectOnlyFromCard(Item* item)
{
	const int row = model.items().indexOf(item);
	if (row < 0)
		return;

	if (model.selected().size() == 1 && model.isSelected(item)
		&& model.focused() == item && model.selectionStart() == item)
		return;

	// Pointer targets are already visible. Revealing the whole row here makes
	// a card taller than the viewport jump between its top and bottom.
	model.selectOnly(item);
	model.setFocused(item);
	model.setSelectionStart(item);
	updateRowWidgets();
}

void FilterTable::focusFromCard(Item* item)
{
	if (model.items().indexOf(item) < 0 || model.focused() == item)
		return;
	model.setFocused(item);
	updateRowWidgets();
}


void FilterTable::mousePressEvent(QMouseEvent* event)
{
	if (event->buttons() & Qt::LeftButton)
	{
		// Pixel-to-row hit testing stays here; the selection state math lives
		// in FilterListModel.
		int row = rowForPos(event->pos(), false);
		if (row != -1)
		{
			Item* item = model.items()[row];

			if (event->modifiers() & Qt::ControlModifier)
			{
				if (!model.deselect(item))
					model.select(item);
				model.setSelectionStart(item);
			}
			else if (event->modifiers() & Qt::ShiftModifier)
			{
				model.selectRangeFromAnchor(item);
			}
			else
			{
				// Clicking an already-selected row keeps the multi-selection
				// intact so it can be dragged as a group.
				if (!model.isSelected(item))
					model.selectOnly(item);
				model.setSelectionStart(item);
			}
			model.setFocused(item);
			updateRowWidgets();

			dragStartPos = event->pos();
		}
		else
		{
			model.clearSelection();
			model.setFocused(nullptr);
			model.setSelectionStart(nullptr);
			updateRowWidgets();
		}
	}
}

void FilterTable::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() == Qt::LeftButton)
	{
		int row = rowForPos(event->pos(), false);
		if (row != -1)
		{
			Item* item = model.items()[row];

			if (!(event->modifiers() & Qt::ControlModifier) && !(event->modifiers() & Qt::ShiftModifier))
			{
				// A plain click that did not turn into a drag collapses the
				// multi-selection down to the clicked row.
				if (model.isSelected(item) && model.selectionStart() == item)
					model.selectOnly(item);
			}
			updateRowWidgets();
		}
	}
}

void FilterTable::mouseMoveEvent(QMouseEvent* event)
{
	// A finger does not drag cards. On a phone a finger that rests on a card
	// and then moves is scrolling the list, and a drag started here goes to
	// Android's own drag and drop, which holds the finger until it lifts: the
	// list stopped under it and the card could land elsewhere. A phone moves
	// a card from its overflow sheet (Move up, Move down).
	if ((event->buttons() & Qt::LeftButton) && !PhoneLayout::active())
	{
		if ((event->pos() - dragStartPos).manhattanLength() >= QApplication::startDragDistance())
		{
			// Widget-side pass: persist each selected row's GUI preferences
			// (the drag payload must carry the latest edits) and hit-test the
			// drag start against the row headers. The payload itself is the
			// model's copy payload.
			int i = 0;
			bool dragPosInside = false;
			for (Item* item : model.items())
			{
				if (model.selected().contains(item))
				{
					if (item->gui != nullptr)
						item->gui->storePreferences(item->prefs);

					if (!dragPosInside)
					{
						QLayoutItem* layoutItem = gridLayout->itemAtPosition(i, 0);
						if (layoutItem == nullptr || layoutItem->widget() == nullptr)
						{
							i++;
							continue;
						}
						QWidget* rowWidget = layoutItem->widget();
						QRect headerRect;
						FilterTableRow* tableRow = qobject_cast<FilterTableRow*>(rowWidget);
						if (tableRow != nullptr)
							headerRect = tableRow->getHeaderRect();
						else
						{
							FilterCardRow* cardRow = qobject_cast<FilterCardRow*>(rowWidget);
							if (cardRow != nullptr)
								headerRect = cardRow->getHeaderRect();
						}
						QRect rect = headerRect.translated(rowWidget->pos());
						if (rect.contains(dragStartPos))
							dragPosInside = true;
					}
				}
				i++;
			}

			if (!model.selected().isEmpty() && dragPosInside)
			{
				FilterListModel::CopyPayload payload = model.copyPayload();
				FilterTableMimeData* mimeData = new FilterTableMimeData;
				mimeData->setText(payload.text);
				mimeData->setPrefsList(payload.prefsList);

				QDrag* drag = new QDrag(this);
				drag->setMimeData(mimeData);
				QSet<Item*> selectedBefore = model.selected();
				internalDrag = true;
				pendingInternalMoveRow = -1;
				Qt::DropAction action = drag->exec(Qt::MoveAction | Qt::CopyAction);
				internalDrag = false;
				const int moveDropRow = pendingInternalMoveRow;
				pendingInternalMoveRow = -1;
				if (action == Qt::MoveAction && moveDropRow >= 0)
				{
					// A same-table move: dropEvent only recorded the drop row,
					// so commit the untouched originals as one document move.
					QList<Item*> itemsInOrder;
					for (Item* item : model.items())
						if (selectedBefore.contains(item))
							itemsInOrder.append(item);
					moveRows(itemsInOrder, moveDropRow);
				}
				else
				{
					// A move that landed elsewhere (another table, another
					// application) removes the originals; a copy keeps them.
					if (action == Qt::MoveAction)
						model.removeItems(selectedBefore);

					if (action != Qt::IgnoreAction)
					{
						emit linesChanged();
						updateGuis();
					}
				}
			}
		}
	}

	QWidget::mouseMoveEvent(event);
}

