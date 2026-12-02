/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include <QDrag>
#include <QMimeData>
#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QScrollBar>
#include <QToolBar>
#include <QComboBox>
#include <QAbstractSpinBox>
#include <QCursor>
#include <QDial>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QVBoxLayout>
#include <QAbstractItemView>
#include <QScroller>
#include <QStyledItemDelegate>

#include <algorithm>
#include <functional>

#include "services/settings/EditorSettings.h"
#include "SkinManager.h"
#include "FilterTableRow.h"
#include "FilterTableMimeData.h"
#include "devices/AbstractAPOInfo.h"
#include "Editor/helpers/GUIHelper.h"
#include "Editor/widgets/FilterCommandCatalog.h"
#include "Editor/widgets/FrequencyPlotScene.h"
#include "Editor/widgets/cards/SubwooferRoutingCardEditor.h"
#include "SubwooferRouting/StateCodec.h"
#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "filters/DeviceCommand.h"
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
#include "Editor/phone/BottomSheet.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingDefaults.h"

using std::list;
using std::max;
using std::min;
using std::move;
using std::replace;
using std::shared_ptr;
using std::string;
using std::vector;
using std::wstring;


vector<wstring> FilterTable::getChannelNames() const
{
	vector<wstring> channelNames;
	if (selectedDevice != nullptr)
		channelNames = ChannelLayout::getChannelNames(selectedDevice->getChannelCount(), selectedChannelMask);

	return channelNames;
}

unsigned FilterTable::deviceSampleRate() const
{
	return selectedDevice == nullptr ? 0 : selectedDevice->getSampleRate();
}

ChannelFlowContext FilterTable::channelFlowContext() const
{
	ChannelFlowContext context;
	context.deviceChannels = getChannelNames();
	if (selectedDevice != nullptr)
	{
		context.deviceString = DeviceCommand::matchString(selectedDevice->getConnectionName(),
			selectedDevice->getDeviceName(), selectedDevice->getDeviceGuid());
		// The Editor analyses the selected device the way AnalysisThread runs
		// the engine: the capture flag from the device, the post-mix instance
		// with a post-mix APO installed (ChannelFlowContext's defaults).
		context.capture = selectedDevice->isInput();
	}
	return context;
}

void FilterTable::applyChannelFlow(const std::vector<ChannelFlowAtLine>& flow)
{
	// Each row widget only reads its own element of the document walk.
	const QVector<QWidget*> rowWidgets = usesCardRows()
		? rowWidgetsByRow() : QVector<QWidget*>();
	for (int row = 0; row < model.items().size(); row++)
	{
		Item* item = model.items()[row];
		if (row < rowWidgets.size())
		{
			FilterCardRow* cardRow = qobject_cast<FilterCardRow*>(rowWidgets[row]);
			if (cardRow != nullptr)
			{
				cardRow->setChannelFlow(flow[size_t(row)]);
				continue;
			}
		}

		if (item->gui != nullptr)
			item->gui->setChannelFlow(flow[size_t(row)]);
	}
}

void FilterTable::propagateChannels()
{
	const FilterCardDocumentPlan document = FilterCardModel::prepareDocument(
		getLines(), channelFlowContext());
	applyChannelFlow(document.channelFlow);
}

QList<QString> FilterTable::getLines()
{
	return model.lines();
}

const QList<FilterTable::Item*>& FilterTable::documentItems() const
{
	return model.items();
}

