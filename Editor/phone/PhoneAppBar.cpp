/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneAppBar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>

#include "Editor/SkinManager.h"
#include "PhoneLayout.h"
#include "PhoneStyle.h"

namespace
{
const SkinTokens& activeTokens()
{
	return SkinManager::instance()->tokens();
}

void paintPressed(QPainter& painter, const QRectF& area, bool down)
{
	if (!down)
		return;
	const SkinTokens& tokens = activeTokens();
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(tokens.cardHover));
	const qreal radius = PhoneStyle::controlRadius(tokens, area.height());
	painter.drawRoundedRect(area, radius, radius);
}

// The banner's action: accent text in a 48 px tall target.
class BannerButton : public QAbstractButton
{
public:
	using QAbstractButton::QAbstractButton;
	QSize sizeHint() const override
	{
		QFont bold = font();
		bold.setWeight(QFont::DemiBold);
		return QSize(QFontMetrics(bold).horizontalAdvance(text()) + 32, PhoneLayout::TouchTarget);
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		const SkinTokens& tokens = activeTokens();
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const QRectF cap = QRectF(rect()).adjusted(2, 6, -2, -6);
		const qreal radius = PhoneStyle::controlRadius(tokens, cap.height());
		painter.setPen(QPen(QColor(tokens.accent), 1.2));
		painter.setBrush(isDown() ? QColor(tokens.cardHover) : QColor(Qt::transparent));
		painter.drawRoundedRect(cap.adjusted(0.6, 0.6, -0.6, -0.6), radius, radius);
		QFont bold = font();
		bold.setWeight(QFont::DemiBold);
		painter.setFont(bold);
		painter.setPen(QColor(tokens.accent));
		painter.drawText(rect(), Qt::AlignCenter, text());
	}
};
}

PhoneIconButton::PhoneIconButton(QWidget* parent)
	: QAbstractButton(parent)
{
	setFocusPolicy(Qt::TabFocus);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize PhoneIconButton::sizeHint() const
{
	return QSize(PhoneLayout::TouchTarget, PhoneLayout::TouchTarget);
}

void PhoneIconButton::follow(QAction* action)
{
	if (action == nullptr)
		return;
	auto sync = [this, action]() {
		setEnabled(action->isEnabled());
		setToolTip(action->text());
		setAccessibleName(action->text());
	};
	sync();
	connect(action, &QAction::changed, this, sync);
	connect(this, &QAbstractButton::clicked, action, &QAction::trigger);
}

void PhoneIconButton::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	paintPressed(painter, QRectF(rect()).adjusted(4, 4, -4, -4), isDown());
	const int glyph = 20;
	const QRect target((width() - glyph) / 2, (height() - glyph) / 2, glyph, glyph);
	icon().paint(&painter, target, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
}

PhoneTitleButton::PhoneTitleButton(QWidget* parent)
	: QAbstractButton(parent)
{
	setObjectName(QStringLiteral("PhoneDocumentButton"));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setEnabled(false);
}

void PhoneTitleButton::setMenuAvailable(bool available)
{
	menuAvailable = available;
	setEnabled(available);
	setFocusPolicy(available ? Qt::TabFocus : Qt::NoFocus);
	update();
}

QSize PhoneTitleButton::sizeHint() const
{
	return QSize(fontMetrics().horizontalAdvance(text()) + 40, PhoneLayout::TouchTarget);
}

QSize PhoneTitleButton::minimumSizeHint() const
{
	return QSize(PhoneLayout::TouchTarget, PhoneLayout::TouchTarget);
}

void PhoneTitleButton::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	paintPressed(painter, QRectF(rect()).adjusted(0, 4, 0, -4), isDown());
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	bold.setPointSizeF(bold.pointSizeF() + 1.0);
	painter.setFont(bold);
	const int chevron = menuAvailable ? 18 : 0;
	const int textWidth = qMax(0, width() - 12 - chevron - 4);
	const QString shown = QFontMetrics(bold).elidedText(text(), Qt::ElideMiddle, textWidth);
	painter.setPen(QColor(tokens.text));
	const QRect textRect(12, 0, textWidth, height());
	painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, shown);
	if (menuAvailable)
	{
		const int x = 12 + QFontMetrics(bold).horizontalAdvance(shown) + 6;
		QPen pen(QColor(tokens.mutedText), 1.8);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		painter.setPen(pen);
		const QPointF centre(x + 6, height() / 2.0 + 1);
		painter.drawPolyline(QPolygonF({ centre + QPointF(-5, -3), centre + QPointF(0, 2), centre + QPointF(5, -3) }));
	}
}

