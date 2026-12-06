/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "BottomSheet.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QSpinBox>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include "Editor/SkinManager.h"
#include "PhoneLayout.h"
#include "PhoneScroll.h"
#include "PhoneStyle.h"

namespace
{
const SkinTokens& activeTokens()
{
	return SkinManager::instance()->tokens();
}

// The panel: the skin's surface, top corners rounded with its radius.
class SheetPanel : public QWidget
{
public:
	using QWidget::QWidget;

protected:
	void paintEvent(QPaintEvent*) override
	{
		const SkinTokens& tokens = activeTokens();
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const qreal radius = qMax(0, tokens.borderRadius) * 1.5;
		const QRectF area = rect();
		QPainterPath path;
		path.moveTo(area.left(), area.bottom() + 1);
		path.lineTo(area.left(), area.top() + radius);
		if (radius > 0)
			path.arcTo(QRectF(area.left(), area.top(), 2 * radius, 2 * radius), 180, -90);
		path.lineTo(area.right() + 1 - radius, area.top());
		if (radius > 0)
			path.arcTo(QRectF(area.right() + 1 - 2 * radius, area.top(), 2 * radius, 2 * radius), 90, -90);
		path.lineTo(area.right() + 1, area.bottom() + 1);
		path.closeSubpath();
		painter.fillPath(path, QColor(tokens.surface));
		painter.setPen(QPen(QColor(tokens.border), 1));
		painter.drawPath(path);
	}
};

// The small trailing tap target of a row.
class RowButton : public QAbstractButton
{
public:
	using QAbstractButton::QAbstractButton;
	QSize sizeHint() const override
	{
		return QSize(PhoneLayout::TouchTarget, PhoneLayout::TouchTarget);
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (isDown())
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(QColor(activeTokens().cardHover));
			painter.drawEllipse(QRectF(rect()).adjusted(4, 4, -4, -4));
		}
		icon().paint(&painter, rect().adjusted(14, 14, -14, -14));
	}
};

// Section headings of the menu sheet.
class SectionLabel : public QWidget
{
public:
	// A section heading (muted, smaller) or the sheet's title (the body
	// ink, larger): both are painted, because a skin's label rules would
	// override the font given in code.
	SectionLabel(const QString& text, bool title, QWidget* parent)
		: QWidget(parent), text(text), title(title)
	{
		setObjectName(title ? QStringLiteral("BottomSheetTitle") : QStringLiteral("BottomSheetSection"));
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	void setText(const QString& value)
	{
		text = value;
		update();
	}

	void setHint(const QString& value)
	{
		hint = value;
		update();
	}

	QSize sizeHint() const override
	{
		return QSize(0, title ? PhoneLayout::TouchTarget + 8 : fontMetrics().height() + 20);
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		QFont font = this->font();
		font.setPointSizeF(title ? font.pointSizeF() + 1.5 : qMax(8.0, font.pointSizeF() - 1.0));
		font.setWeight(title ? QFont::Bold : QFont::DemiBold);
		painter.setFont(font);
		painter.setPen(QColor(title ? activeTokens().text : activeTokens().mutedText));
		QRect area = rect().adjusted(20, title ? 0 : 8, -20, 0);
		if (!hint.isEmpty())
		{
			// A quiet note at the title's right end (a plug-in still busy).
			QFont hintFont = this->font();
			hintFont.setPointSizeF(qMax(8.0, hintFont.pointSizeF() - 1.5));
			const int hintWidth = QFontMetrics(hintFont).horizontalAdvance(hint);
			painter.save();
			painter.setFont(hintFont);
			painter.setPen(QColor(activeTokens().mutedText));
			painter.drawText(QRect(area.right() - hintWidth, area.top(), hintWidth, area.height()),
				Qt::AlignRight | Qt::AlignVCenter, hint);
			painter.restore();
			area.setRight(area.right() - hintWidth - 12);
		}
		painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
			QFontMetrics(font).elidedText(text, Qt::ElideRight, area.width()));
		if (title)
			painter.fillRect(QRect(0, height() - 1, width(), 1), QColor(activeTokens().border));
	}

private:
	QString text;
	QString hint;
	bool title = false;
};

