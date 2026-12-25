/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstEditorView.h"

#include <utility>

#include <QApplication>
#include <QCoreApplication>
#include <QBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QWindow>

#include "BottomSheet.h"
#include "Editor/SkinManager.h"
#include "Editor/widgets/cards/VstEditorPanel.h"
#include "PhoneAppBar.h"
#include "PhoneLayout.h"
#include "PhoneScreen.h"
#include "PhoneStyle.h"
#include "VstEditorCanvas.h"

namespace
{
const SkinTokens& activeTokens()
{
	return SkinManager::instance()->tokens();
}

// The app bar's ground, with its line towards the picture: under a bar across
// the top, at the right of one down the side.
class EditorBar : public QWidget
{
public:
	using QWidget::QWidget;

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.fillRect(rect(), QColor(activeTokens().surface));
		painter.fillRect(height() > width() ? QRect(width() - 1, 0, 1, height()) : QRect(0, height() - 1, width(), 1),
			QColor(activeTokens().border));
	}
};

PhoneIconButton* barButton(QWidget* bar, const QString& objectName, const QString& name)
{
	auto* button = new PhoneIconButton(bar);
	button->setObjectName(objectName);
	button->setToolTip(name);
	button->setAccessibleName(name);
	return button;
}

// Margins of what stands in the middle of the view instead of a picture, and
// its widest.
constexpr int NoticeMargin = 24;
constexpr int NoticeWidth = 420;
}

VstEditorView::VstEditorView(QWidget* window, VstEditorSource* source, std::function<void()> showParameters)
	: QWidget(window), host(window), source(source), showParameters(std::move(showParameters))
{
	setObjectName(QStringLiteral("VstEditorView"));
	setAttribute(Qt::WA_OpaquePaintEvent);
	setFocusPolicy(Qt::StrongFocus);

	name = source->title();
	const QString parameters = QCoreApplication::translate("VSTCardEditor", "Parameters");
	bar = new EditorBar(this);
	bar->setObjectName(QStringLiteral("VstEditorBar"));
	barLayout = new QBoxLayout(QBoxLayout::LeftToRight, bar);
	barLayout->setContentsMargins(4, 4, 4, 4);
	barLayout->setSpacing(0);
	title = new PhoneTitleButton(bar);
	title->setLocation(name, true, false);
	title->setToolTip(name);
	title->setAccessibleName(QCoreApplication::translate("PhoneAppBar", "Back from %1").arg(name));
	connect(title, &QAbstractButton::clicked, this, &VstEditorView::dismiss);
	barLayout->addWidget(title, 1);
	// It comes and goes with the zoom, so it stands before the others: they
	// keep their places, and the name gives way.
	fitButton = barButton(bar, QStringLiteral("VstEditorFitButton"), tr("Fit to screen"));
	barLayout->addWidget(fitButton);
	keyboardButton = barButton(bar, QStringLiteral("VstEditorKeyboardButton"), tr("Keyboard"));
	barLayout->addWidget(keyboardButton);
	parametersButton = barButton(bar, QStringLiteral("VstEditorParametersButton"), parameters);
	parametersButton->setVisible(static_cast<bool>(this->showParameters));
	barLayout->addWidget(parametersButton);

	canvas = new VstEditorCanvas(source, this);
	canvas->setAccessibleName(name);
	connect(fitButton, &QAbstractButton::clicked, canvas, &VstEditorCanvas::fit);
	connect(keyboardButton, &QAbstractButton::clicked, canvas, [this]() { canvas->setKeyboard(!canvas->keyboard()); });
	connect(canvas, &VstEditorCanvas::keyboardChanged, this, &VstEditorView::dress);
	connect(canvas, &VstEditorCanvas::zoomChanged, this, [this]() {
		fitButton->setVisible(state == State::Shown && !canvas->fitted());
	});

	progress = new SheetProgress(QCoreApplication::translate("VSTCardEditor", "Loading plugin..."), this);
	notice = new QWidget(this);
	notice->setObjectName(QStringLiteral("VstEditorNotice"));
	auto* column = new QVBoxLayout(notice);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(8);
	sentence = new QLabel(notice);
	sentence->setObjectName(QStringLiteral("VstEditorSentence"));
	sentence->setWordWrap(true);
	sentence->setAlignment(Qt::AlignCenter);
	column->addWidget(sentence);
	detail = new QLabel(notice);
	detail->setObjectName(QStringLiteral("VstEditorDetail"));
	detail->setWordWrap(true);
	detail->setAlignment(Qt::AlignCenter);
	column->addWidget(detail);
	auto* onward = new PhoneTextButton(notice);
	onward->setObjectName(QStringLiteral("VstEditorOnwardButton"));
	onward->setText(parameters);
	onward->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	onward->setVisible(static_cast<bool>(this->showParameters));
	column->addWidget(onward, 0, Qt::AlignHCenter);
	for (QAbstractButton* button : { static_cast<QAbstractButton*>(parametersButton), static_cast<QAbstractButton*>(onward) })
	{
		connect(button, &QAbstractButton::clicked, this, [this]() {
			canvas->setKeyboard(false);
			if (this->showParameters)
				this->showParameters();
		});
	}

	connect(source, &VstEditorSource::opened, this, [this]() {
		if (this->source != nullptr)
			turnFor(this->source->editorSize());
	});
	connect(source, &VstEditorSource::canvasChanged, this, [this]() {
		if (state == State::Opening && this->source != nullptr && !this->source->canvas().isNull())
			setState(State::Shown);
	});
	connect(source, &VstEditorSource::failed, this, &VstEditorView::fail);
	connect(source, &VstEditorSource::closed, this, &VstEditorView::sourceGone);
	connect(source, &QObject::destroyed, this, &VstEditorView::sourceGone);
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		dress();
		update();
	});
	// A sheet that closes over the view hands the focus to whichever widget
	// comes next, which may be one of the window under it: Back would then
	// reach the window.
	connect(qApp, &QApplication::focusChanged, this, &VstEditorView::holdFocus, Qt::QueuedConnection);
	if (window != nullptr)
	{
		if (QWindow* handle = window->windowHandle())
			connect(handle, &QWindow::safeAreaMarginsChanged, this, &VstEditorView::place);
	}
	dress();
	setState(State::Opening);
	hide();
}

