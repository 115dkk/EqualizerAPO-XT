/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ReferenceCardView.h"

#include <array>
#include <utility>

#include <QAbstractButton>
#include <QBoxLayout>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QStackedLayout>
#include <QStyle>

#include "Editor/SkinManager.h"
#include "Editor/widgets/ButtonName.h"
#include "Editor/widgets/StyleRefresh.h"
#include "Editor/widgets/ElidedLabel.h"
#include "Editor/widgets/FlowLayout.h"
#include "Editor/phone/PhoneLayout.h"

#include <QFileInfo>
#include <QLabel>
#include <QVBoxLayout>

namespace
{
QString actionRoleName(ReferenceCardView::ActionRole role)
{
	switch (role)
	{
	case ReferenceCardView::ActionRole::Browse: return QStringLiteral("browse");
	case ReferenceCardView::ActionRole::OpenTarget: return QStringLiteral("openTarget");
	case ReferenceCardView::ActionRole::Import: return QStringLiteral("import");
	case ReferenceCardView::ActionRole::OpenPanel: return QStringLiteral("openPanel");
	case ReferenceCardView::ActionRole::Options: return QStringLiteral("options");
	case ReferenceCardView::ActionRole::EditPath: return QStringLiteral("editPath");
	case ReferenceCardView::ActionRole::Preset: return QStringLiteral("preset");
	case ReferenceCardView::ActionRole::Parameters: return QStringLiteral("parameters");
	}
	return QString();
}
}

ReferenceCardView::ReferenceCardView(QWidget* parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("ReferenceCardView"));
	setAttribute(Qt::WA_StyledBackground, true);

	stack = new QStackedLayout(this);
	stack->setContentsMargins(0, 0, 0, 0);
	// The pages differ in height (a one-line editor vs a multi-line card);
	// sizing to the current page keeps edit mode from stretching the card.
	stack->setSizeConstraint(QLayout::SetNoConstraint);

	content = new QWidget(this);
	content->setObjectName(QStringLiteral("RefCardContent"));
	content->setAttribute(Qt::WA_StyledBackground, true);
	stack->addWidget(content);

	pathEdit = new QLineEdit(this);
	pathEdit->setObjectName(QStringLiteral("RefPathEdit"));
	pathEdit->installEventFilter(this);
	connect(pathEdit, SIGNAL(editingFinished()), this, SLOT(editCommitted()));
	stack->addWidget(pathEdit);

	stack->setCurrentWidget(content);
}

void ReferenceCardView::addActionButton(ActionRole role, QAbstractButton* button)
{
	if (button == nullptr)
		return;
	actionRegistry.insert(static_cast<int>(role), button);
	button->setProperty("refActionRole", actionRoleName(role));
	placeActionButton(role, button);
	updateSharedProperties();
}

QAbstractButton* ReferenceCardView::actionButton(ActionRole role) const
{
	return actionRegistry.value(static_cast<int>(role), nullptr);
}

void ReferenceCardView::placeBusStrip(QWidget* strip)
{
	// Neutral default: the strip joins the end of the content flow. Every
	// shipped skin overrides this with a seat inside its own geometry.
	strip->setParent(content);
	if (QBoxLayout* box = qobject_cast<QBoxLayout*>(content->layout()))
		box->addWidget(strip, 0, Qt::AlignVCenter);
}