// Turns the presses that would open a combo box's own list into the sheet,
// and paints the current text elided at its end: QComboBox cuts a text that
// is wider than its field.
class ComboSheetRouter : public QObject
{
public:
	using QObject::QObject;

	static bool paintElided(QComboBox* combo)
	{
		QStylePainter painter(combo);
		// QComboBox's own initStyleOption is protected; these are the fields
		// it fills for a non-editable box.
		QStyleOptionComboBox option;
		option.initFrom(combo);
		option.editable = combo->isEditable();
		option.frame = combo->hasFrame();
		option.currentText = combo->currentText();
		option.currentIcon = combo->itemIcon(combo->currentIndex());
		option.iconSize = combo->iconSize();
		option.subControls = QStyle::SC_All;
		painter.drawComplexControl(QStyle::CC_ComboBox, option);
		const QRect field = combo->style()->subControlRect(QStyle::CC_ComboBox, &option,
			QStyle::SC_ComboBoxEditField, combo);
		const int iconWidth = option.currentIcon.isNull() ? 0 : option.iconSize.width() + 4;
		option.currentText = combo->fontMetrics().elidedText(option.currentText, Qt::ElideRight,
			qMax(0, field.width() - iconWidth));
		painter.drawControl(QStyle::CE_ComboBoxLabel, option);
		return true;
	}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		auto* combo = qobject_cast<QComboBox*>(watched);
		if (combo == nullptr)
			return false;
		if (event->type() == QEvent::Paint)
			return paintElided(combo);
		if (!combo->isEnabled())
			return false;
		bool opens = false;
		if (event->type() == QEvent::MouseButtonPress)
			opens = static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton;
		else if (event->type() == QEvent::KeyPress)
		{
			const int key = static_cast<QKeyEvent*>(event)->key();
			opens = key == Qt::Key_Space || key == Qt::Key_F4 || key == Qt::Key_Select;
		}
		else if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick)
			return static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton;
		if (!opens)
			return false;
		if (BottomSheet* sheet = BottomSheet::forComboBox(combo))
			sheet->open();
		return true;
	}
};

// Opens a sheet of a spin box's values where its line would take a tap.
// It lives as the spin box's child and watches the box and its line edit.
class SpinSheetRouter : public QObject
{
public:
	SpinSheetRouter(QSpinBox* spin, const QList<int>& values)
		: QObject(spin), spin(spin), values(values)
	{
	}

protected:
	bool eventFilter(QObject*, QEvent* event) override
	{
		if (!spin->isEnabled())
			return false;
		bool opens = false;
		if (event->type() == QEvent::MouseButtonPress)
			opens = static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton;
		else if (event->type() == QEvent::KeyPress)
		{
			const int key = static_cast<QKeyEvent*>(event)->key();
			opens = key == Qt::Key_Space || key == Qt::Key_F4 || key == Qt::Key_Select;
		}
		else if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick)
			return static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton;
		else if (event->type() == QEvent::ContextMenu)
			return true;
		if (!opens)
			return false;
		if (spin->window() == nullptr)
			return true;
		auto* sheet = new BottomSheet(spin->window());
		if (!spin->accessibleName().isEmpty())
			sheet->setTitle(spin->accessibleName());
		// The box's own digits: no group separators.
		QLocale digits = spin->locale();
		digits.setNumberOptions(digits.numberOptions() | QLocale::OmitGroupSeparator);
		const QPointer<QSpinBox> target(spin);
		for (const int value : values)
		{
			sheet->addRow(digits.toString(value), [target, value]() {
				if (target != nullptr)
					target->setValue(value);
			}, SheetRow::Trailing::Check, value == spin->value());
		}
		sheet->open();
		return true;
	}

private:
	QSpinBox* spin;
	QList<int> values;
};

const QString sheetChrome = QStringLiteral(
	"#BottomSheet, #BottomSheetPanel, #BottomSheetTitle, #BottomSheetScroll, #BottomSheetList,"
	" #BottomSheetSection, #BottomSheetRow, #BottomSheetRowButton, #BottomSheetProgress, #BottomSheetText, #BottomSheetWidgetRow,"
	" #BottomSheetScroll > #qt_scrollarea_viewport { background: transparent; border: none; }");
}

