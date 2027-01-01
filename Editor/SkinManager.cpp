/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SkinManager.h"
#include "Editor/widgets/WindowOutline.h"

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileDialog>
#include <QWidget>

#include "services/logging/Logging.h"
#include "services/diagnostics/CrashHandler.h"
#include "skins/ISkin.h"
#include "skins/Skins.h"
#include "Editor/skins/HeritageSkin.h"
#include "skins/SkinThemeData.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneStyle.h"
#include "Editor/widgets/TitleBarSkin.h"

namespace
{
// The caption strips' view of the active skin (TitleBarSkin). The strip lives
// in code the Device Selector compiles too, so it cannot ask SkinManager
// itself.
class ActiveTitleBarSkin : public TitleBarSkin
{
public:
	explicit ActiveTitleBarSkin(SkinManager* manager)
		: TitleBarSkin(manager), manager(manager)
	{
		connect(manager, &SkinManager::skinChanged, this, &TitleBarSkin::changed);
	}

	QColor ink() const override
	{
		return QColor(manager->tokens().text);
	}

	void paintChrome(QPainter& painter, const QRect& rect) const override
	{
		manager->paintTitleBarChrome(painter, rect);
	}

	QColor windowEdge(bool active) const override
	{
		return WindowOutline::color(manager->tokens(), active);
	}

private:
	SkinManager* manager;
};
}

SkinManager::SkinManager(QObject* parent)
	: QObject(parent)
{
	// Establishes the never-null invariant on activeSkin (see the header).
	activeSkin = Skins::byId(skinId);
	Q_ASSERT(activeSkin != nullptr);
	skinId = activeSkin->id();
	currentTokens = activeSkin->tokens(darkMode);
	TitleBarSkin::install(new ActiveTitleBarSkin(this));
}

SkinManager* SkinManager::instance()
{
	static SkinManager manager;
	return &manager;
}

const SkinTokens& SkinManager::tokens() const
{
	return currentTokens;
}

const QString& SkinManager::currentSkinId() const
{
	return skinId;
}

bool SkinManager::skinSupportsRows(const QString& skinId)
{
	return Skins::byId(skinId)->supportsRowMode();
}

bool SkinManager::isDark() const
{
	return darkMode;
}

bool SkinManager::isHeritage() const
{
	return heritageMode;
}

void SkinManager::applyHeritage()
{
#ifdef Q_OS_WIN
	CrashHandler::setBreadcrumb(L"applyHeritage (Legacy editor)");
#endif
	LogFStatic(L"Applying heritage presentation (Legacy editor)");

	heritageMode = true;
	// The heritage identity - classic light tokens, no QSS, no routing view,
	// native toolbar/dialog, neutral base painters - lives in HeritageSkin
	// (audit #275 B5); this method only does the app-level work.
	activeSkin = heritageSkin();
	skinId = activeSkin->id();
	darkMode = false;
	currentTokens = activeSkin->tokens(false);

	qApp->setStyleSheet(QString());
	qApp->setPalette(qApp->style()->standardPalette());

	emit skinChanged(currentTokens);
	for (QWidget* widget : qApp->allWidgets())
		widget->update();

	LogFStatic(L"Heritage presentation applied");
}

// The @TOKEN@ substitution lives in SkinThemeData::substituteTokens so
// satellite tools (DeviceSelector) dress the same sheets identically.

