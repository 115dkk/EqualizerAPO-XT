/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QLabel>
#include <QListWidget>
#include <QTableWidget>
#include <QMouseEvent>
#include <QGridLayout>
#include <QScrollArea>
#include <QMenu>
#include <QJsonObject>
#include <QVector>

// Complete types only where FilterTable holds them by value: the load-trace
// map, the document model and its undo history. Everything else this header
// names goes by pointer, reference or return type and is declared below, so
// the card editors that take a FilterTable* do not compile the card model,
// the picker, the device classes and the legacy rows.
#include "engine/ConfigLoadTrace.h"
#include "Editor/widgets/DisableWheelFilter.h"
#include "Editor/import/ImportManifest.h"
#include "Editor/widgets/FilterListModel.h"
#include "Editor/widgets/FilterListUndo.h"

class AbstractAPOInfo;
class AddCardRow;
class FilterInsertSeam;
class FilterTemplate;
class IFilterGUI;
class VolumeWatcher;
class MainWindow;
class QMimeData;
struct ChannelFlowAtLine;
struct ChannelFlowContext;
struct FilterCardBuildPlan;
struct FilterCardDescriptor;
struct FilterPickerEntry;

// FilterTable's implementation is split across several translation units (all
// listed in Editor.pro SOURCES). When looking for a method, check the matching
// part file:
//   FilterTable.cpp                            - ctor/dtor, row build/update
//   FilterTableParts/FilterTable.Clipboard.cpp - cut/copy/paste, save prefs
//   FilterTableParts/FilterTable.DragDrop.cpp  - drag-and-drop
//   FilterTableParts/FilterTable.Events.cpp    - event filters / resize
//   FilterTableParts/FilterTable.Model.cpp     - config lines <-> rows model
//   FilterTableParts/FilterTable.Mouse.cpp     - mouse / selection
class FilterTable : public QWidget
{
	Q_OBJECT
public:
	// Filter-list render mode. ModernCards (FilterCardRow) is the canonical,
	// actively-maintained filter-list UI; the runtime default below is ModernCards.
	// LegacyEditor (FilterTableRow) is FROZEN: it is kept only as a reversible
	// fallback and must NOT be extended. Any new filter-list behavior must be added
	// to the card path (FilterCardRow), not duplicated into the legacy path.
	// See docs/FilterListUiPolicy.md for the rationale.
	enum RenderMode
	{
		ModernCards,
		LegacyEditor,
		// Modern rows use the same card editors and decisions
		// as ModernCards, but every line is built as one row with its header
		// controls at its left, never mixed with cards in one list. Only a
		// skin that supports it (ISkin::supportsRowMode) gets it; elsewhere
		// the table runs as ModernCards. Listed last so the values the view
		// menu stores for the other two stay the same.
		ModernRows
	};

	// The document/selection state lives in the widget-free FilterListModel
	// (Editor/widgets/FilterListModel.h) so it is unit-testable in
	// EditorLogicTests. Item stays as an alias so the FilterTable::Item
	// spelling used by FilterCardRow, FilterTableRow and the metatype below
	// keeps compiling unchanged.
	using Item = FilterListItem;