SheetRow::SheetRow(const QString& text, Trailing trailing, QWidget* parent)
	: QAbstractButton(parent), trailing(trailing)
{
	setObjectName(QStringLiteral("BottomSheetRow"));
	setText(text);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setFocusPolicy(Qt::StrongFocus);
	setCheckable(trailing == Trailing::Check || trailing == Trailing::Switch);
	setAccessibleName(text);
}

void SheetRow::setDetail(const QString& detail)
{
	detailText = detail;
	update();
}

void SheetRow::setDestructive(bool value)
{
	destructive = value;
	update();
}

QAbstractButton* SheetRow::addTrailingButton(const QIcon& icon, const QString& accessibleName)
{
	trailingButton = new RowButton(this);
	trailingButton->setObjectName(QStringLiteral("BottomSheetRowButton"));
	trailingButton->setIcon(icon);
	trailingButton->setAccessibleName(accessibleName);
	trailingButton->setToolTip(accessibleName);
	trailingButton->resize(trailingButton->sizeHint());
	return trailingButton;
}

QSize SheetRow::sizeHint() const
{
	return QSize(fontMetrics().horizontalAdvance(text()) + 96,
		qMax(PhoneLayout::SheetRowHeight, fontMetrics().height() + 24));
}

QSize SheetRow::minimumSizeHint() const
{
	return QSize(0, sizeHint().height());
}

void SheetRow::resizeEvent(QResizeEvent* event)
{
	QAbstractButton::resizeEvent(event);
	if (trailingButton != nullptr)
		trailingButton->move(width() - trailingButton->width() - 8, (height() - trailingButton->height()) / 2);
}

void SheetRow::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	if (isDown() || hasFocus())
		painter.fillRect(rect(), QColor(isDown() ? tokens.cardHover : tokens.surfaceRaised));

	int right = trailingButton != nullptr ? trailingButton->x() - 4 : width() - 20;
	const int midY = height() / 2;
	switch (trailing)
	{
	case Trailing::Check:
		if (isChecked())
		{
			QPen pen(QColor(tokens.accent), 2.2);
			pen.setCapStyle(Qt::RoundCap);
			pen.setJoinStyle(Qt::RoundJoin);
			painter.setPen(pen);
			const QPointF origin(right - 16, midY);
			painter.drawPolyline(QPolygonF({ origin + QPointF(0, 0), origin + QPointF(5, 5), origin + QPointF(15, -6) }));
		}
		right -= 28;
		break;
	case Trailing::Switch:
	{
		const QRectF track(right - 40, midY - 12, 40, 24);
		const qreal radius = PhoneStyle::controlRadius(tokens, track.height());
		const bool on = isChecked();
		painter.setPen(on ? Qt::NoPen : QPen(PhoneStyle::strongBorder(tokens), 1.5));
		painter.setBrush(on ? QColor(tokens.accent) : QColor(Qt::transparent));
		painter.drawRoundedRect(track.adjusted(0.75, 0.75, -0.75, -0.75), radius, radius);
		const qreal knob = track.height() - 8;
		const QRectF knobRect(on ? track.right() - 4 - knob : track.left() + 4, track.top() + 4, knob, knob);
		painter.setPen(Qt::NoPen);
		painter.setBrush(on ? PhoneStyle::onAccent(tokens) : QColor(tokens.mutedText));
		const qreal knobRadius = PhoneStyle::controlRadius(tokens, knob);
		painter.drawRoundedRect(knobRect, knobRadius, knobRadius);
		right -= 52;
		break;
	}
	case Trailing::Submenu:
	{
		QPen pen(QColor(tokens.mutedText), 1.8);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		painter.setPen(pen);
		const QPointF tip(right - 4, midY);
		painter.drawPolyline(QPolygonF({ tip + QPointF(-5, -6), tip, tip + QPointF(-5, 6) }));
		right -= 24;
		break;
	}
	case Trailing::None:
		break;
	}
	if (!detailText.isEmpty())
	{
		QFont detailFont = font();
		detailFont.setPointSizeF(qMax(8.0, detailFont.pointSizeF() - 1.0));
		painter.setFont(detailFont);
		painter.setPen(QColor(tokens.mutedText));
		const int detailWidth = QFontMetrics(detailFont).horizontalAdvance(detailText);
		painter.drawText(QRect(right - detailWidth, 0, detailWidth, height()), Qt::AlignRight | Qt::AlignVCenter,
			detailText);
		right -= detailWidth + 12;
	}

	QColor ink(destructive ? tokens.danger : tokens.text);
	if (!isEnabled())
		ink = QColor(tokens.mutedText);
	painter.setPen(ink);
	painter.setFont(font());
	const QRect textRect(20, 0, qMax(0, right - 20), height());
	painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
		fontMetrics().elidedText(text(), Qt::ElideRight, textRect.width()));
}