VstEditorView::~VstEditorView()
{
	// The window went away with the view still open.
	if (!closing && source != nullptr)
	{
		source->disconnect(this);
		source->stop();
	}
	if (!closing)
		PhoneScreen::releaseLandscape();
}

void VstEditorView::open()
{
	place();
	show();
	raise();
	qApp->installEventFilter(this);
	canvas->setFocus(Qt::PopupFocusReason);
}

void VstEditorView::dismiss()
{
	if (closing)
		return;
	closing = true;
	canvas->setLive(false);
	if (source != nullptr)
	{
		source->disconnect(this);
		source->disconnect(canvas);
		source->stop();
	}
	PhoneScreen::releaseLandscape();
	hide();
	deleteLater();
}

// Most editors are drawn for a desktop, wider than tall, and come out half as
// large again on a phone's long side. A tall one keeps the window as it is.
void VstEditorView::turnFor(const QSize& editor)
{
	if (editor.width() > editor.height())
		PhoneScreen::holdLandscape();
}

// Down the left side of a window wider than tall the bar leaves the picture the
// whole height, which is what a phone on its side is short of. Its name has no
// room there and goes; the arrow stays at the top.
void VstEditorView::layBar(bool upright)
{
	const QBoxLayout::Direction direction = upright ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
	if (barLayout->direction() == direction)
		return;
	barLayout->setDirection(direction);
	title->setLocation(upright ? QString() : name, true, false);
	barLayout->setStretchFactor(title, upright ? 0 : 1);
	if (upright)
	{
		title->setFixedSize(PhoneLayout::TouchTarget, PhoneLayout::TouchTarget);
		barLayout->insertStretch(1, 1);
	}
	else
	{
		title->setMinimumSize(0, 0);
		title->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
		delete barLayout->takeAt(1);
	}
}

// The source must not be touched again.
void VstEditorView::sourceGone()
{
	source = nullptr;
	dismiss();
}

void VstEditorView::fail(const QString& message)
{
	sentence->setText(wasShown ? tr("The panel stopped working.") : tr("The panel could not be opened."));
	const QString line = message.section(QLatin1Char('\n'), 0, 0).trimmed();
	detail->setText(line);
	detail->setVisible(!line.isEmpty());
	setState(State::Failed);
}

void VstEditorView::setState(State next)
{
	state = next;
	wasShown = wasShown || state == State::Shown;
	canvas->setLive(state == State::Shown);
	progress->setVisible(state == State::Opening);
	notice->setVisible(state == State::Failed);
	keyboardButton->setEnabled(state == State::Shown);
	fitButton->setVisible(state == State::Shown && !canvas->fitted());
	place();
}

void VstEditorView::place()
{
	if (host == nullptr)
		return;
	setGeometry(host->rect());
	// The system bars and a camera cutout; the bottom one can be the host
	// preview's stand-in.
	const QWindow* handle = window()->windowHandle();
	QMargins inset = handle != nullptr ? handle->safeAreaMargins() : QMargins();
	inset.setBottom(PhoneLayout::bottomInset(this));
	const QRect area = rect().marginsRemoved(inset);
	const bool upright = area.width() > area.height();
	layBar(upright);
	bar->setGeometry(area.left(), area.top(), upright ? PhoneLayout::AppBarHeight : area.width(),
		upright ? area.height() : PhoneLayout::AppBarHeight);
	const QRect rest = upright ? area.adjusted(PhoneLayout::AppBarHeight, 0, 0, 0)
		: area.adjusted(0, PhoneLayout::AppBarHeight, 0, 0);
	canvas->setGeometry(rest);

	const int width = qMin(rest.width(), NoticeWidth);
	const int left = rest.left() + (rest.width() - width) / 2;
	const int rowHeight = progress->sizeHint().height();
	progress->setGeometry(left, rest.top() + (rest.height() - rowHeight) / 2, width, rowHeight);
	notice->layout()->activate();
	const int textWidth = width - 2 * NoticeMargin;
	const int height = notice->layout()->hasHeightForWidth() ? notice->layout()->heightForWidth(textWidth)
		: notice->sizeHint().height();
	notice->setGeometry(left + NoticeMargin, rest.top() + qMax(0, (rest.height() - height) / 2), textWidth, height);
}