ProcessingToggle::ProcessingToggle(ProcessingControl* control, QWidget* parent)
	: QAbstractButton(parent), control(control)
{
	setObjectName(QStringLiteral("PhoneProcessingToggle"));
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setFocusPolicy(Qt::TabFocus);
	if (control != nullptr)
		connect(control, &ProcessingControl::changed, this, &ProcessingToggle::sync);
	connect(this, &QAbstractButton::clicked, this, [this]() {
		if (this->control == nullptr)
			return;
		switch (this->control->state())
		{
		case ProcessingControl::State::On:
		case ProcessingControl::State::Starting:
			this->control->stop();
			break;
		default:
			this->control->start();
			break;
		}
	});
	sync();
}

QString ProcessingToggle::label() const
{
	if (control == nullptr)
		return tr("Off");
	switch (control->state())
	{
	case ProcessingControl::State::On:
		return tr("On");
	case ProcessingControl::State::Starting:
		return tr("Starting…");
	default:
		return tr("Off");
	}
}

void ProcessingToggle::sync()
{
	setText(label());
	setAccessibleName(tr("Audio processing: %1").arg(label()));
	updateGeometry();
	update();
}

QSize ProcessingToggle::sizeHint() const
{
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	const QFontMetrics metrics(bold);
	// As wide as its word: the document name beside it keeps the rest.
	return QSize(qMax(PhoneLayout::TouchTarget + 16, metrics.horizontalAdvance(text()) + 32),
		PhoneLayout::TouchTarget);
}

void ProcessingToggle::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF pill = QRectF(rect()).adjusted(2, 8, -2, -8);
	const qreal radius = PhoneStyle::controlRadius(tokens, pill.height());
	const ProcessingControl::State state = control != nullptr ? control->state() : ProcessingControl::State::Off;
	const bool on = state == ProcessingControl::State::On;
	const bool starting = state == ProcessingControl::State::Starting;
	QColor ink;
	if (on)
	{
		painter.setPen(Qt::NoPen);
		painter.setBrush(isDown() ? QColor(tokens.accent).darker(115) : QColor(tokens.accent));
		ink = PhoneStyle::onAccent(tokens);
	}
	else
	{
		painter.setPen(QPen(starting ? QColor(tokens.accent) : PhoneStyle::strongBorder(tokens), 1.5));
		painter.setBrush(isDown() ? QColor(tokens.cardHover) : QColor(Qt::transparent));
		ink = starting ? QColor(tokens.accent) : QColor(tokens.text);
	}
	painter.drawRoundedRect(pill.adjusted(0.75, 0.75, -0.75, -0.75), radius, radius);
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	painter.setFont(bold);
	painter.setPen(ink);
	painter.drawText(pill, Qt::AlignCenter, text());
}

PhoneAppBar::PhoneAppBar(ProcessingControl* control, QAction* undo, QAction* redo, QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("PhoneAppBar"));
	setFixedHeight(PhoneLayout::AppBarHeight);
	setStyleSheet(QStringLiteral("#PhoneAppBar { background: transparent; }"));
	auto* layout = new QHBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(0);

	title = new PhoneTitleButton(this);
	connect(title, &QAbstractButton::clicked, this, &PhoneAppBar::documentsRequested);
	layout->addWidget(title, 1);

	undoButton = new PhoneIconButton(this);
	undoButton->setObjectName(QStringLiteral("PhoneUndoButton"));
	undoButton->follow(undo);
	layout->addWidget(undoButton);
	redoButton = new PhoneIconButton(this);
	redoButton->setObjectName(QStringLiteral("PhoneRedoButton"));
	redoButton->follow(redo);
	layout->addWidget(redoButton);
	layout->addSpacing(4);

	processing = new ProcessingToggle(control, this);
	layout->addWidget(processing);

	overflowButton = new PhoneIconButton(this);
	overflowButton->setObjectName(QStringLiteral("PhoneOverflowButton"));
	overflowButton->setToolTip(tr("Menu"));
	overflowButton->setAccessibleName(tr("Menu"));
	connect(overflowButton, &QAbstractButton::clicked, this, &PhoneAppBar::menuRequested);
	layout->addWidget(overflowButton);

	dressIcons();
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		dressIcons();
		update();
	});
}

void PhoneAppBar::dressIcons()
{
	const QColor ink(activeTokens().text);
	undoButton->setIcon(PhoneStyle::icon(QStringLiteral(":/icons/modern/undo.svg"), ink));
	redoButton->setIcon(PhoneStyle::icon(QStringLiteral(":/icons/modern/redo.svg"), ink));
	overflowButton->setIcon(PhoneStyle::overflowIcon(ink));
}