SheetProgress::SheetProgress(const QString& text, QWidget* parent)
	: QWidget(parent), label(text)
{
	setObjectName(QStringLiteral("BottomSheetProgress"));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setAccessibleName(text);
}

void SheetProgress::setProgress(double value, const QString& detail)
{
	fraction = value < 0 ? -1.0 : qBound(0.0, value, 1.0);
	detailText = detail;
	setAccessibleName(detail.isEmpty() ? label : label + QLatin1Char(' ') + detail);
	update();
}

QSize SheetProgress::sizeHint() const
{
	return QSize(fontMetrics().horizontalAdvance(label) + 96,
		qMax(PhoneLayout::SheetRowHeight, fontMetrics().height() + 24));
}

QSize SheetProgress::minimumSizeHint() const
{
	return QSize(0, sizeHint().height());
}

void SheetProgress::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = activeTokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	// The text sits a little above the row's middle so the bar under it
	// keeps the row's height.
	constexpr int Inset = 20;
	constexpr qreal Bar = 3.0;
	const int textBottom = height() - 10;
	int right = width() - Inset;
	if (!detailText.isEmpty())
	{
		QFont detailFont = font();
		detailFont.setPointSizeF(qMax(8.0, detailFont.pointSizeF() - 1.0));
		detailFont.setFeature(QFont::Tag("tnum"), 1);
		painter.setFont(detailFont);
		painter.setPen(QColor(tokens.mutedText));
		const int detailWidth = QFontMetrics(detailFont).horizontalAdvance(detailText);
		painter.drawText(QRect(right - detailWidth, 0, detailWidth, textBottom), Qt::AlignRight | Qt::AlignVCenter,
			detailText);
		right -= detailWidth + 12;
	}
	painter.setFont(font());
	painter.setPen(QColor(tokens.text));
	const QRect textRect(Inset, 0, qMax(0, right - Inset), textBottom);
	painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
		fontMetrics().elidedText(label, Qt::ElideRight, textRect.width()));

	const QRectF track(Inset, height() - 10 - Bar / 2, width() - 2 * Inset, Bar);
	painter.setPen(Qt::NoPen);
	painter.setBrush(PhoneStyle::strongBorder(tokens));
	painter.drawRoundedRect(track, Bar / 2, Bar / 2);
	if (fraction > 0)
	{
		painter.setBrush(QColor(tokens.accent));
		painter.drawRoundedRect(QRectF(track.left(), track.top(), qMax(Bar, track.width() * fraction), Bar),
			Bar / 2, Bar / 2);
	}
}

BottomSheet::BottomSheet(QWidget* window)
	: QWidget(window), host(window)
{
	setObjectName(QStringLiteral("BottomSheet"));
	setStyleSheet(sheetChrome);
	setFocusPolicy(Qt::StrongFocus);
	setAttribute(Qt::WA_DeleteOnClose, false);

	panelWidget = new SheetPanel(this);
	panelWidget->setObjectName(QStringLiteral("BottomSheetPanel"));
	// The panel keeps clear of the system bars by its own bottom margin
	// (layoutPanel), so Qt does not add the safe area to it a second time.
	panelWidget->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
	panelLayout = new QVBoxLayout(panelWidget);
	panelLayout->setContentsMargins(0, PanelPadding, 0, PanelPadding);
	panelLayout->setSpacing(0);

	scroll = new QScrollArea(panelWidget);
	scroll->setObjectName(QStringLiteral("BottomSheetScroll"));
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	PhoneScroll::enable(scroll->viewport());
	list = new QWidget(scroll);
	list->setObjectName(QStringLiteral("BottomSheetList"));
	listLayout = new QVBoxLayout(list);
	listLayout->setContentsMargins(0, 0, 0, 0);
	listLayout->setSpacing(0);
	listLayout->addStretch(1);
	scroll->setWidget(list);
	panelLayout->addWidget(scroll);

	if (window != nullptr)
	{
		setGeometry(window->rect());
		window->installEventFilter(this);
		if (QWindow* handle = window->windowHandle())
		{
			connect(handle, &QWindow::safeAreaMarginsChanged, this, [this](QMargins) {
				if (isVisible())
					layoutPanel();
			});
		}
	}
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		update();
		panelWidget->update();
	});
	hide();
}