void FilterTable::moveRows(const QList<Item*>& itemsInOrder, int dropRow)
{
	// The internal drag-move commit. The items survive the move (moveItems
	// reorders them in place), so the card path can re-seat the existing row
	// widgets instead of tearing down and rebuilding every card - the full
	// rebuild cost the user seconds per move on a loaded document.
	const QList<Item*> oldItems = model.items();
	const QVector<QWidget*> oldWidgets = rowWidgetsByRow();

	if (!model.moveItems(itemsInOrder, dropRow))
		return;

	emit linesChanged();

	// The frozen legacy path keeps the full rebuild.
	if (!usesCardRows() || gridLayout == nullptr)
	{
		updateGuis();
		return;
	}

	QElapsedTimer timer;
	timer.start();

	// Map each surviving item to its pre-move widget; any hole (a row
	// without a widget, a stale grid) falls back to the always-correct full
	// rebuild, like the other incremental splices.
	const QList<Item*>& newItems = model.items();
	if (oldWidgets.size() != oldItems.size() || newItems.size() != oldItems.size())
	{
		updateGuis();
		return;
	}
	QHash<Item*, QWidget*> widgetForItem;
	widgetForItem.reserve(int(oldItems.size()));
	for (int i = 0; i < oldItems.size(); i++)
	{
		if (oldWidgets[i] == nullptr)
		{
			updateGuis();
			return;
		}
		widgetForItem.insert(oldItems[i], oldWidgets[i]);
	}
	QVector<QWidget*> desired(int(newItems.size()));
	for (int i = 0; i < newItems.size(); i++)
	{
		desired[i] = widgetForItem.value(newItems[i]);
		if (desired[i] == nullptr)
		{
			updateGuis();
			return;
		}
	}

	// Re-seat only the cells whose occupant changed: take every such widget
	// out of the layout first, then re-add each at its new row, so no two
	// widgets transiently share a cell. removeWidget only drops the layout
	// item - the widget keeps its parent, styling and state, which is what
	// makes the move cheap (no card construction, no style re-resolution).
	const bool updatesWereEnabled = updatesEnabled();
	setUpdatesEnabled(false);
	for (int i = 0; i < desired.size(); i++)
		if (desired[i] != oldWidgets[i])
			gridLayout->removeWidget(desired[i]);
	for (int i = 0; i < desired.size(); i++)
		if (desired[i] != oldWidgets[i])
			gridLayout->addWidget(desired[i], i, 0);

	// Every row between the splice points changed its 1-based number and
	// possibly its channel/If scope. The same walk feeds their editors below.
	const FilterCardDocumentPlan document = FilterCardModel::prepareDocument(
		getLines(), channelFlowContext());
	if (!renumberRowsBelow(0, document.rows))
	{
		setUpdatesEnabled(updatesWereEnabled);
		updateGuis();
		return;
	}

	applyChannelFlow(document.channelFlow);
	// The row widgets read selection/focus state on paint.
	updateRowWidgets();
	setUpdatesEnabled(updatesWereEnabled);

	TraceF(L"Incremental move took %d ms", int(timer.elapsed()));
	update();
}

void FilterTable::setLines(const QString& configPath, const QList<QString>& lines)
{
	// Gallery fixtures have no OpenDocument to own a path. Real documents set
	// configPathAccessor before loading and never keep a second copy here.
	if (!configPathAccessor)
		this->configPath = configPath;

	// The document reset (including moving focus/anchor to the first line)
	// lives in the model; the per-file GUI preference restore below stays
	// here because it reads the registry.
	model.setLines(lines);

	QSettings settings(EditorSettingsStore::path(EDITOR_PER_FILE_REGPATH), QSettings::NativeFormat);
	settings.beginGroup(EditorSettings::perFileGroup(configPath));
	QVariant prefsValue = settings.value("rowPrefs");
	QStringList prefLines;
	if (prefsValue.isValid())
		prefLines = prefsValue.toStringList();
	for (QString prefLine : prefLines)
	{
		int index = prefLine.indexOf(':');
		int lineNumber = 0;
		if (index == -1)
			continue;
		lineNumber = prefLine.left(index).toInt();

		if (lineNumber > 0)
		{
			int index2 = prefLine.indexOf(':', index + 1);
			if (index2 != -1)
			{
				QString prefCommand = prefLine.mid(index + 1, index2 - index - 1);
				QString prefString = prefLine.mid(index2 + 1);

				if (lineNumber <= model.items().size())
				{
					Item* item = model.items()[lineNumber - 1];

					QString command;
					int index = item->text.indexOf(':');
					if (index != -1)
						command = item->text.left(index).trimmed();

					if (command == prefCommand)
						item->prefs = QJsonDocument::fromJson(prefString.toUtf8()).toVariant().toMap();
				}
			}
		}
	}
	setScrollOffsets(settings.value("scrollX", 0).toInt(), settings.value("scrollY", 0).toInt());
	settings.endGroup();

	// A document load/replace starts a fresh history: undo must never step
	// back into the previously opened file's contents.
	undoHistory.reset(model.lines());

	updateGuis();
}