void ReferenceCardView::setPhoneWidth(bool phoneWidth)
{
	if (!phoneWidth || phonePage != nullptr)
		return;
	phonePage = new QWidget(this);
	// The content page's name, so every skin's rules for its actions
	// (#RefCardContent QPushButton ...) dress them here too.
	phonePage->setObjectName(QStringLiteral("RefCardContent"));
	phonePage->setAttribute(Qt::WA_StyledBackground, true);
	auto* column = new QVBoxLayout(phonePage);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(8);

	phoneName = new ElidedLabel(phonePage);
	phoneName->setObjectName(QStringLiteral("RefPhoneName"));
	phoneName->setElideMode(Qt::ElideMiddle);
	phoneName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	QFont nameFont = phoneName->font();
	nameFont.setWeight(QFont::DemiBold);
	phoneName->setFont(nameFont);
	column->addWidget(phoneName);
	installNameActivation(phoneName);

	auto* actionsHost = new QWidget(phonePage);
	actionsHost->setObjectName(QStringLiteral("RefPhoneActions"));
	actionsHost->setStyleSheet(QStringLiteral("#RefPhoneActions { background: transparent; }"));
	auto* actions = new FlowLayout(actionsHost, 0, 8, 8);
	// Every item of the line is one touch target tall, so a line of them
	// stands level: the badge keeps its own height, centred in a slot of
	// that height, and each action is exactly that tall.
	auto* badgeSlot = new QWidget(actionsHost);
	badgeSlot->setObjectName(QStringLiteral("RefPhoneBadgeSlot"));
	badgeSlot->setStyleSheet(QStringLiteral("#RefPhoneBadgeSlot { background: transparent; }"));
	badgeSlot->setFixedHeight(PhoneLayout::FieldHeight);
	auto* badgeLayout = new QVBoxLayout(badgeSlot);
	badgeLayout->setContentsMargins(0, 0, 0, 0);
	phoneBadge = new QLabel(badgeSlot);
	phoneBadge->setObjectName(QStringLiteral("RefPhoneBadge"));
	phoneBadge->setAlignment(Qt::AlignCenter);
	badgeLayout->addWidget(phoneBadge, 0, Qt::AlignVCenter);
	actions->addWidget(badgeSlot);
	// Display order, as the hosts registered them.
	const ActionRole order[] = { ActionRole::Parameters, ActionRole::Browse, ActionRole::OpenTarget, ActionRole::Import,
		ActionRole::EditPath, ActionRole::Preset, ActionRole::OpenPanel, ActionRole::Options };
	for (const ActionRole role : order)
	{
		QAbstractButton* button = actionButton(role);
		if (button == nullptr)
			continue;
		button->setParent(actionsHost);
		// A label is never cut on a phone: the line wraps instead.
		button->setMinimumWidth(0);
		button->setMaximumWidth(QWIDGETSIZE_MAX);
		button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		dressPhoneAction(button);
		actions->addWidget(button);
	}
	column->addWidget(actionsHost);
	// A flow's height depends on its width, which the stacked page above it
	// does not ask; the host holds the height its lines need, so the card
	// grows to contain a wrapped line.
	actionsHost->installEventFilter(this);
	phoneActions = actionsHost;

	phoneDetail = new QLabel(phonePage);
	phoneDetail->setObjectName(QStringLiteral("RefPhoneDetail"));
	phoneDetail->setWordWrap(true);
	column->addWidget(phoneDetail);

	// The VST bus instrument gets a line of its own under the actions.
	if (QWidget* strip = findChild<QWidget*>(QStringLiteral("VSTBusStrip")))
	{
		strip->setParent(phonePage);
		column->addWidget(strip);
		strip->show();
	}
	stack->addWidget(phonePage);
	// A stacked layout takes its least size from every page, shown or not;
	// the skin's card page stays built (its widgets carry the state) but
	// must not hold the phone page to its desktop width.
	content->setMinimumSize(0, 0);
	content->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	if (stack->currentWidget() != pathEdit)
		stack->setCurrentWidget(phonePage);
	updatePhonePage();
}

void ReferenceCardView::dressPhoneAction(QAbstractButton* button)
{
	// The button's own sheet outranks the skin's sizes. A skin may set that
	// sheet again on every state (flat's Locate pill), so the rule is put
	// back after each one; a sheet of bare declarations becomes a rule first
	// so the two can stand together.
	static const QString marker = QStringLiteral("/* phone action */");
	QString sheet = button->styleSheet();
	if (sheet.contains(marker))
		return;
	if (!sheet.isEmpty() && !sheet.contains(QLatin1Char('{')))
		sheet = QStringLiteral("* { %1 } ").arg(sheet);
	button->setStyleSheet(sheet + marker + QStringLiteral(" %1 { min-height: %2px; max-height: %2px; min-width: %2px; }")
		.arg(QString::fromLatin1(button->metaObject()->className())).arg(PhoneLayout::FieldHeight));
	button->setFixedHeight(PhoneLayout::FieldHeight);
}

void ReferenceCardView::updatePhonePage()
{
	if (phonePage == nullptr)
		return;
	for (QAbstractButton* button : std::as_const(actionRegistry))
		dressPhoneAction(button);
	QString name = currentState.name;
	if (name.isEmpty())
		name = QFileInfo(currentState.editText).fileName();
	if (name.isEmpty())
		name = currentState.editText;
	phoneName->setFullText(name);
	phoneName->setToolTip(currentState.fullPath.isEmpty() ? currentState.editText : currentState.fullPath);
	phoneName->setCursor(currentState.nameClickable && !currentState.missing && !currentState.checking
		? Qt::PointingHandCursor : Qt::ArrowCursor);

	const SkinTokens& tokens = SkinManager::instance()->tokens();
	phoneBadge->parentWidget()->setVisible(currentState.missing);
	phoneBadge->setText(tr("Missing"));
	phoneBadge->setStyleSheet(QStringLiteral(
		"#RefPhoneBadge { color: %1; background: transparent; border: 1px solid %1; border-radius: %2px;"
		" padding: 4px 8px; font-weight: 600; }").arg(tokens.danger).arg(qMin(tokens.borderRadius, 6)));

	// The measured facts of a healthy file, or its warning; a missing file's
	// status would only repeat the badge.
	QString detail = currentState.readout.join(QStringLiteral(" · "));
	if (!currentState.missing && !currentState.statusText.isEmpty())
		detail = detail.isEmpty() ? currentState.statusText : detail + QLatin1Char('\n') + currentState.statusText;
	phoneDetail->setText(detail);
	phoneDetail->setVisible(!detail.isEmpty());
	phoneDetail->setStyleSheet(QStringLiteral("#RefPhoneDetail { color: %1; background: transparent; }")
		.arg(currentState.statusSeverity == ReferenceCardState::Severity::Critical && !currentState.missing
			? tokens.danger : tokens.mutedText));

	// No plug-in window and no subwoofer editor window fit a phone, and the
	// options menu only switches the panel's embedding.
	for (const ActionRole role : { ActionRole::OpenPanel, ActionRole::Options })
	{
		if (QAbstractButton* button = actionButton(role))
			button->hide();
	}
}