void BottomSheet::setTitle(const QString& title)
{
	if (titleLabel == nullptr)
	{
		titleLabel = new SectionLabel(title, true, panelWidget);
		panelLayout->insertWidget(0, titleLabel);
	}
	static_cast<SectionLabel*>(titleLabel)->setText(title);
}

void BottomSheet::setTitleHint(const QString& hint)
{
	if (titleLabel != nullptr)
		static_cast<SectionLabel*>(titleLabel)->setHint(hint);
}

void BottomSheet::addSection(const QString& title)
{
	listLayout->insertWidget(listLayout->count() - 1, new SectionLabel(title, false, list));
}

SheetRow* BottomSheet::addRow(const QString& text, std::function<void()> chosen,
	SheetRow::Trailing trailing, bool checked)
{
	auto* row = new SheetRow(text, trailing == SheetRow::Trailing::Switch ? SheetRow::Trailing::None : trailing, list);
	row->setChecked(checked);
	listLayout->insertWidget(listLayout->count() - 1, row);
	connect(row, &QAbstractButton::clicked, this, [this, chosen]() {
		dismiss();
		if (chosen)
			chosen();
	});
	return row;
}

SheetRow* BottomSheet::addSwitch(const QString& text, bool checked, std::function<void(bool)> toggled)
{
	auto* row = new SheetRow(text, SheetRow::Trailing::Switch, list);
	row->setChecked(checked);
	listLayout->insertWidget(listLayout->count() - 1, row);
	connect(row, &QAbstractButton::toggled, this, [toggled](bool on) {
		if (toggled)
			toggled(on);
	});
	return row;
}

SheetRow* BottomSheet::addCheckedAction(const QString& text, std::function<bool()> chosen)
{
	auto* row = new SheetRow(text, SheetRow::Trailing::None, list);
	listLayout->insertWidget(listLayout->count() - 1, row);
	connect(row, &QAbstractButton::clicked, this, [this, chosen]() {
		if (!chosen || chosen())
			dismiss();
	});
	return row;
}

void BottomSheet::refit()
{
	if (!isVisible())
		return;
	layoutPanel();
	// Rows added just now are measured once their sheet has polished them.
	QTimer::singleShot(0, this, [this]() {
		if (isVisible())
			layoutPanel();
	});
}

void BottomSheet::clearRows()
{
	// Everything but the closing stretch.
	while (listLayout->count() > 1)
	{
		QLayoutItem* item = listLayout->takeAt(0);
		if (QWidget* widget = item->widget())
			widget->deleteLater();
		delete item;
	}
}

QLabel* BottomSheet::addText(const QString& text)
{
	auto* label = new QLabel(text, list);
	label->setObjectName(QStringLiteral("BottomSheetText"));
	label->setWordWrap(true);
	label->setContentsMargins(20, 4, 20, 12);
	QPalette palette = label->palette();
	palette.setColor(QPalette::WindowText, QColor(activeTokens().text));
	label->setPalette(palette);
	listLayout->insertWidget(listLayout->count() - 1, label);
	if (isVisible())
		layoutPanel();
	return label;
}

QLabel* BottomSheet::addNote(const QString& text)
{
	// In a row's place: as tall as a row at least, the text on the row's
	// line. Directly under the title's rule it would otherwise hang from the
	// rule with all its room below it.
	QLabel* label = addText(text);
	label->setContentsMargins(20, 8, 20, 8);
	label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	label->setMinimumHeight(PhoneLayout::SheetRowHeight);
	if (isVisible())
		layoutPanel();
	return label;
}