void FilterTable::commitToHistory()
{
	if (restoringHistory)
		return;

	undoHistory.commit(model.lines());
}

bool FilterTable::canUndo() const
{
	return undoHistory.canUndo();
}

bool FilterTable::canRedo() const
{
	return undoHistory.canRedo();
}

void FilterTable::undo()
{
	if (!undoHistory.canUndo())
		return;

	applyHistoryState(undoHistory.undo());
}

void FilterTable::redo()
{
	if (!undoHistory.canRedo())
		return;

	applyHistoryState(undoHistory.redo());
}

void FilterTable::applyHistoryState(const QList<QString>& lines)
{
	// Full-document replacement, like a paste over everything: per-row GUI
	// prefs (expanded state etc.) reset with the rebuilt rows. linesChanged
	// still fires so the tab dirty flag and the instant-mode save see the
	// restored document, but restoringHistory keeps commitToHistory from
	// recording the replay as a new step.
	model.setLines(lines);
	updateGuis();

	restoringHistory = true;
	emit linesChanged();
	restoringHistory = false;
}

FilterTable::Item* FilterTable::addLine(const QString& line, FilterTable::Item* before)
{
	Item* newItem = model.addLine(line, before);

	emit linesChanged();

	return newItem;
}

FilterTable::Item* FilterTable::itemAfter(FilterTable::Item* item) const
{
	const qsizetype index = model.items().indexOf(item);
	if (index < 0 || index + 1 >= model.items().count())
		return nullptr;
	return model.items().at(index + 1);
}

void FilterTable::removeItem(FilterTable::Item* item)
{
	// The removal and the selection/focus repair live in the model; the signal
	// stays a widget concern.
	if (!model.removeItem(item))
		return;

	emit linesChanged();
	emit linesRemoved(1);
}

QMenu* FilterTable::createAddPopupMenu()
{
	QHash<QList<QString>, QMenu*> pathMap;
	QMenu* rootMenu = new QMenu;
	pathMap[QStringList()] = rootMenu;

	// One ordering owner: the menu consumes the same grouped/demoted list as
	// the picker (pickerFilterTemplates), so both catalogs agree that the
	// Control section closes the list.
	{
		const QList<FilterTemplate> templates = pickerFilterTemplates();
		for (FilterTemplate t : templates)
		{
			QMenu* menu = pathMap.value(t.getPath());
			if (menu == nullptr)
			{
				QMenu* parentMenu = rootMenu;
				QStringList currentPath;
				for (QString pathSegment : t.getPath())
				{
					currentPath.append(pathSegment);
					menu = pathMap.value(currentPath);
					if (menu == nullptr)
					{
						menu = new QMenu(pathSegment);
						pathMap.insert(currentPath, menu);
						parentMenu->addMenu(menu);
					}
					parentMenu = menu;
				}
			}

			QAction* action = menu->addAction(t.getName());
			action->setData(QVariant::fromValue(t));
		}
	}

	return rootMenu;
}

