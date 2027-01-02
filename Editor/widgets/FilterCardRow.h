/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>
#include <vector>

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <QToolButton>
#include <QWidget>

#include "Editor/FilterTable.h"
#include "Editor/widgets/ChannelFlow.h"
#include "Editor/widgets/CommandRowFrame.h"
#include "Editor/widgets/FilterCardModel.h"
#include "Editor/widgets/cards/FilterLineCard.h"

class QScrollArea;
class QVBoxLayout;
class ElidedLabel;
class RoutingView;

class FilterCardRow : public QWidget
{
	Q_OBJECT

public:
	FilterCardRow(FilterTable* table, int number, FilterTable::Item* item, IFilterGUI* gui,
		FilterCardDescriptor descriptor, QWidget* parent = nullptr);
	void setChannelFlow(const ChannelFlowAtLine& flow);

	QRect getHeaderRect() const;
	void editText();
	// Pull the document's current selection/focus facts into the skin-owned
	// frame state. FilterTable calls this after every selection mutation; an
	// ordinary repaint is intentionally not responsible for changing state.
	void syncVisualState();
	// In-place refresh of the 1-based row number and the channel/If scope after
	// an incremental row insert/remove above this row, so shifted rows do not
	// need to be rebuilt. Updates exactly what the constructor derived from its
	// number/scope arguments.
	void updateRowPosition(int rowNumber, FilterCardRowScope scope);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	// Fixes an editor scroll wrapper to its content's height, bounded to
	// 24..600 px so a runaway body cannot swallow the table. Returns whether
	// the height changed. Shared with editors that resize their own body
	// (VelvetCardEditor's advanced panel).
	static bool fitEditorScrollHeight(QScrollArea* scroll, int contentHeight);

protected:
	void paintEvent(QPaintEvent*) override;
	void resizeEvent(QResizeEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
	// The body editor stored its line (IFilterGUI::updateModel).
	void cardEdited();
	void addAbove();
	void removeThis();
	void editTextToggled(bool checked);
	void lineEditingFinished();
	void enabledToggled(bool checked);
	void setExpanded(bool open);
	void routingEdited();
	// The phone header's one overflow button: add below, edit as text, move,
	// delete, in a sheet (docs/PhoneLayout.md).
	void openOverflowSheet();
	// Places a phone header's title and summary in their box.
	void layoutPhoneHeaderText();
	// Sizes the header and its buttons on a phone (docs/PhoneLayout.md).
	void fitPhoneHeader();
	void dressPhoneHeaderButton(QToolButton* button, bool narrow);
	// The fold control's glyph: the shared letters on the desktop, a drawn
	// chevron on a phone.
	void syncExpandGlyph();

private:
	// Construction steps, called by the constructor in this order (audit #467
	// TD-38). The card frame step returns the card's column layout, which the
	// body stack joins; the header control step returns the header row, which
	// the identity step continues.
	QVBoxLayout* buildCardFrame();
	QHBoxLayout* buildHeaderControls(int number);
	void buildHeaderIdentity(QHBoxLayout* headerLayout);
	void buildBodyStack(QVBoxLayout* cardLayout);
	// The body page: the Copy routing view, the filter's own editor, or the
	// raw-text card for a line without one.
	void mountBody();
	void mountRawBody();
	void watchPointerSelection(QWidget* root);
	// The body wrapper: the styled editor container and its width-pinned
	// scroll area around the content createContent builds (as a child of the
	// container), added to the body stack as the current page.
	void mountEditorBody(const std::function<QWidget*(QWidget* editorContainer)>& createContent);
	void watchEditorScroll(QScrollArea* scroll);
	void syncEditorScrollHeight(QScrollArea* scroll);
	void applyDescriptor();
	void syncSummaryVisibility();
	void syncHeaderToolTips();
	void rebuildSummary();
	void setEditing(bool editing);
	// deviceChannels is part of the cache key: the same list judges both
	// which Copy targets reach the header and which badges are dashed.
	void buildChannelBadges(const QStringList& channels, const std::vector<std::wstring>& deviceChannels);
	CommandRowInfo currentRowInfo() const;
	// Indent units for the outer margin. Branch/tail rows of the If family
	// (ElseIf/Else/EndIf) follow the active skin's layout policy
	// (ISkin::logicSiblingsIndentAsMembers): a skin that runs a scope lane
	// down the gutter indents them with the members.
	int rowIndentUnits() const;

	FilterTable* table = nullptr;
	FilterTable::Item* item = nullptr;
	IFilterGUI* gui = nullptr;
	FilterCardDescriptor descriptor;
	// 1-based document row, kept current by updateRowPosition; indexes the
	// table's analysis load facts (loadTraceFactsForRow) for currentRowInfo.
	int rowNumber = 0;
	CommandRowDecorations decorations;
	QLabel* rawGlyph = nullptr;
	QLabel* rawText = nullptr;

	CommandRowFrame* cardFrame = nullptr;
	CommandRowInfo visualInfo;
	QWidget* headerWidget = nullptr;
	QLabel* numberLabel = nullptr;
	QLabel* typeBadge = nullptr;
	ElidedLabel* titleLabel = nullptr;
	ElidedLabel* summaryLabel = nullptr;
	QWidget* channelBadgeContainer = nullptr;
	QHBoxLayout* channelBadgeLayout = nullptr;
	QToolButton* enabledButton = nullptr;
	QToolButton* expandButton = nullptr;
	QToolButton* addButton = nullptr;
	QToolButton* removeButton = nullptr;
	QToolButton* editButton = nullptr;
	QToolButton* overflowButton = nullptr;
	QWidget* phoneTextBox = nullptr;
	// How far a phone header gave up room for its title (layoutPhoneHeaderText):
	// 0 nothing, 2 letter spacing, 3 also the badge, 4 also the chevron's width.
	int phoneCompactStage = 0;
	int phoneHeaderInsetTop = 0;
	int phoneHeaderInsetBottom = 0;
	QFont titleFullFont;
	int badgeFullWidth = 0;
	int chevronFullWidth = 0;
	// The phone shell's card header: chevron, power, badge, title and one
	// overflow button; number, +, bin and code mark leave the header.
	bool phoneHeader = false;
	QStackedWidget* bodyStack = nullptr;
	QLineEdit* lineEdit = nullptr;
	RoutingView* routingView = nullptr;
	QStringList renderedChannelBadges;
	// The device channels the rendered badges were judged against (virtual
	// or not), so a device change redraws them.
	std::vector<std::wstring> renderedBadgeDeviceChannels;
	bool editingDone = false;
	// Set while the event that took the raw editor's focus away is still
	// being delivered (cleared from the event loop right after). A press on
	// the raw-line toggle reaches the button only after Qt has moved the
	// focus, so this tells the toggle that its own press already closed the
	// editor (#456).
	bool editorClosedByFocusLoss = false;
	bool expanded = false;
	// Decided once, before the frame is built (FilterTable::ModernRows):
	// the row has no header strip, and the header's controls stand at the
	// left of the editor or content on the same line.
	bool inlineRow = false;
	// The row mounts an editor (its GUI or the Copy routing view); otherwise
	// it is a body-less line. Set before the frame is built.
	bool hasEditor = false;
	// Which card the line of a Filter row opens in; None for every other row.
	FilterLineCard filterCard = FilterLineCard::None;
	// The fixed title cell after the left column of a row.
	static constexpr int InlineTitleWidth = 132;
	// Adds a cell after the left column of a row: in a row with an editor it
	// sits in the top band, in a body-less row it is centred on the line.
	void addRowCell(QBoxLayout* layout, QWidget* cell, int stretch);
	// Whether the row's editor already prints the unit's name, so the title
	// cell would say it twice.
	bool rowEditorNamesItself() const;
	// Whether the row centres its markers on the whole row instead of the
	// top band (a Copy row, whose routing board is the row).
	bool centresRowMarkers() const;
	// Puts the title into a row's narrow title cell.
	void setRowTitle(const QString& title);
	// Whether the raw line editor is open.
	bool rawEditing() const;
};
