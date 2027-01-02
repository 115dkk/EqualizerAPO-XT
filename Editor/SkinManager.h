/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QIcon>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>

#include "SkinTokens.h"

class FilterPickerView;
class IRoutingRenderer;
class ISkin;
class QFileDialog;
class QFont;
class QPainter;
class QRect;
class QToolBar;
class QWidget;
class ReferenceCardView;
enum class ReferenceCardKind;
struct AnalysisGraphState;
struct BadgeTreatment;
struct CommandRowInfo;
struct FieldCaptionText;
struct GraphicEQPlotState;
struct SpatialFieldState;
struct KnobState;
enum class KnobGesture;
struct ListChromeState;
struct SegmentedControlState;
struct PhoneControlMetrics;
struct PhoneControlProbe;
struct SkinControlContract;
struct VstBusFrameState;
struct VstBusSelectorState;
struct VstSlotFillCellState;
struct VstSlotFillRailState;
struct VstSlotFillBlockMetrics;
struct VstSlotFillBlockState;
enum class VstSlotFillArrangement;

class SkinManager : public QObject
{
	Q_OBJECT

public:
	static SkinManager* instance();

	const SkinTokens& tokens() const;
	const QString& currentSkinId() const;
	bool isDark() const;
	void applySkin(const QString& skinId, bool dark);

	// The heritage presentation behind the LegacyEditor mode: no stylesheet, the
	// platform's standard palette, and classic light token values for the few
	// custom painters (analysis graph, knobs). The legacy rows are meant to be
	// the unmodernized original editor, not skinned widgets inside modern
	// chrome.
	void applyHeritage();
	bool isHeritage() const;

	// The Copy routing renderer for the active skin. Each skin draws channel
	// routing in a completely different way (crosspoint matrix, step list, node
	// graph, ...). Returns nullptr when the skin has no dedicated renderer yet,
	// in which case the caller falls back to the legacy CopyFilterGUI.
	// Always nullptr in heritage mode so Copy falls back to the classic
	// CopyFilterGUI graphics scene.
	IRoutingRenderer* routingRenderer() const;

	// Paint a knob through the active skin (ISkin::paintKnob) with the current
	// tokens. Called by AudioKnob::paintEvent; the widget keeps all input
	// handling and hands only the painting to the skin.
	void paintKnob(QPainter& painter, const QRect& rect, const KnobState& state) const;
	// What the active skin's knob draws into a box of that size
	// (ISkin::knobInkHeight).
	int knobInkHeight(const QSize& box) const;
	// The pointer gesture the active skin's knobs use (ISkin::knobGesture).
	KnobGesture knobGesture() const;

	// Per-command-type row chrome, delegated to the active skin with the
	// current tokens (see the ISkin hooks for semantics).
	QString cardFrameStyle(const CommandRowInfo& info) const;
	QString cardHeaderStyle(const CommandRowInfo& info) const;
	BadgeTreatment badgeTreatment(const CommandRowInfo& info, const QString& typeColor, const QString& badgeToken) const;
	void prepareCommandRow(const CommandRowInfo& info, QWidget* card, QWidget* header, QWidget* body) const;
	bool supportsRowMode() const;
	// Queries the registered skin without changing the application theme.
	static bool skinSupportsRows(const QString& skinId);
	void paintCardChrome(QPainter& painter, const QRect& rect, const CommandRowInfo& info) const;
	bool paintScopeGutter(QPainter& painter, const QSize& size, const CommandRowInfo& info) const;
	bool paintChannelBadge(QPainter& painter, const QRect& rect, const QString& channel,
		bool virtualChannel) const;
	QIcon powerToggleIcon(bool enabled) const;
	bool logicSiblingsIndentAsMembers() const;
	bool showsUnusableVstBusStrip() const;
	// What the active skin promises about its controls (ISkin::controlContract).
	SkinControlContract controlContract() const;
	// The active skin's phone control metrics (ISkin::phoneControlMetrics).
	PhoneControlMetrics phoneControlMetrics(const PhoneControlProbe& probe) const;

	// List-level insertion chrome, delegated to the active skin (see
	// ISkin::paintAddRow / ISkin::paintInsertSeam). In heritage mode the
	// AddCardRow/FilterInsertSeam widgets are never created, so these are only
	// reached with an active skin.
	void paintAddRow(QPainter& painter, const QRect& rect, const ListChromeState& state) const;
	void paintInsertSeam(QPainter& painter, const QRect& rect, const ListChromeState& state) const;