void SkinManager::applySkin(const QString& newSkinId, bool dark)
{
	// Re-dressing the app with the identical sheet is not free: Qt re-resolves
	// the stylesheet against every live widget. At startup this used to run
	// three times (main(), loadPreferences() before and after the open-files
	// restore); the post-restore pass alone re-polished every filter card and
	// took seconds on a large config.
	//
	// This early return is part of ISkin::styleMainToolbar's contract: a
	// same-skin, same-mode re-apply sets no sheet (so no StyleChange) and
	// emits no skinChanged, so nothing that listens for either runs.
	// Emitting skinChanged here instead would rebuild every row on each such
	// call. Callers that need the toolbar dressed anyway call the hook
	// themselves (MainWindow::applyRedesignPreferences).
	if (sheetApplied && !heritageMode && darkMode == dark
		&& Skins::byId(newSkinId)->id() == skinId)
	{
		LogFStatic(L"Skin %s (dark=%d) already active, skipping re-apply",
			skinId.toStdWString().c_str(), dark ? 1 : 0);
		return;
	}

	heritageMode = false;
	// Breadcrumb + unconditional log line: a skin-switch crash reported from
	// the field must identify the dying skin in the crash report and in
	// %TEMP%\EqualizerAPO.log.
#ifdef Q_OS_WIN
	CrashHandler::setBreadcrumb(QStringLiteral("applySkin %1 dark=%2").arg(newSkinId).arg(dark).toStdWString());
#endif
	LogFStatic(L"Applying skin %s (dark=%d)", newSkinId.toStdWString().c_str(), dark ? 1 : 0);

	// Skins::byId applies legacy aliases (glassy->studio, industrial->rack) and
	// falls back to the studio skin for unknown ids.
	activeSkin = Skins::byId(newSkinId);
	skinId = activeSkin->id();
	darkMode = dark;
	currentTokens = activeSkin->tokens(darkMode);

	// The process-wide QSS/palette/font contract is shared with companion
	// executables. The Editor keeps its CustomStyle, so Fusion is not reset.
	SkinThemeData::applyToApplication(*qApp, skinId, darkMode, false, true,
		PhoneLayout::active() ? PhoneStyle::listSheet(currentTokens) : QString());

	sheetApplied = true;
	emit skinChanged(currentTokens);
	for (QWidget* widget : qApp->allWidgets())
		widget->update();

	LogFStatic(L"Skin %s applied", skinId.toStdWString().c_str());
}

// The forwarders delegate without a null check because activeSkin always names
// either a registered skin or the HeritageSkin singleton (see the header).

IRoutingRenderer* SkinManager::routingRenderer() const
{
	return activeSkin->routingRenderer();
}

void SkinManager::paintKnob(QPainter& painter, const QRect& rect, const KnobState& state) const
{
	// HeritageSkin inherits the base painter, which is exactly the heritage
	// AudioKnob rendering; no conditional needed.
	activeSkin->paintKnob(painter, rect, state, currentTokens);
}

int SkinManager::knobInkHeight(const QSize& box) const
{
	return activeSkin->knobInkHeight(box, currentTokens);
}

KnobGesture SkinManager::knobGesture() const
{
	return activeSkin->knobGesture();
}

QString SkinManager::cardFrameStyle(const CommandRowInfo& info) const
{
	return activeSkin->cardFrameStyle(info, currentTokens);
}

QString SkinManager::cardHeaderStyle(const CommandRowInfo& info) const
{
	return activeSkin->cardHeaderStyle(info, currentTokens);
}

BadgeTreatment SkinManager::badgeTreatment(const CommandRowInfo& info, const QString& typeColor, const QString& badgeToken) const
{
	return activeSkin->badgeTreatment(info, typeColor, badgeToken, currentTokens);
}

void SkinManager::prepareCommandRow(const CommandRowInfo& info, QWidget* card, QWidget* header, QWidget* body) const
{
	// The tokens come from here rather than from each skin reaching back into this
	// singleton, which is what all five did before the hook took them.
	activeSkin->prepareCommandRow(info, card, header, body, tokens());
}

bool SkinManager::supportsRowMode() const
{
	return activeSkin->supportsRowMode();
}

void SkinManager::paintCardChrome(QPainter& painter, const QRect& rect, const CommandRowInfo& info) const
{
	activeSkin->paintCardChrome(painter, rect, info, currentTokens);
}

bool SkinManager::paintScopeGutter(QPainter& painter, const QSize& size, const CommandRowInfo& info) const
{
	return activeSkin->paintScopeGutter(painter, size, info, currentTokens);
}

bool SkinManager::paintChannelBadge(QPainter& painter, const QRect& rect, const QString& channel,
	bool virtualChannel) const
{
	return activeSkin->paintChannelBadge(painter, rect, channel, virtualChannel, currentTokens);
}

QIcon SkinManager::powerToggleIcon(bool enabled) const
{
	return activeSkin->powerToggleIcon(enabled, currentTokens);
}

bool SkinManager::logicSiblingsIndentAsMembers() const
{
	return activeSkin->logicSiblingsIndentAsMembers();
}

bool SkinManager::showsUnusableVstBusStrip() const
{
	return activeSkin->showsUnusableVstBusStrip();
}

SkinControlContract SkinManager::controlContract() const
{
	return activeSkin->controlContract();
}

PhoneControlMetrics SkinManager::phoneControlMetrics(const PhoneControlProbe& probe) const
{
	return activeSkin->phoneControlMetrics(probe, currentTokens);
}

void SkinManager::paintAddRow(QPainter& painter, const QRect& rect, const ListChromeState& state) const
{
	activeSkin->paintAddRow(painter, rect, state, currentTokens);
}