namespace
{
// The two GraphicEQ presets derive from the one ISO band table (audit F023)
// so the plot's data vectors and the inserted line cannot disagree.
QString graphicEQBandTemplate(const std::vector<double>& bands)
{
	QStringList terms;
	for (const double frequency : bands)
		terms.append(QStringLiteral("%1 0").arg(frequency));
	return QStringLiteral("GraphicEQ: ") + terms.join(QStringLiteral("; "));
}

// The SubwooferRouting template ships a ready-to-edit State payload for the
// selected device's channel layout, falling back to a stereo layout when the
// device is unknown or its layout does not encode.
QString subwooferRoutingTemplateLine(const std::shared_ptr<AbstractAPOInfo>& device)
{
	auto encoded = [](const subroute::SubwooferRoutingState& state) {
		const subroute::StateEncodeResult result = subroute::encodeStateCanonical(state);
		if (!result.succeeded())
			return QString();
		return QString::fromUtf8(result.text->data(),
			static_cast<int>(result.text->size()));
	};

	const std::vector<std::wstring> deviceChannels = device == nullptr
		? std::vector<std::wstring>()
		: ChannelLayout::getChannelNames(device->getChannelCount(),
			device->getChannelMask());
	QString json = encoded(subwooferroutingeditor::buildDefaultState(deviceChannels));
	if (json.isEmpty())
		json = encoded(subwooferroutingeditor::buildDefaultState(
			std::vector<std::wstring>{L"L", L"R"}));
	return QStringLiteral("SubwooferRouting: State ") + json;
}

QString resolveTemplateLine(const FilterCommandCatalog::TemplateEntry& entry,
	const std::shared_ptr<AbstractAPOInfo>& device)
{
	switch (entry.kind)
	{
	case FilterCommandCatalog::TemplateKind::GraphicEQBands15:
		return graphicEQBandTemplate(FrequencyPlotScene::getBands(15));
	case FilterCommandCatalog::TemplateKind::GraphicEQBands31:
		return graphicEQBandTemplate(FrequencyPlotScene::getBands(31));
	case FilterCommandCatalog::TemplateKind::SubwooferRoutingDefaultState:
		return subwooferRoutingTemplateLine(device);
	case FilterCommandCatalog::TemplateKind::Literal:
		break;
	}
	return QLatin1String(entry.line);
}
}

QList<FilterTemplate> FilterTable::pickerFilterTemplates() const
{
	// The catalog states the final display order outright: sections grouped
	// in their intended sequence with Control and Branching closing the
	// list. The grouped/demoted merge this function used to compute from the
	// factory chain (registry order x sort-last flag x section first
	// appearance, with the Convolution/MultiConvolution tie left to link
	// order) is now simply the row order of one table, and the legacy GUI
	// factories no longer supply templates - a new filter joins the picker
	// by adding a catalog row instead of creating a frozen-policy factory.
	QList<FilterTemplate> templates;
	for (const FilterCommandCatalog::TemplateEntry& entry
		: FilterCommandCatalog::pickerTemplates())
		templates.append(FilterTemplate(FilterCommandCatalog::templateName(entry),
			resolveTemplateLine(entry, getSelectedDevice()),
			FilterCommandCatalog::templatePath(entry)));
	return templates;
}

QList<FilterPickerEntry> FilterTable::filterPickerEntries() const
{
	QList<FilterPickerEntry> entries;
	const QList<FilterTemplate> templates = pickerFilterTemplates();
	for (const FilterTemplate& filterTemplate : templates)
	{
		const QString line = filterTemplate.getLine();
		entries.append({ filterTemplate.getPath(), filterTemplate.getName(), line,
			filterTemplateDescription(line) });
	}
	return entries;
}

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

// Dropdown-style host for the skin's picker view: a frameless Qt::Popup that
// closes on outside clicks and Esc like any combo box popup. hideEvent is the
// single funnel for "the popup went away", whatever the reason.
class FilterPickerPopup : public QWidget
{
public:
	explicit FilterPickerPopup(QWidget* parent)
		: QWidget(parent, Qt::Popup | Qt::FramelessWindowHint)
	{
	}

	std::function<void()> onHide;

protected:
	void hideEvent(QHideEvent* event) override
	{
		QWidget::hideEvent(event);
		if (onHide)
			onHide();
	}
};
}