	// The GraphicEQ card's response plot (ISkin::paintGraphicEqPlot).
	void paintGraphicEqPlot(QPainter& painter, const GraphicEQPlotState& state) const;

	// The SpatialObjects card's field (ISkin::paintSpatialField).
	void paintSpatialField(QPainter& painter, const SpatialFieldState& state) const;

	// The analysis dock's response graph (ISkin::paintAnalysisGraph). In
	// heritage mode the neutral base rendering answers with the classic look.
	void paintAnalysisGraph(QPainter& painter, const AnalysisGraphState& state) const;

	// A row of mutually exclusive choices (ISkin::paintSegmentedControl). Like
	// the analysis graph, heritage mode answers with the neutral base rendering
	// so no skin instrument leaks into legacy rows.
	void paintSegmentedControl(QPainter& painter, const SegmentedControlState& state) const;
	// The active skin's layout for that control (ISkin::segmentedControlAxis,
	// ISkin::segmentedControlSizeHint), asked by the widget before it
	// hit-tests and when it reports its size.
	Qt::Orientation segmentedControlAxis(int optionCount) const;
	QSize segmentedControlSizeHint(const QStringList& labels, const QFont& font) const;

	// The VST bus strip's format selectors and surrounding frame
	// (ISkin::paintVstBusSelector / ISkin::paintVstBusFrame). Every skin
	// answers both; heritage mode never builds the modern VST card, so
	// HeritageSkin's neutral answer is never reached.
	void paintVstBusSelector(QPainter& painter, const VstBusSelectorState& state) const;
	// The active skin's text for a card's field caption (ISkin::fieldCaption).
	QString fieldCaption(const FieldCaptionText& text) const;
	void paintVstBusFrame(QPainter& painter, const VstBusFrameState& state) const;

	// The VST channel-fill rails (ISkin::paintVstSlotFillCell /
	// ISkin::paintVstSlotFillRail). Same heritage reasoning as the bus strip.
	QSize vstSlotFillCellSize(const QString& role, const QString& value) const;
	void paintVstSlotFillCell(QPainter& painter, const VstSlotFillCellState& state) const;
	void paintVstSlotFillRail(QPainter& painter, const VstSlotFillRailState& state) const;
	// The fill arrangement and the joined block (ISkin::vstSlotFillArrangement,
	// ISkin::vstSlotFillBlockMetrics, ISkin::vstSlotFillBlockColumnWidth,
	// ISkin::paintVstSlotFillBlock).
	VstSlotFillArrangement vstSlotFillArrangement() const;
	VstSlotFillBlockMetrics vstSlotFillBlockMetrics(bool collapsed) const;
	int vstSlotFillBlockColumnWidth(const QString& role, const QString& value, bool output) const;
	void paintVstSlotFillBlock(QPainter& painter, const VstSlotFillBlockState& state) const;

	// The "add filter" picker view for the active skin (ISkin::createFilterPicker).
	FilterPickerView* createFilterPicker(QWidget* parent) const;  // injects tokens()

	// The reference-card body view for the active skin
	// (ISkin::createReferenceCardView). kind is ReferenceCardState::kind.
	ReferenceCardView* createReferenceCardView(ReferenceCardKind kind, QWidget* parent) const;

	// Main toolbar icons/chrome for the active skin (ISkin::styleMainToolbar).
	void styleMainToolbar(QToolBar* toolBar) const;

	// Navigation chrome of a non-native file dialog for the active skin
	// (ISkin::styleFileDialog), then the skin's entry pictograms
	// (ISkin::fileIconProvider). No-op in heritage mode; the shared
	// dialog setup (FileDialogs::prepareFileDialog) keeps the dialog native
	// there.
	void styleFileDialog(QFileDialog* dialog) const;

	// Painted title-bar decoration for the active skin (ISkin::paintTitleBarChrome).
	void paintTitleBarChrome(QPainter& painter, const QRect& rect) const;

signals:
	void skinChanged(const SkinTokens& tokens);

private:
	explicit SkinManager(QObject* parent = nullptr);

	// Class invariant: never null. The constructor and applySkin use
	// Skins::byId, which falls back to studio; applyHeritage uses the
	// HeritageSkin singleton.
	ISkin* activeSkin = nullptr;
	SkinTokens currentTokens;
	QString skinId = QStringLiteral("studio");
	bool darkMode = true;
	bool heritageMode = false;
	// True once applySkin() has dressed the application at least once. The
	// constructor seeds skinId/tokens without applying a stylesheet, so the
	// same-skin short-circuit in applySkin() must not fire before then.
	bool sheetApplied = false;
};