	explicit FilterTable(QWidget* parent = nullptr);
	~FilterTable();
	void initialize(QScrollArea* scrollArea, const QList<std::shared_ptr<AbstractAPOInfo>>& outputDevices, const QList<std::shared_ptr<AbstractAPOInfo>>& inputDevices);
	void updateDeviceAndChannelMask(std::shared_ptr<AbstractAPOInfo> selectedDevice, int selectedChannelMask);
	// The selected device as it is after its sample rate changed. The rows stay,
	// and with them an open panel or a half-typed value.
	void updateDeviceSampleRate(std::shared_ptr<AbstractAPOInfo> sameDevice);
	void updateGuis();
	// Tear down every row widget (and its filter GUI) without rebuilding. Used
	// before a global stylesheet swap on skin change: qApp->setStyleSheet
	// re-polishes every live widget, and a loaded config inflates the tree to
	// thousands of widgets, so clearing first lets the skin apply against just
	// the chrome and the rebuilt rows get polished once on creation.
	void clearRows();
	// Re-create the GUI widget for a single row in place. Used for cheap
	// edits like the enabled toggle, avoiding a full updateGuis (delete +
	// rebuild every row in the file).
	void updateSingleRowGui(Item* item);
	void propagateChannels();
	// Channel names for the currently selected device/mask (e.g. L, R, C, ...).
	// Empty when no device is selected. Used both to configure the legacy filter
	// GUIs and to seed the modern card routing editors with the real channel set.
	std::vector<std::wstring> getChannelNames() const;
	// The selected device's sample rate in Hz, or 0 when no device is selected
	// or the device does not report one. Each consumer keeps its own answer
	// for 0 (the Hilbert latency readout assumes 48 kHz, the subwoofer
	// routing card skips its device checks, the convolution card skips the
	// rate comparison).
	unsigned deviceSampleRate() const;
	// Legacy rows share the file base of the last full rebuild, even after Save As.
	const QString& legacyRowPath() const { return rowPath; }
	// Legacy convolution uses the rate from tab creation, not later device switches.
	unsigned legacyConvolutionRate() const { return initialRate; }
#ifdef Q_OS_WIN
	void watchVolume();
#endif
	QList<QString> getLines();
	void setLines(const QString& configPath, const QList<QString>& lines);
	// The document items in order. The offscreen gates drive moveRows through
	// this instead of reaching into the private model.
	const QList<Item*>& documentItems() const;
	// One-row structural edits that keep every other row widget alive: the
	// new line lands before the anchor (appends when null) and only its own
	// card is built; removeLine tears down only that row. These are what a
	// card's header + / - call, so a long document no longer rebuilds every
	// card (a visible flash) and loses its scroll position on each edit.
	// The legacy presentation takes the full rebuild inside, unchanged.
	Item* insertLine(const QString& line, Item* before);
	void removeLine(Item* item);
	// Commits an internal drag-move: the given document items (in document
	// order) land as one block before the line currently at dropRow (pre-move
	// indexing; items().size() appends). Shared by the drag-and-drop commit in
	// mouseMoveEvent and the offscreen card-move gate.
	void moveRows(const QList<Item*>& itemsInOrder, int dropRow);
	Item* addLine(const QString& line, Item* before = nullptr);
	// The document item following the given one, or nullptr when the item is
	// last (or not in the document). Lets the card rows insert AFTER
	// themselves through addLine's insert-before contract.
	Item* itemAfter(Item* item) const;
	void removeItem(Item* item);
	// One line's text changed: the document's single-line mutations
	// (FilterListModel::setText and the two rules built on it), each followed
	// by linesChanged. A card row forwards its edit here instead of writing
	// item->text itself; deferring its own rebuild stays the row's business.
	// The frozen legacy row (FilterTableRow::updateModel) still writes
	// item->text directly.
	void setLineText(Item* item, const QString& text);
	void setLineEnabled(Item* item, bool enabled);
	void replaceLineCommand(Item* item, const QString& command, const QString& parameters);
	QMenu* createAddPopupMenu();
	// pickerFilterTemplates is the ordering owner;
	// filterPickerEntries is its projection for the skinnable picker and the
	// offscreen skin gallery, and chooseFilterTemplate resolves the picker's
	// chosen index against the same list.
	QList<FilterTemplate> pickerFilterTemplates() const;
	QList<FilterPickerEntry> filterPickerEntries() const;
	bool chooseFilterTemplate(FilterTemplate* selectedTemplate, const QPoint& globalPos = QPoint(), QWidget* anchor = nullptr);
	void cut();
	void copy();
	void paste();
	void deleteSelectedLines();
	void selectAll();
	// Document-level undo/redo over the config lines; see FilterListUndo for
	// the history semantics. Both re-apply a full snapshot through the same
	// rebuild path as setLines, so they work in either render mode.
	bool canUndo() const;
	bool canRedo() const;
	void undo();
	void redo();

	const QList<std::shared_ptr<AbstractAPOInfo>>& getOutputDevices() const;
	const QList<std::shared_ptr<AbstractAPOInfo>>& getInputDevices() const;
	std::shared_ptr<AbstractAPOInfo> getSelectedDevice() const;
	int getSelectedChannelMask() const;

	const QSet<Item*>& getSelectedItems() const;
	Item* getFocusedItem() const;
	// Plain clicks accepted by controls inside a modern card do not bubble to
	// FilterTable::mousePressEvent. The card calls this to apply the same
	// single-selection/focus result without consuming the control's click.
	void selectOnlyFromCard(Item* item);
	// Keyboard focus that reaches a control inside a card by Tab moves the
	// list's focus marker to that card without changing the selection, so the
	// card's own frame shows where the keyboard is.
	void focusFromCard(Item* item);