bool FilterTable::chooseFilterTemplate(FilterTemplate* selectedTemplate, const QPoint& globalPos, QWidget* anchor)
{
	if (selectedTemplate == nullptr)
		return false;

	// The same grouped ordering the picker view displays - entryChosen hands
	// back an index into this list.
	QList<FilterTemplate> templates = pickerFilterTemplates();
	if (templates.isEmpty())
		return false;

	// The picker itself comes from the active skin so the control matches the
	// skin's design language; this host only provides dropdown behaviour.
	const QPointer<QWidget> focusAnchor(anchor);
	if (PhoneLayout::active() && window() != nullptr)
	{
		// On a phone the same view sits in a sheet at the window's full width.
		auto* created = new BottomSheet(window());
		const QPointer<BottomSheet> sheet(created);
		created->setObjectName(QStringLiteral("FilterPickerSheet"));
		FilterPickerView* sheetView = SkinManager::instance()->createFilterPicker(created->panel());
		sheetView->setEntries(filterPickerEntries());
		created->setContentWidget(sheetView);
		// A finger needs rows of 48 px, and the search field waits for a tap:
		// focused on opening it would raise the keyboard over the list.
		for (QLineEdit* field : sheetView->findChildren<QLineEdit*>())
			field->setFocusPolicy(Qt::ClickFocus);
		for (QAbstractItemView* list : sheetView->findChildren<QAbstractItemView*>())
		{
			list->setItemDelegate(new PhoneRowDelegate(list->itemDelegate(), list));
			list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
			QScroller::grabGesture(list->viewport(), QScroller::TouchGesture);
		}
		int sheetChoice = -1;
		QEventLoop sheetLoop;
		connect(sheetView, &FilterPickerView::entryChosen, &sheetLoop, [&](int index) {
			sheetChoice = index;
			sheetLoop.quit();
		});
		connect(sheetView, &FilterPickerView::dismissed, &sheetLoop, &QEventLoop::quit);
		connect(created, &BottomSheet::dismissed, &sheetLoop, &QEventLoop::quit);
		created->open();
		sheetLoop.exec();
		if (sheet != nullptr)
			sheet->dismiss();
		const bool picked = sheetChoice >= 0 && sheetChoice < templates.size();
		QWidget* sheetFocus = !picked && focusAnchor != nullptr
			&& focusAnchor->isVisible() && focusAnchor->isEnabled() ? focusAnchor.data() : this;
		sheetFocus->setFocus(Qt::OtherFocusReason);
		if (!picked)
			return false;
		*selectedTemplate = templates[sheetChoice];
		return true;
	}
	FilterPickerPopup popup(this);
	popup.setObjectName(QStringLiteral("FilterPickerPopup"));
	popup.setAttribute(Qt::WA_StyledBackground, true);
	QVBoxLayout* layout = new QVBoxLayout(&popup);
	layout->setContentsMargins(0, 0, 0, 0);
	FilterPickerView* view = SkinManager::instance()->createFilterPicker(&popup);
	view->setEntries(filterPickerEntries());
	layout->addWidget(view);

	int chosenIndex = -1;
	QEventLoop loop;
	connect(view, &FilterPickerView::entryChosen, &loop, [&](int index) {
		chosenIndex = index;
		loop.quit();
	});
	connect(view, &FilterPickerView::dismissed, &loop, &QEventLoop::quit);
	popup.onHide = [&loop]() {
		loop.quit();
	};

	popup.adjustSize();
	QPoint position = globalPos.isNull() ? QCursor::pos() : globalPos;
	if (QScreen* screen = QGuiApplication::screenAt(position))
	{
		const QRect available = screen->availableGeometry();
		position.setX(qBound(available.left(), position.x(), available.right() - popup.width() + 1));
		position.setY(qBound(available.top(), position.y(), available.bottom() - popup.height() + 1));
	}
	popup.move(position);
	popup.show();
	view->setFocus();
	loop.exec();
	popup.onHide = nullptr;
	popup.hide();

	const bool chosen = chosenIndex >= 0 && chosenIndex < templates.size();
	// Raw edits can replace the anchor during the nested event loop. Never
	// restore to the old editor or ask the scroll area to reveal a target.
	QWidget* focusTarget = !chosen && focusAnchor != nullptr
		&& focusAnchor->isVisible() && focusAnchor->isEnabled() ? focusAnchor.data() : this;
	focusTarget->setFocus(Qt::OtherFocusReason);

	if (!chosen)
		return false;

	*selectedTemplate = templates[chosenIndex];
	return true;
}