SheetProgress* BottomSheet::addProgress(const QString& text)
{
	auto* row = new SheetProgress(text, list);
	listLayout->insertWidget(listLayout->count() - 1, row);
	if (isVisible())
		layoutPanel();
	return row;
}

void BottomSheet::addWidget(QWidget* widget)
{
	auto* holder = new QWidget(list);
	holder->setObjectName(QStringLiteral("BottomSheetWidgetRow"));
	auto* layout = new QVBoxLayout(holder);
	layout->setContentsMargins(20, 6, 20, 6);
	widget->setParent(holder);
	layout->addWidget(widget);
	listLayout->insertWidget(listLayout->count() - 1, holder);
}

void BottomSheet::exec()
{
	QEventLoop loop;
	connect(this, &BottomSheet::dismissed, &loop, &QEventLoop::quit);
	open();
	loop.exec();
}

void BottomSheet::setContentWidget(QWidget* content)
{
	scroll->hide();
	panelLayout->removeWidget(scroll);
	content->setParent(panelWidget);
	// A picker made for a drop-down caps its own size; in the sheet it takes
	// the panel's width and height.
	content->setMinimumWidth(0);
	content->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
	content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	panelLayout->addWidget(content, 1);
	contentWidget = content;
	// A one-line field the content brings (a picker's search field) is a
	// line of text like every field on the phone (PhoneStyle).
	for (QWidget* field : content->findChildren<QWidget*>())
	{
		const bool line = qobject_cast<QLineEdit*>(field) != nullptr
			&& qobject_cast<QAbstractSpinBox*>(field->parentWidget()) == nullptr
			&& qobject_cast<QComboBox*>(field->parentWidget()) == nullptr;
		if (line || qobject_cast<QAbstractSpinBox*>(field) != nullptr || qobject_cast<QComboBox*>(field) != nullptr)
			PhoneStyle::holdControlHeight(field);
	}
}

BottomSheet* BottomSheet::forComboBox(QComboBox* combo)
{
	if (combo == nullptr || combo->window() == nullptr)
		return nullptr;
	auto* sheet = new BottomSheet(combo->window());
	if (!combo->accessibleName().isEmpty())
		sheet->setTitle(combo->accessibleName());
	const auto* model = qobject_cast<const QStandardItemModel*>(combo->model());
	const QPointer<QComboBox> target(combo);
	for (int index = 0; index < combo->count(); ++index)
	{
		const QString text = combo->itemText(index);
		const QStandardItem* item = model != nullptr ? model->item(index) : nullptr;
		// A heading the desktop list shows in bold (the device list's
		// "Playback devices:") becomes a section of the sheet.
		if (item != nullptr && !item->isSelectable())
		{
			QString heading = text;
			if (heading.endsWith(QLatin1Char(':')))
				heading.chop(1);
			sheet->addSection(heading);
			continue;
		}
		SheetRow* row = sheet->addRow(text, [target, index]() {
			if (target == nullptr)
				return;
			target->setCurrentIndex(index);
			emit target->activated(index);
			emit target->textActivated(target->itemText(index));
		}, SheetRow::Trailing::Check, index == combo->currentIndex());
		if (item != nullptr && !item->isEnabled())
			row->setEnabled(false);
	}
	return sheet;
}

void BottomSheet::routeComboBox(QComboBox* combo)
{
	if (combo == nullptr || combo->isEditable())
		return;
	static ComboSheetRouter* router = new ComboSheetRouter(qApp);
	combo->installEventFilter(router);
}

void BottomSheet::routeSpinBox(QSpinBox* spin, const QList<int>& values)
{
	if (spin == nullptr || values.isEmpty())
		return;
	spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
	auto* router = new SpinSheetRouter(spin, values);
	spin->installEventFilter(router);
	if (QLineEdit* line = spin->findChild<QLineEdit*>())
		line->installEventFilter(router);
}