void SkinManager::paintInsertSeam(QPainter& painter, const QRect& rect, const ListChromeState& state) const
{
	activeSkin->paintInsertSeam(painter, rect, state, currentTokens);
}

void SkinManager::paintGraphicEqPlot(QPainter& painter, const GraphicEQPlotState& state) const
{
	activeSkin->paintGraphicEqPlot(painter, state, currentTokens);
}

void SkinManager::paintSpatialField(QPainter& painter, const SpatialFieldState& state) const
{
	activeSkin->paintSpatialField(painter, state, currentTokens);
}

void SkinManager::paintAnalysisGraph(QPainter& painter, const AnalysisGraphState& state) const
{
	activeSkin->paintAnalysisGraph(painter, state, currentTokens);
}

void SkinManager::paintSegmentedControl(QPainter& painter, const SegmentedControlState& state) const
{
	activeSkin->paintSegmentedControl(painter, state, currentTokens);
}

Qt::Orientation SkinManager::segmentedControlAxis(int optionCount) const
{
	return activeSkin->segmentedControlAxis(optionCount);
}

QSize SkinManager::segmentedControlSizeHint(const QStringList& labels, const QFont& font) const
{
	return activeSkin->segmentedControlSizeHint(labels, font);
}

void SkinManager::paintVstBusSelector(QPainter& painter, const VstBusSelectorState& state) const
{
	activeSkin->paintVstBusSelector(painter, state, currentTokens);
}

QString SkinManager::fieldCaption(const FieldCaptionText& text) const
{
	return activeSkin->fieldCaption(text);
}

void SkinManager::paintVstBusFrame(QPainter& painter, const VstBusFrameState& state) const
{
	activeSkin->paintVstBusFrame(painter, state, currentTokens);
}

QSize SkinManager::vstSlotFillCellSize(const QString& role, const QString& value) const
{
	return activeSkin->vstSlotFillCellSize(role, value, currentTokens);
}

void SkinManager::paintVstSlotFillCell(QPainter& painter, const VstSlotFillCellState& state) const
{
	activeSkin->paintVstSlotFillCell(painter, state, currentTokens);
}

void SkinManager::paintVstSlotFillRail(QPainter& painter, const VstSlotFillRailState& state) const
{
	activeSkin->paintVstSlotFillRail(painter, state, currentTokens);
}

VstSlotFillArrangement SkinManager::vstSlotFillArrangement() const
{
	return activeSkin->vstSlotFillArrangement();
}

VstSlotFillBlockMetrics SkinManager::vstSlotFillBlockMetrics(bool collapsed) const
{
	return activeSkin->vstSlotFillBlockMetrics(collapsed, currentTokens);
}

int SkinManager::vstSlotFillBlockColumnWidth(const QString& role, const QString& value, bool output) const
{
	return activeSkin->vstSlotFillBlockColumnWidth(role, value, output, currentTokens);
}

void SkinManager::paintVstSlotFillBlock(QPainter& painter, const VstSlotFillBlockState& state) const
{
	activeSkin->paintVstSlotFillBlock(painter, state, currentTokens);
}

FilterPickerView* SkinManager::createFilterPicker(QWidget* parent) const
{
	return activeSkin->createFilterPicker(parent, tokens());
}

ReferenceCardView* SkinManager::createReferenceCardView(ReferenceCardKind kind, QWidget* parent) const
{
	return activeSkin->createReferenceCardView(kind, parent, tokens());
}

void SkinManager::paintTitleBarChrome(QPainter& painter, const QRect& rect) const
{
	activeSkin->paintTitleBarChrome(painter, rect, currentTokens);
}

void SkinManager::styleMainToolbar(QToolBar* toolBar) const
{
	if (toolBar == nullptr)
		return;
	// Reset the shared mutable toolbar state before delegating so one skin's
	// choices cannot leak across a live skin switch (minimal sets
	// Qt::ToolButtonTextOnly; everyone else expects icon-only).
	toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
	activeSkin->styleMainToolbar(toolBar, currentTokens);
}

void SkinManager::styleFileDialog(QFileDialog* dialog) const
{
	activeSkin->styleFileDialog(dialog, currentTokens);
	if (dialog == nullptr)
		return;
	// The entry pictograms: the skin keeps its provider alive (the dialog
	// does not own it), and heritage answers nullptr to stay native.
	QAbstractFileIconProvider* iconProvider = activeSkin->fileIconProvider(currentTokens);
	if (iconProvider != nullptr)
		dialog->setIconProvider(iconProvider);
}