void FilterTable::notifyLineEdited()
{
	emit linesChanged();
}

void FilterTable::setLineText(Item* item, const QString& text)
{
	if (model.setText(item, text))
		emit linesChanged();
}

void FilterTable::setLineEnabled(Item* item, bool enabled)
{
	if (model.setEnabled(item, enabled))
		emit linesChanged();
}

void FilterTable::replaceLineCommand(Item* item, const QString& command, const QString& parameters)
{
	if (model.replaceCommand(item, command, parameters))
		emit linesChanged();
}

void FilterTable::updateChannels()
{
	propagateChannels();
}

int FilterTable::getPreferredWidth()
{
	if (scrollArea == nullptr)
		return width();

	// Use the scroll area's own outer width minus the vertical scrollbar - this
	// is the actual on-screen visible area and is NOT affected by the inner
	// widget's possibly-inflated size. Both viewport()->width() and
	// maximumViewportSize() follow the inner widget when it grows past the
	// window, which creates a feedback loop: a once-inflated card width
	// permanently inflates the preferred width returned here, which in turn
	// keeps the cards inflated.
	int width = scrollArea->width();
	if (QScrollBar* vBar = scrollArea->verticalScrollBar())
		if (vBar->isVisible())
			width -= vBar->sizeHint().width();
	// Account for QScrollArea's own frame (default 1px each side).
	width -= 2 * scrollArea->frameWidth();
	return qMax(0, width);
}

void FilterTable::updateSizeHints()
{
	// gridLayout is briefly null between clearRows() and updateGuis(): a skin
	// switch (MainWindow::skinSelected) and the dark-mode toggle tear every tab's
	// rows down BEFORE qApp->setStyleSheet for performance, and that stylesheet
	// swap re-lays-out the window, delivering a scrollArea Resize through this
	// object's event filter while the layout is gone. Dereferencing it here then
	// faults (the minimal/soft/rack skin-switch crash, and the intermittent
	// crash on a plain restyle). Nothing to size while the rows are being rebuilt.
	if (gridLayout == nullptr)
		return;
	for (QWidget* rowWidget : rowWidgetsByRow())
	{
		if (rowWidget != nullptr)
			rowWidget->updateGeometry();
	}
}

QSize FilterTable::minimumSizeHint() const
{
	QSize size = QWidget::minimumSizeHint();
	if (size.height() < minimumHeightHint)
		size.setHeight(minimumHeightHint);

	return size;
}

void FilterTable::setMinimumHeightHint(int height)
{
	minimumHeightHint = height;
	updateGeometry();
}

void FilterTable::setRenderMode(RenderMode mode)
{
	if (renderMode == mode)
		return;

	renderMode = mode;
	updateGuis();
}

FilterTable::RenderMode FilterTable::getRenderMode() const
{
	return renderMode;
}

FilterTable::RenderMode FilterTable::effectiveRenderMode() const
{
	if (renderMode == LegacyEditor)
		return LegacyEditor;
	// A phone narrower than RowsMinimumWidth lays every line out as a card,
	// whatever the stored choice says; the choice itself is left alone.
	const bool rowsWanted = renderMode == ModernRows && !(PhoneLayout::active() && PhoneLayout::narrow(this));
	return rowsWanted && SkinManager::instance()->supportsRowMode() ? ModernRows : ModernCards;
}