	QString getConfigPath() const;
	// MainWindow's DocumentState owns the path. The table asks for it when a
	// row editor needs it, so Save As cannot leave two stored paths disagreeing
	// (audit #467 TD-44).
	void setConfigPathAccessor(std::function<QString()> accessor);

	void openConfig(QString path);
	// A row imported files into the config directory (the Include card's
	// Import): the window moves a tab that has an original open to its copy.
	void reportImportedFiles(const QVector<EqAPO::Import::PlacedFile>& placed);

	int getPreferredWidth();
	void updateSizeHints();

	QSize minimumSizeHint() const override;
	void setMinimumHeightHint(int height);

	void savePreferences();
	void setScrollOffsets(int x, int y);

	void updateAnalysis();
	void setRenderMode(RenderMode mode);
	RenderMode getRenderMode() const;
	// The mode rows are built in: ModernRows falls back to ModernCards
	// under a skin that does not support rows.
	// Asked when rows are built; a skin switch rebuilds every row.
	RenderMode effectiveRenderMode() const;
	// True for both modes that build FilterCardRow widgets.
	bool usesCardRows() const
	{
		return renderMode != LegacyEditor;
	}

	// Facts from the analysis engine's most recent configuration load,
	// filtered by the caller to this table's file.
	// Entry line numbers are 1-based; lookup is by 0-based row index. Facts
	// go stale between a structural edit and the next analysis run - readers
	// treat them as advisory, never as the document.
	void setLoadTraceFacts(const QVector<ConfigLoadTraceEntry>& facts);
	QList<ConfigLoadTraceEntry> loadTraceFactsForRow(int row) const;

signals:
	void linesChanged();
	// Lines were removed by a card's or row's remove button or the Delete
	// command, after the linesChanged that committed the removal to the undo
	// history. Cut and drag-moves do not announce: the lines live on in the
	// clipboard or at the drop. The window offers an undo on it (#456).
	void linesRemoved(int count);
	// The offscreen gates run a table without a MainWindow (audit #275 B6).
	void configOpenRequested(const QString& path);
	void analysisUpdateRequested();
	void filesImported(const QVector<EqAPO::Import::PlacedFile>& placed);

public slots:
	// Announces an edit already written into the document (linesChanged).
	// The legacy filter GUIs' updateModel signal lands here after their row
	// stored the line.
	void notifyLineEdited();
	void updateChannels();
	void addActionTriggered();

protected:
	void resizeEvent(QResizeEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dragLeaveEvent(QDragLeaveEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	bool eventFilter(QObject* obj, QEvent* event) override;
	void showEvent(QShowEvent*) override;

private:
	void releaseRowFocus(QWidget* row);
	void ensureRowVisible(int row);
	int rowForPos(QPoint pos, bool insert);
	QRectF rowRect(int row);
	void disableWheelForWidgets();
	void updateRowWidgets();
	// The single row-GUI selection policy (pure-comment card, card-first
	// lookup, legacy readers, card override for commented lines,
	// decorator gating). Shared by updateGuis() and updateSingleRowGui() so
	// policy edits happen once.
	IFilterGUI* createRowGui(const QString& line, const FilterCardDescriptor* preparedDescriptor = nullptr);
	// Where updateGuis spends its row time, for its trace line.
	struct RowBuildTiming
	{
		qint64 guiNs = 0;
		qint64 rowCtorNs = 0;
		qint64 addNs = 0;
	};
	// Builds the row for the document item at index into grid row index: the
	// row GUI (createRowGui), the row widget for the render mode, the item's
	// GUI preferences and the GUI's signal connections. The one construction
	// updateGuis, updateSingleRowGui and insertRowAt share; descriptor is the
	// card row's presentation (unused in LegacyEditor).
	QWidget* buildRow(int index, Item* item, FilterCardDescriptor descriptor, RowBuildTiming* timing = nullptr);
	// Device and stage facts for the shared document walk, and the fan-out of
	// its per-line flow to the row editors.
	ChannelFlowContext channelFlowContext() const;
	void applyChannelFlow(const std::vector<ChannelFlowAtLine>& flow);
	// Inserts the mime data's lines at dropRow and makes them the selection.
	// Shared by paste() and dropEvent(). Returns the number of inserted lines
	// so the callers can take the incremental single-row path.
	int insertLinesFromMimeData(const QMimeData* mimeData, int dropRow);
	// Incremental structural updates for the card path only: splice one row
	// widget into/out of the grid and re-address the rows below, instead of
	// tearing down and rebuilding every row widget. Both fall back to
	// updateGuis() on any inconsistency, and LegacyEditor always takes the full
	// rebuild (frozen fallback, docs/FilterListUiPolicy.md).
	void insertRowAt(int index);
	void removeRowAt(int index);
	// deleteSelectedLines without the linesRemoved announcement, for cut.
	void removeSelectedLines();
	// Refreshes number/scope of the card rows at document index >= firstRow in
	// place after an incremental splice. Returns false when a row widget is
	// not a FilterCardRow (caller falls back to updateGuis).
	bool renumberRowsBelow(int firstRow, const QVector<FilterCardBuildPlan>& rowPlans);
	// The grid's row widgets indexed by document row (0..items-1), collected in
	// one pass over the layout. QGridLayout::itemAtPosition scans linearly, so
	// per-row lookups in a whole-table loop are quadratic; every such loop
	// walks this vector instead. Slots without a row widget stay null.
	QVector<QWidget*> rowWidgetsByRow() const;
	// Card-path list chrome (shared insertion contract, docs/skins/README.md):
	// the trailing AddCardRow lives in the grid and is rebuilt by updateGuis;
	// the hover-only FilterInsertSeam floats over the first card's top margin
	// and is created once. Both are ModernCards-only; LegacyEditor keeps the
	// frozen toolbar flow.
	void addRowActivated(AddCardRow* addCardRow);
	void insertSeamActivated();
	// Repositions the seam over the first boundary and syncs its visibility
	// (hidden in LegacyEditor and for an empty document).
	void syncListChrome();
	// Records the post-mutation document into undoHistory; connected to this
	// table's own linesChanged in the constructor.
	void commitToHistory();
	// Replaces the document with an undo/redo snapshot and rebuilds the rows,
	// without recording the replacement as a new undo step.
	void applyHistoryState(const QList<QString>& lines);

	QScrollArea* scrollArea = nullptr;
	QGridLayout* gridLayout;
	QLabel* insertArrow;
	FilterInsertSeam* insertSeam = nullptr;
	QPoint dragStartPos;
	bool internalDrag = false;
	// Set by dropEvent when an internal drag drops on this same table as a
	// move: the drop row to commit in mouseMoveEvent once drag->exec returns,
	// instead of mutating the document from inside the drop. -1 outside that
	// window (external drops, copies, cancelled drags).
	int pendingInternalMoveRow = -1;
	// Owns the config lines and the selection state; see FilterListModel for
	// the item ownership rules.
	FilterListModel model;
	// Snapshot history behind undo()/redo(); reset on every setLines (a
	// document load must not undo into the previous file).
	FilterListUndo undoHistory;
	// True while applyHistoryState replays a snapshot, so the resulting
	// linesChanged marks the tab dirty without re-recording the step.
	bool restoringHistory = false;
	QString rowPath;
	unsigned initialRate = 0;
#ifdef Q_OS_WIN
	std::unique_ptr<VolumeWatcher> volumeWatcher;
#endif
	bool scrollingNow = false;
	// True while the app-global wheel-redirect filter is installed; see
	// wheelEvent()/eventFilter().
	bool appWheelFilterInstalled = false;
	QPointF scrollStartPoint;
	QList<std::shared_ptr<AbstractAPOInfo>> outputDevices;
	QList<std::shared_ptr<AbstractAPOInfo>> inputDevices;
	std::shared_ptr<AbstractAPOInfo> selectedDevice;
	int selectedChannelMask = 0;
	std::function<QString()> configPathAccessor;
	// Widget-only gallery fixtures have no OpenDocument. setLines keeps their
	// synthetic path here; a real document always supplies the accessor above.
	QString configPath;
	int minimumHeightHint = 0;
	// Scroll position captured by clearRows() and restored by updateGuis().
	int rebuildScrollX = 0;
	int rebuildScrollY = 0;
	int presetScrollX = -1;
	int presetScrollY = -1;
	RenderMode renderMode = ModernCards;
	// Analysis load facts keyed by 0-based row index; a row can carry more
	// than one entry (an Eval line with inline segments reports both).
	QMultiHash<int, ConfigLoadTraceEntry> loadTraceFacts;
};

template<typename T> inline uint qHash(const QList<T>& list)
{
	uint hashValue = 0;

	for (T t : list)
		hashValue = 31 * hashValue + qHash(t);

	return hashValue;
}

Q_DECLARE_METATYPE(FilterTable::Item*)