void BottomSheet::open()
{
	if (host == nullptr)
		return;
	setGeometry(host->rect());
	// The window as it is now goes under the dim, so the sheet is opaque. A
	// translucent sheet made Qt repaint every widget of the window under any
	// change in the sheet: a list scrolling in it repainted the card list
	// beneath on every frame, and the filter picker scrolled at 17 to 30
	// frames a second on a phone. The window does not change while a sheet
	// covers it, apart from readouts the dim would hide anyway.
	backdrop = host->grab();
	setAttribute(Qt::WA_OpaquePaintEvent, !backdrop.isNull());
	layoutPanel();
	show();
	raise();
	// Told of every widget that changes its place in the stack while the
	// sheet is open (eventFilter).
	qApp->installEventFilter(this);
	// The sheet itself takes the focus, not a field in it: on a phone a
	// focused field raises the keyboard over the list. A field takes the
	// focus when it is tapped.
	setFocus(Qt::PopupFocusReason);
}

void BottomSheet::dismiss()
{
	if (closing)
		return;
	closing = true;
	hide();
	emit dismissed();
	deleteLater();
}

void BottomSheet::layoutPanel()
{
	// The panel reaches the window's bottom edge; its content ends above the
	// system bars there (Android's navigation bar), and the room it may take
	// is counted above them.
	const int inset = PhoneLayout::bottomInset(this);
	QMargins panelMargins = panelLayout->contentsMargins();
	panelMargins.setBottom(PanelPadding + inset);
	panelLayout->setContentsMargins(panelMargins);
	const int available = (height() - inset) * 8 / 10 + inset;
	panelLayout->activate();
	int wanted = 0;
	if (contentWidget != nullptr)
		wanted = available;
	else
	{
		listLayout->invalidate();
		listLayout->activate();
		list->adjustSize();
		const QMargins margins = panelLayout->contentsMargins();
		wanted = margins.top() + margins.bottom() + list->sizeHint().height()
			+ (titleLabel != nullptr ? titleLabel->sizeHint().height() : 0);
	}
	const int panelHeight = qMin(available, wanted);
	panelWidget->setGeometry(0, height() - panelHeight, width(), panelHeight);
}

bool BottomSheet::event(QEvent* event)
{
	// Back and Escape belong to the open sheet, before any window shortcut
	// (the graph dock folds on Back) sees them.
	if (event->type() == QEvent::ShortcutOverride)
	{
		const int key = static_cast<QKeyEvent*>(event)->key();
		if (key == Qt::Key_Escape || key == Qt::Key_Back)
		{
			event->accept();
			return true;
		}
	}
	return QWidget::event(event);
}

void BottomSheet::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	if (!backdrop.isNull())
		painter.drawPixmap(0, 0, backdrop);
	painter.fillRect(rect(), QColor(0, 0, 0, activeTokens().dark ? 150 : 110));
}

void BottomSheet::mousePressEvent(QMouseEvent* event)
{
	if (!panelWidget->geometry().contains(event->position().toPoint()))
	{
		dismiss();
		event->accept();
		return;
	}
	QWidget::mousePressEvent(event);
}

void BottomSheet::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Back)
	{
		dismiss();
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

bool BottomSheet::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == host && event->type() == QEvent::Resize && isVisible())
	{
		// The picture no longer fits the window: the window shows through
		// again, as it did before the sheet kept one.
		backdrop = QPixmap();
		setAttribute(Qt::WA_OpaquePaintEvent, false);
		setGeometry(host->rect());
		layoutPanel();
	}
	// An open sheet stays above the window's other widgets. Qt keeps a main
	// window's 1 px dock separators as widgets and raises them every time it
	// lays the docks out (QDockAreaLayout::updateSeparatorWidgets), so a
	// layout pass under the sheet (the analysis reporting its peak) drew the
	// separator's line across it. Another sheet may lie above this one.
	if (event->type() == QEvent::ZOrderChange && watched != this && watched->isWidgetType() && isVisible())
	{
		auto* sibling = static_cast<QWidget*>(watched);
		if (sibling->parentWidget() == host && host != nullptr && qobject_cast<BottomSheet*>(sibling) == nullptr)
		{
			const QObjectList& stack = host->children();
			if (stack.indexOf(sibling) > stack.indexOf(this))
				sibling->stackUnder(this);
		}
	}
	return QWidget::eventFilter(watched, event);
}