void PhoneAppBar::setDocumentTitle(const QString& text, bool several)
{
	title->setText(text);
	title->setToolTip(text);
	title->setAccessibleName(several ? tr("Open documents: %1").arg(text) : text);
	title->setMenuAvailable(several);
	title->update();
}

bool PhoneAppBar::editInMenu() const
{
	return width() > 0 && width() < 400;
}

void PhoneAppBar::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	const bool inBar = !editInMenu();
	undoButton->setVisible(inBar);
	redoButton->setVisible(inBar);
}

void PhoneAppBar::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.fillRect(rect(), QColor(tokens.surface));
	painter.fillRect(QRect(0, height() - 1, width(), 1), QColor(tokens.border));
}

ProcessingBanner::ProcessingBanner(ProcessingControl* control, QWidget* parent)
	: QWidget(parent), control(control)
{
	setObjectName(QStringLiteral("PhoneProcessingBanner"));
	setStyleSheet(QStringLiteral("#PhoneProcessingBanner { background: transparent; }"));
	QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
	button = new BannerButton(this);
	button->setObjectName(QStringLiteral("PhoneProcessingBannerButton"));
	connect(button, &QAbstractButton::clicked, this, &ProcessingBanner::act);
	if (control != nullptr)
		connect(control, &ProcessingControl::changed, this, &ProcessingBanner::sync);
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) { update(); });
	sync();
}

QSize ProcessingBanner::sizeHint() const
{
	return QSize(0, heightForWidth(width() > 0 ? width() : 412));
}

bool ProcessingBanner::hasHeightForWidth() const
{
	return true;
}

int ProcessingBanner::heightForWidth(int width) const
{
	// The fixed sentences wrap rather than lose words; a failure's first
	// line is elided (it can be any length).
	const int textWidth = qMax(1, width - 16 - button->sizeHint().width() - 20);
	const bool failed = control != nullptr && control->state() == ProcessingControl::State::Failed;
	const int textHeight = failed ? fontMetrics().height()
		: fontMetrics().boundingRect(QRect(0, 0, textWidth, 10000), Qt::TextWordWrap, sentence).height();
	return qMax(PhoneLayout::TouchTarget + 8, textHeight + 20);
}

void ProcessingBanner::sync()
{
	const ProcessingControl::State state = control != nullptr ? control->state() : ProcessingControl::State::Off;
	QString action;
	switch (state)
	{
	case ProcessingControl::State::ShizukuMissing:
		sentence = tr("Shizuku is required to capture audio.");
		action = tr("Set up");
		break;
	case ProcessingControl::State::ShizukuNotRunning:
		sentence = tr("Shizuku is not running.");
		action = tr("Open Shizuku");
		break;
	case ProcessingControl::State::ShizukuPermissionNeeded:
		sentence = tr("Shizuku permission needed.");
		action = tr("Allow");
		break;
	case ProcessingControl::State::Failed:
		sentence = control->detail().section(QLatin1Char('\n'), 0, 0).trimmed();
		action = tr("Retry");
		break;
	default:
		sentence.clear();
		break;
	}
	button->setText(action);
	button->resize(button->sizeHint());
	setVisible(!action.isEmpty());
	updateGeometry();
	placeButton();
	update();
}

void ProcessingBanner::act()
{
	if (control == nullptr)
		return;
	switch (control->state())
	{
	case ProcessingControl::State::ShizukuMissing:
		emit setUpShizukuRequested();
		break;
	case ProcessingControl::State::ShizukuNotRunning:
		emit openShizukuRequested();
		break;
	case ProcessingControl::State::ShizukuPermissionNeeded:
		control->requestPermission();
		break;
	case ProcessingControl::State::Failed:
		control->start();
		break;
	default:
		break;
	}
}

void ProcessingBanner::placeButton()
{
	button->move(width() - button->width() - 8, (height() - button->height()) / 2);
}

void ProcessingBanner::resizeEvent(QResizeEvent*)
{
	placeButton();
}

void ProcessingBanner::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.fillRect(rect(), QColor(tokens.surfaceRaised));
	const bool failed = control != nullptr && control->state() == ProcessingControl::State::Failed;
	// A thin rule in the state's colour at the leading edge: warning while
	// the user has a step to take, danger when starting failed.
	painter.fillRect(QRect(0, 0, 3, height()), QColor(failed ? tokens.danger : tokens.warning));
	painter.fillRect(QRect(0, height() - 1, width(), 1), QColor(tokens.border));
	painter.setPen(QColor(tokens.text));
	painter.setFont(font());
	const QRect textRect(16, 0, qMax(0, button->x() - 16 - 12), height());
	if (failed)
		painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
			fontMetrics().elidedText(sentence, Qt::ElideRight, textRect.width()));
	else
		painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, sentence);
}