void VstEditorView::dress()
{
	const SkinTokens& tokens = activeTokens();
	const QColor ink(tokens.text);
	fitButton->setIcon(PhoneStyle::icon(QStringLiteral(":/icons/modern/zoom-fit.svg"), ink));
	// In the accent while the keys go to the plug-in.
	keyboardButton->setIcon(PhoneStyle::icon(QStringLiteral(":/icons/modern/keyboard.svg"),
		canvas->keyboard() ? QColor(tokens.accent) : ink));
	parametersButton->setIcon(PhoneStyle::icon(QStringLiteral(":/icons/modern/view-list.svg"), ink));
	setStyleSheet(QStringLiteral(
		"#VstEditorBar, #VstEditorCanvas, #VstEditorNotice, #BottomSheetProgress, #PhoneTitleButton"
		" { background: transparent; border: none; }"
		"#VstEditorSentence { color: %1; background: transparent; border: none; }"
		"#VstEditorDetail { color: %2; background: transparent; border: none; }").arg(tokens.text, tokens.mutedText));
}

// Back and the keys stay with the view while no sheet lies over it.
void VstEditorView::holdFocus()
{
	const QWidget* focused = QApplication::focusWidget();
	if (closing || host == nullptr || !isVisible() || !window()->isActiveWindow()
		|| (focused != nullptr && isAncestorOf(focused)))
		return;
	for (const BottomSheet* sheet : host->findChildren<BottomSheet*>())
	{
		if (sheet->isVisible())
			return;
	}
	canvas->setFocus(Qt::OtherFocusReason);
}

bool VstEditorView::event(QEvent* event)
{
	// Every key belongs to the open view: a window shortcut (Back leaves the
	// file, Delete removes a card) must not act on the window under it.
	if (event->type() == QEvent::ShortcutOverride)
	{
		event->accept();
		return true;
	}
	return QWidget::event(event);
}

void VstEditorView::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.fillRect(rect(), QColor(activeTokens().background));
}

void VstEditorView::mousePressEvent(QMouseEvent* event)
{
	event->accept();
}

void VstEditorView::keyPressEvent(QKeyEvent* event)
{
	event->accept();
	if (event->key() != Qt::Key_Back && event->key() != Qt::Key_Escape)
		return;
	// Back puts the keyboard away first. Escape gets here only while the
	// keyboard is away; with it, Escape goes to the plug-in.
	if (canvas->keyboard())
		canvas->setKeyboard(false);
	else
		dismiss();
}

void VstEditorView::keyReleaseEvent(QKeyEvent* event)
{
	event->accept();
}

bool VstEditorView::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == host && event->type() == QEvent::Resize && isVisible())
		place();
	// The view stays above what the window raises under it, as an open sheet
	// does (BottomSheet::eventFilter). A sheet may lie above the view.
	if (event->type() == QEvent::ZOrderChange && watched != this && watched->isWidgetType() && isVisible())
	{
		auto* sibling = static_cast<QWidget*>(watched);
		if (host != nullptr && sibling->parentWidget() == host && qobject_cast<BottomSheet*>(sibling) == nullptr)
		{
			const QObjectList& stack = host->children();
			if (stack.indexOf(sibling) > stack.indexOf(this))
				sibling->stackUnder(this);
		}
	}
	return QWidget::eventFilter(watched, event);
}

bool vstEditorPanelAvailable()
{
	return PhoneLayout::active();
}

bool openVstEditorPanel(QWidget* parent, VstEditorSource* source, std::function<void()> showParameters)
{
	if (!vstEditorPanelAvailable() || parent == nullptr || source == nullptr || parent->window() == nullptr)
		return false;
	// One view per window: two would take the focus from each other for ever.
	for (VstEditorView* open : parent->window()->findChildren<VstEditorView*>())
		open->dismiss();
	auto* view = new VstEditorView(parent->window(), source, std::move(showParameters));
	view->open();
	// Sharp in this window: twice the plug-in's own size where the screen has
	// the pixels for it.
	source->start(parent->window()->devicePixelRatioF() >= 2.0 ? 2.0 : 1.0);
	return true;
}