QWidget* ReferenceCardView::restingPage() const
{
	return phonePage != nullptr ? phonePage : content;
}

void ReferenceCardView::setInlineRow(bool inlineRow)
{
	// Neutral default: the view keeps its card arrangement in a row.
	Q_UNUSED(inlineRow);
}

bool ReferenceCardView::locateMode() const
{
	return referenceCardNeedsLocate(currentState);
}

void ReferenceCardView::setState(const ReferenceCardState& state)
{
	currentState = state;
	updateSharedProperties();
	applyState(currentState);
	repolish(this);

	// A skin decides in applyState whether an action shows a word (LOCATE,
	// BROWSE) or an icon alone, and that can change with the state. The hosts
	// set the translated tooltips before they hand the state over, so both
	// are final here: an action without a word takes its tooltip as its name
	// for a screen reader.
	for (QAbstractButton* button : std::as_const(actionRegistry))
		nameButtonByToolTip(button);

	if (nameActivationWidget != nullptr)
		nameActivationWidget->setCursor(state.nameClickable && !state.missing && !state.checking
			? Qt::PointingHandCursor : Qt::ArrowCursor);

	if (!pathEdit->hasFocus())
		pathEdit->setText(state.editText);
	updatePhonePage();
}

void ReferenceCardView::updateSharedProperties()
{
	const QString severity = referenceCardSeverityName(currentState.statusSeverity);
	const bool locate = locateMode();
	const std::array<QWidget*, 2> surfaces = { this, content };
	for (QWidget* surface : surfaces)
	{
		surface->setProperty("refKind", referenceCardKindName(currentState.kind));
		surface->setProperty("refMissing", currentState.missing);
		surface->setProperty("refChecking", currentState.checking);
		surface->setProperty("refAbsolute", currentState.absolutePath);
		surface->setProperty("refSeverity", severity);
	}

	if (QAbstractButton* browse = actionButton(ActionRole::Browse))
	{
		browse->setProperty("refLocate", locate);
		browse->setProperty("locate", locate);
		repolish(browse);
	}
}

const ReferenceCardState& ReferenceCardView::state() const
{
	return currentState;
}

QWidget* ReferenceCardView::contentWidget() const
{
	return content;
}

void ReferenceCardView::installNameActivation(QWidget* widget)
{
	nameActivationWidget = widget;
	widget->installEventFilter(this);
}

void ReferenceCardView::enterEditMode()
{
	if (stack->currentWidget() == pathEdit)
		return;
	pathEdit->setText(currentState.editText);
	stack->setCurrentWidget(pathEdit);
	pathEdit->setFocus();
	pathEdit->selectAll();
}

void ReferenceCardView::leaveEditMode()
{
	stack->setCurrentWidget(restingPage());
}

void ReferenceCardView::editCommitted()
{
	// editingFinished fires again when leaveEditMode moves focus; the guard
	// keeps it to one pathCommitted per edit.
	if (committing || stack->currentWidget() != pathEdit)
		return;
	committing = true;
	// Opening the path seeds the field with setText, not a user edit.
	// Leave edit mode normally, but do not reload or rewrite that reference.
	const bool edited = pathEdit->isModified();
	pathEdit->setModified(false);
	const QString text = pathEdit->text();
	leaveEditMode();
	if (edited)
		emit pathCommitted(text);
	committing = false;
}

bool ReferenceCardView::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == phoneActions && phoneActions->layout() != nullptr
		&& (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest))
	{
		const int needed = phoneActions->layout()->heightForWidth(phoneActions->width());
		if (needed > 0 && phoneActions->minimumHeight() != needed)
			phoneActions->setMinimumHeight(needed);
	}
	if (watched == pathEdit && event->type() == QEvent::KeyPress)
	{
		QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
		if (keyEvent->key() == Qt::Key_Escape)
		{
			// Abandon the edit: restore the last committed text so the
			// focus-out editingFinished cannot commit the abandoned draft.
			pathEdit->setText(currentState.editText);
			leaveEditMode();
			return true;
		}
	}
	if (watched == nameActivationWidget && event->type() == QEvent::MouseButtonRelease)
	{
		QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
		if (mouseEvent->button() == Qt::LeftButton
			&& currentState.nameClickable && !currentState.missing && !currentState.checking
			&& nameActivationWidget->rect().contains(mouseEvent->pos()))
		{
			emit nameActivated();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}
