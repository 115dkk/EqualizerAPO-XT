/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneTouchCheck.h"

#include <cstdio>

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QSettings>
#include <QStyleFactory>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVBoxLayout>

#include "Editor/CustomStyle.h"
#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/SkinManager.h"
#include "Editor/helpers/EditorSettingsStore.h"
#include "Editor/phone/BottomSheet.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhonePicker.h"
#include "Editor/phone/PhoneScroll.h"
#include "Editor/helpers/PointSizeDpi.h"
#include "Editor/skins/ISkin.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/widgets/AddCardRow.h"
#include "Editor/widgets/AudioKnob.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/widgets/FilterCommandCatalog.h"
#include "Editor/widgets/FilterPickerModel.h"
#include "Editor/widgets/FilterPickerView.h"
#include "Editor/widgets/SegmentedControl.h"
#include "services/settings/EditorSettings.h"

namespace PhoneTouchCheck
{
namespace
{
constexpr int Width = 384;
constexpr int Height = 760;
// One move of the finger per frame.
constexpr int StepMs = 16;

bool touchGesture = false;
int failures = 0;
QPointingDevice* touchscreen = nullptr;

void report(const QString& scenario, bool ok, const QString& detail)
{
	if (ok)
		std::printf("PHONE_TOUCH ok %s (%s)\n", qPrintable(scenario), qPrintable(detail));
	else
	{
		std::printf("PHONE_TOUCH FAIL %s: %s\n", qPrintable(scenario), qPrintable(detail));
		++failures;
	}
	std::fflush(stdout);
}

// The finger, in window's coordinates. Nothing accepts the touches, so Qt
// sends the widgets the mouse events it makes from them.
void press(QWidget* window, QPoint at)
{
	QTest::touchEvent(window, touchscreen).press(0, at, window);
}

void move(QWidget* window, QPoint at)
{
	QTest::touchEvent(window, touchscreen).move(0, at, window);
}

void lift(QWidget* window, QPoint at)
{
	QTest::touchEvent(window, touchscreen).release(0, at, window);
}

// Presses at from, rests for restMs (one frame when 0), moves to to in steps,
// one per frame, and lifts there: a frame later, or while still moving when
// flick is set, as a finger that flings does.
void drag(QWidget* window, QPoint from, QPoint to, int steps, int restMs = 0, bool flick = false)
{
	press(window, from);
	QTest::qWait(restMs > 0 ? restMs : StepMs);
	for (int step = 1; step <= steps; ++step)
	{
		move(window, from + (to - from) * step / steps);
		if (step < steps || !flick)
			QTest::qWait(StepMs);
	}
	lift(window, to);
	QTest::qWait(StepMs);
}

// Like drag, but the finger's first move goes more sideways than up, just
// past the distance a drag needs to start (PhoneScroll::DragStartMeters),
// before it heads for to. A thumb often starts a scroll so.
void sidewaysStartDrag(QWidget* window, QWidget* viewport, QPoint from, QPoint to, int steps)
{
	const int start = qRound(QScroller::scroller(viewport)->pixelPerMeter().y() * PhoneScroll::DragStartMeters);
	const QPoint wobble(start * 7 / 10 + 1, -(start / 2 + 1));
	press(window, from);
	QTest::qWait(StepMs);
	move(window, from + wobble);
	QTest::qWait(StepMs);
	const QPoint begin = from + wobble;
	for (int step = 1; step <= steps; ++step)
	{
		move(window, begin + (to - begin) * step / steps);
		QTest::qWait(StepMs);
	}
	lift(window, to);
	QTest::qWait(StepMs);
}

void tap(QWidget* window, QPoint at)
{
	press(window, at);
	QTest::qWait(40);
	lift(window, at);
	QTest::qWait(StepMs);
}

void attach(QWidget* viewport)
{
	if (touchGesture)
		QScroller::grabGesture(viewport, QScroller::TouchGesture);
	else
		PhoneScroll::enable(viewport);
}

// Finger travel in pixels, by the scroller's own measure of the screen.
int pixels(QWidget* viewport, double millimetres)
{
	return qRound(QScroller::scroller(viewport)->pixelPerMeter().y() * millimetres / 1000.0);
}

// Waits for a fling to end, then stops whatever is left.
void settle(QWidget* viewport)
{
	QScroller* scroller = QScroller::scroller(viewport);
	for (int i = 0; i < 300 && scroller->state() != QScroller::Inactive; ++i)
		QTest::qWait(10);
	scroller->stop();
	QTest::qWait(30);
}

QPoint centreIn(QWidget* window, QWidget* widget)
{
	return widget->mapTo(window, widget->rect().center());
}

// Of widgets wholly inside viewport, the one whose centre is nearest y (in
// window's coordinates).
template<class W>
W* nearest(QWidget* window, QWidget* viewport, const QList<W*>& widgets, int y)
{
	const QRect visible(viewport->mapTo(window, QPoint(0, 0)), viewport->size());
	W* best = nullptr;
	int bestDistance = 0;
	for (W* widget : widgets)
	{
		const QRect area(widget->mapTo(window, QPoint(0, 0)), widget->size());
		if (!widget->isVisible() || !visible.contains(area))
			continue;
		const int distance = qAbs(area.center().y() - y);
		if (best == nullptr || distance < bestDistance)
		{
			best = widget;
			bestDistance = distance;
		}
	}
	return best;
}

// A cell that acts on a press and on a double-click, as a routing board's
// cell does: a press toggles the connection, a double-click opens its editor.
class PressCell final : public QWidget
{
public:
	using QWidget::QWidget;

	int presses = 0;
	int doubleClicks = 0;

protected:
	void mousePressEvent(QMouseEvent*) override
	{
		++presses;
	}

	void mouseDoubleClickEvent(QMouseEvent*) override
	{
		++doubleClicks;
	}
};

// The card column: rows with a power button, a knob and a cell, like the
// cards.
struct Column
{
	QWidget window;
	QScrollArea* area = nullptr;
	QList<QPushButton*> powers;
	QList<AudioKnob*> knobs;
	QList<PressCell*> cells;
	int clicks = 0;
	int resets = 0;

	Column()
	{
		window.resize(Width, Height);
		auto* layout = new QVBoxLayout(&window);
		layout->setContentsMargins(0, 0, 0, 0);
		area = new QScrollArea(&window);
		area->setWidgetResizable(true);
		area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		auto* content = new QWidget;
		auto* rows = new QVBoxLayout(content);
		for (int i = 0; i < 30; ++i)
		{
			auto* row = new QWidget(content);
			auto* line = new QHBoxLayout(row);
			auto* power = new QPushButton(QStringLiteral("On"), row);
			power->setCheckable(true);
			power->setFixedSize(48, 48);
			QObject::connect(power, &QPushButton::clicked, power, [this]() { ++clicks; });
			auto* knob = new AudioKnob(row);
			knob->setFixedSize(56, 56);
			knob->setValue(50);
			QObject::connect(knob, &AudioKnob::resetRequested, knob, [this]() { ++resets; });
			auto* cell = new PressCell(row);
			cell->setFixedSize(48, 48);
			line->addWidget(power);
			line->addWidget(knob);
			line->addWidget(cell);
			line->addWidget(new QLabel(QStringLiteral("Filter %1").arg(i + 1), row), 1);
			rows->addWidget(row);
			powers.append(power);
			knobs.append(knob);
			cells.append(cell);
		}
		area->setWidget(content);
		layout->addWidget(area);
		attach(area->viewport());
		window.show();
		if (!QTest::qWaitForWindowExposed(&window))
			report(QStringLiteral("column_window"), false, QStringLiteral("the window was not exposed"));
	}
	Column(const Column&) = delete;
	Column& operator=(const Column&) = delete;

	QWidget* viewport() const
	{
		return area->viewport();
	}

	int offset() const
	{
		return area->verticalScrollBar()->value();
	}

	// Still, half way down, nothing counted.
	void reset()
	{
		settle(viewport());
		area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum() / 2);
		QTest::qWait(30);
		clicks = 0;
		resets = 0;
	}
};

QString yesNo(bool value)
{
	return value ? QStringLiteral("yes") : QStringLiteral("no");
}

void checkButtons()
{
	Column column;
	QWidget* window = &column.window;
	QWidget* viewport = column.viewport();
	const int lower = Height * 3 / 4;

	{
		// A finger that lands on a power button and moves at once scrolls; the
		// button is neither clicked nor toggled.
		column.reset();
		QPushButton* power = nearest(window, viewport, column.powers, lower);
		const bool checked = power->isChecked();
		const int before = column.offset();
		const QPoint from = centreIn(window, power);
		drag(window, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("drag_across_button"),
			column.clicks == 0 && power->isChecked() == checked && scrolled > pixels(viewport, 5),
			QStringLiteral("clicks %1, toggled %2, scrolled %3 px").arg(column.clicks)
				.arg(yesNo(power->isChecked() != checked)).arg(scrolled));
	}
	{
		// A finger that rests on the button first and then moves: the press
		// has reached the button, and the drag takes it back.
		column.reset();
		QPushButton* power = nearest(window, viewport, column.powers, lower);
		const bool checked = power->isChecked();
		const int before = column.offset();
		const QPoint from = centreIn(window, power);
		drag(window, from, from - QPoint(0, pixels(viewport, 20)), 6,
			int(PhoneScroll::PressDelaySeconds * 1000) + 100);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("rest_then_drag_across_button"),
			column.clicks == 0 && power->isChecked() == checked && !power->isDown() && scrolled > pixels(viewport, 5),
			QStringLiteral("clicks %1, toggled %2, still down %3, scrolled %4 px").arg(column.clicks)
				.arg(yesNo(power->isChecked() != checked)).arg(yesNo(power->isDown())).arg(scrolled));
	}
	{
		// A scroll whose first move goes a little sideways still scrolls the
		// column, which only scrolls up and down, and clicks nothing.
		column.reset();
		const QPoint from(Width - 60, lower);
		const int before = column.offset();
		sidewaysStartDrag(window, viewport, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("sideways_start_drag_column"), column.clicks == 0 && scrolled > pixels(viewport, 5),
			QStringLiteral("clicks %1, scrolled %2 px").arg(column.clicks).arg(scrolled));
	}
	{
		// A tap still clicks.
		column.reset();
		QPushButton* power = nearest(window, viewport, column.powers, lower);
		const bool checked = power->isChecked();
		tap(window, centreIn(window, power));
		settle(viewport);
		report(QStringLiteral("tap_button"), column.clicks == 1 && power->isChecked() != checked,
			QStringLiteral("clicks %1, toggled %2").arg(column.clicks).arg(yesNo(power->isChecked() != checked)));
	}
	{
		// Two taps on a cell are the press, release, double-click and release
		// a mouse makes: one press, one double-click. The second tap adds no
		// press of its own, or a routing cell would toggle its connection back
		// as its editor opens.
		column.reset();
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		PressCell* cell = nearest(window, viewport, column.cells, lower);
		cell->presses = 0;
		cell->doubleClicks = 0;
		const QPoint at = centreIn(window, cell);
		tap(window, at);
		QTest::qWait(60);
		tap(window, at);
		QTest::qWait(100);
		settle(viewport);
		report(QStringLiteral("double_tap_cell"), cell->presses == 1 && cell->doubleClicks == 1,
			QStringLiteral("presses %1, double-clicks %2").arg(cell->presses).arg(cell->doubleClicks));
	}
	{
		// The same with a second tap held past the press delay: the press the
		// scroller hands over then, before the finger lifts, is the double-click.
		column.reset();
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		PressCell* cell = nearest(window, viewport, column.cells, lower);
		cell->presses = 0;
		cell->doubleClicks = 0;
		const QPoint at = centreIn(window, cell);
		tap(window, at);
		QTest::qWait(60);
		press(window, at);
		QTest::qWait(int(PhoneScroll::PressDelaySeconds * 1000) + 100);
		lift(window, at);
		QTest::qWait(100);
		settle(viewport);
		report(QStringLiteral("double_tap_cell_held"), cell->presses == 1 && cell->doubleClicks == 1,
			QStringLiteral("presses %1, double-clicks %2").arg(cell->presses).arg(cell->doubleClicks));
	}
	{
		// A drag that starts soon after a tap elsewhere: Qt turns its press
		// into a double-click, which must not keep the list from scrolling
		// or reach the button under the finger.
		column.reset();
		QPushButton* tapped = nearest(window, viewport, column.powers, Height / 3);
		QPushButton* power = nearest(window, viewport, column.powers, lower);
		const bool checked = power->isChecked();
		tap(window, centreIn(window, tapped));
		const int before = column.offset();
		const QPoint from = centreIn(window, power);
		drag(window, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("drag_soon_after_tap"),
			column.clicks == 1 && power->isChecked() == checked && scrolled > pixels(viewport, 5),
			QStringLiteral("clicks %1 (1 from the tap), toggled %2, scrolled %3 px").arg(column.clicks)
				.arg(yesNo(power->isChecked() != checked)).arg(scrolled));
	}
	{
		// A scroll that starts right after a tap, a finger's width from it,
		// on labels away from the buttons. Qt makes the second press a
		// double-click; it is not a double tap unless it lands on the first.
		column.reset();
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		const QPoint tapped(Width - 60, lower);
		tap(window, tapped);
		const QPoint from = tapped + QPoint(0, PhoneLayout::TouchTarget / 2);
		const int before = column.offset();
		drag(window, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("drag_right_after_tap_nearby_column"), column.clicks == 0 && scrolled > pixels(viewport, 5),
			QStringLiteral("clicks %1, scrolled %2 px").arg(column.clicks).arg(scrolled));
	}
	{
		// A tap on a list still flinging stops it and clicks nothing. The
		// fling starts on a label, away from the buttons.
		column.reset();
		const QPoint from(Width - 60, lower);
		QScroller* scroller = QScroller::scroller(viewport);
		drag(window, from, from - QPoint(0, pixels(viewport, 40)), 4, 0, true);
		QTest::qWait(40);
		const bool flinging = scroller->state() == QScroller::Scrolling;
		QPushButton* power = nearest(window, viewport, column.powers, Height / 2);
		const bool checked = power->isChecked();
		tap(window, centreIn(window, power));
		const bool stopped = scroller->state() != QScroller::Scrolling;
		settle(viewport);
		report(QStringLiteral("tap_during_fling"),
			flinging && column.clicks == 0 && power->isChecked() == checked && stopped,
			QStringLiteral("flinging %1, clicks %2, toggled %3, stopped %4").arg(yesNo(flinging)).arg(column.clicks)
				.arg(yesNo(power->isChecked() != checked)).arg(yesNo(stopped)));
	}
}

void checkKnobs(const QString& skin)
{
	SkinManager::instance()->applySkin(skin, true);
	const QString gesture = SkinManager::instance()->knobGesture() == KnobGesture::VerticalDrag
		? QStringLiteral("vertical") : QStringLiteral("rotary");
	Column column;
	QWidget* window = &column.window;
	QWidget* viewport = column.viewport();
	const int lower = Height * 3 / 4;

	{
		// A finger that moves at once from a knob scrolls and leaves the value.
		column.reset();
		AudioKnob* knob = nearest(window, viewport, column.knobs, lower);
		const int value = knob->value();
		const int before = column.offset();
		const QPoint from = centreIn(window, knob) + QPoint(12, 0);
		drag(window, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("drag_across_knob_%1").arg(gesture),
			knob->value() == value && scrolled > pixels(viewport, 5),
			QStringLiteral("value %1 -> %2, scrolled %3 px").arg(value).arg(knob->value()).arg(scrolled));
	}
	{
		// A finger that rests on the knob first turns it, and the list stays.
		column.reset();
		AudioKnob* knob = nearest(window, viewport, column.knobs, lower);
		const int value = knob->value();
		const int before = column.offset();
		const QPoint from = centreIn(window, knob) + QPoint(12, 0);
		drag(window, from, from - QPoint(0, pixels(viewport, 16)), 8,
			int(PhoneScroll::PressDelaySeconds * 1000) + 120);
		settle(viewport);
		const int scrolled = column.offset() - before;
		report(QStringLiteral("rest_then_turn_knob_%1").arg(gesture),
			knob->value() != value && scrolled == 0,
			QStringLiteral("value %1 -> %2, scrolled %3 px").arg(value).arg(knob->value()).arg(scrolled));
	}
	{
		// Two taps on the same spot of a knob still ask for its default.
		column.reset();
		QTest::qWait(500);
		AudioKnob* knob = nearest(window, viewport, column.knobs, lower);
		const QPoint at = centreIn(window, knob);
		tap(window, at);
		QTest::qWait(60);
		tap(window, at);
		settle(viewport);
		report(QStringLiteral("double_tap_knob_%1").arg(gesture), column.resets == 1,
			QStringLiteral("default asked %1 times").arg(column.resets));
	}
}

// The filter picker's list under its search field: an item is chosen when it
// is clicked or activated (FilterPickerView), and the list scrolls per pixel.
struct Picker
{
	QWidget window;
	QLineEdit* search = nullptr;
	QListWidget* list = nullptr;
	int chosen = 0;

	Picker()
	{
		window.resize(Width, Height);
		auto* layout = new QVBoxLayout(&window);
		layout->setContentsMargins(0, 0, 0, 0);
		search = new QLineEdit(&window);
		search->setFixedHeight(PhoneLayout::TouchTarget);
		layout->addWidget(search);
		list = new QListWidget(&window);
		list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		for (int i = 0; i < 60; ++i)
		{
			auto* item = new QListWidgetItem(QStringLiteral("Filter type %1").arg(i + 1), list);
			item->setSizeHint(QSize(Width, PhoneLayout::TouchTarget));
		}
		QObject::connect(list, &QListWidget::itemClicked, list, [this]() { ++chosen; });
		QObject::connect(list, &QListWidget::itemActivated, list, [this]() { ++chosen; });
		layout->addWidget(list);
		attach(list->viewport());
		window.show();
		if (!QTest::qWaitForWindowExposed(&window))
			report(QStringLiteral("picker_window"), false, QStringLiteral("the window was not exposed"));
	}
	Picker(const Picker&) = delete;
	Picker& operator=(const Picker&) = delete;

	int offset() const
	{
		return list->verticalScrollBar()->value();
	}
};

void checkPicker()
{
	Picker picker;
	QWidget* window = &picker.window;
	QWidget* viewport = picker.list->viewport();
	const QPoint lower(Width / 2, Height * 3 / 4);

	settle(viewport);
	picker.list->verticalScrollBar()->setValue(picker.list->verticalScrollBar()->maximum() / 2);
	QTest::qWait(30);
	{
		const int before = picker.offset();
		drag(window, lower, lower - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = picker.offset() - before;
		report(QStringLiteral("drag_across_picker"), picker.chosen == 0 && scrolled > pixels(viewport, 5),
			QStringLiteral("chosen %1, scrolled %2 px").arg(picker.chosen).arg(scrolled));
	}
	{
		// A drag that starts soon after a tap on the search field.
		picker.chosen = 0;
		tap(window, picker.search->mapTo(window, picker.search->rect().center()));
		const int before = picker.offset();
		drag(window, lower, lower - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = picker.offset() - before;
		report(QStringLiteral("drag_soon_after_tap_picker"), picker.chosen == 0 && scrolled > pixels(viewport, 5),
			QStringLiteral("chosen %1, scrolled %2 px").arg(picker.chosen).arg(scrolled));
	}
	{
		picker.chosen = 0;
		QTest::qWait(500);
		tap(window, lower);
		settle(viewport);
		report(QStringLiteral("tap_picker"), picker.chosen >= 1, QStringLiteral("chosen %1").arg(picker.chosen));
	}
}

// A real sheet with more rows than it shows. A row is chosen when clicked.
void checkSheet()
{
	QWidget window;
	window.resize(Width, Height);
	window.show();
	if (!QTest::qWaitForWindowExposed(&window))
		report(QStringLiteral("sheet_window"), false, QStringLiteral("the window was not exposed"));
	auto* sheet = new BottomSheet(&window);
	sheet->setTitle(QStringLiteral("Touch check"));
	int chosen = 0;
	for (int i = 0; i < 30; ++i)
		sheet->addRow(QStringLiteral("Row %1").arg(i + 1), [&chosen]() { ++chosen; });
	sheet->open();
	QTest::qWait(200);
	auto* scroll = sheet->findChild<QScrollArea*>(QStringLiteral("BottomSheetScroll"));
	if (scroll == nullptr)
	{
		report(QStringLiteral("sheet"), false, QStringLiteral("no BottomSheetScroll"));
		return;
	}
	QWidget* viewport = scroll->viewport();
	QList<QAbstractButton*> rows = scroll->widget()->findChildren<QAbstractButton*>();
	const int lower = scroll->mapTo(&window, QPoint(0, scroll->height() * 3 / 4)).y();

	settle(viewport);
	QAbstractButton* row = nearest(&window, viewport, rows, lower);
	const int before = scroll->verticalScrollBar()->value();
	const QPoint from = centreIn(&window, row);
	drag(&window, from, from - QPoint(0, pixels(viewport, 25)), 8);
	settle(viewport);
	const int scrolled = scroll->verticalScrollBar()->value() - before;
	report(QStringLiteral("drag_across_sheet_row"), chosen == 0 && scrolled > pixels(viewport, 5),
		QStringLiteral("chosen %1, scrolled %2 px").arg(chosen).arg(scrolled));

	row = nearest(&window, viewport, rows, lower);
	tap(&window, centreIn(&window, row));
	QTest::qWait(100);
	report(QStringLiteral("tap_sheet_row"), chosen == 1, QStringLiteral("chosen %1").arg(chosen));
}

// The picker entries FilterTable gives the sheet, from the catalogue.
QList<FilterPickerEntry> catalogueEntries()
{
	QList<FilterPickerEntry> entries;
	for (const FilterCommandCatalog::TemplateEntry& entry : FilterCommandCatalog::pickerTemplates())
	{
		const QString line = entry.line != nullptr ? QString::fromLatin1(entry.line) : QString();
		entries.append({ FilterCommandCatalog::templatePath(entry), FilterCommandCatalog::templateName(entry),
			line, filterTemplateDescription(line) });
	}
	return entries;
}

// Counts the drags an object starts as their parent: FilterTable creates its
// QDrag as its own child. The child is looked at once its constructor has run.
class DragCounter final : public QObject
{
public:
	explicit DragCounter(QObject* parent)
		: QObject(parent)
	{
		parent->installEventFilter(this);
	}

	int count = 0;

protected:
	bool eventFilter(QObject*, QEvent* event) override
	{
		if (event->type() == QEvent::ChildAdded)
		{
			const QPointer<QObject> child = static_cast<QChildEvent*>(event)->child();
			QMetaObject::invokeMethod(this, [this, child]() {
				if (qobject_cast<QDrag*>(child.data()) != nullptr)
					++count;
			}, Qt::QueuedConnection);
		}
		return false;
	}
};

// A main window applies the stored skin when it is built, so a check that opens
// one stores its skin first.
void useSkin(const QString& skin)
{
	QSettings settings = EditorSettings::openStore();
	EditorSettings::writeSkinChoice(settings, { skin, true });
	settings.sync();
	SkinManager::instance()->applySkin(skin, true);
}

// The main window's own card list (MainWindow::addTab) with a configuration
// of many filters. A finger that rests on a card's header and then moves
// scrolls the list: it neither drags the card nor holds the list still.
void checkCardList(const QString& skin)
{
	useSkin(skin);
	const QString configPath = QDir(EditorSettingsStore::configDirectory()).filePath(QStringLiteral("touch-check.txt"));
	{
		QFile config(configPath);
		if (!config.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
		{
			report(QStringLiteral("card_list_%1").arg(skin), false, QStringLiteral("cannot write %1").arg(configPath));
			return;
		}
		config.write("Preamp: -6 dB\n");
		for (int i = 0; i < 30; ++i)
		{
			config.write(QStringLiteral("Filter: ON PK Fc %1 Hz Gain -2 dB Q 1.41\n").arg(40 + i * 60).toLatin1());
			// A Send card in the middle: its routing board scrolls sideways
			// inside the list, which scrolls up and down.
			if (i == 15)
				config.write("Send: {0d6a0000-0000-4000-8000-000000000002} L=L R=R C=C LFE=LFE RL=RL RR=RR SL=SL SR=SR Latency=20\n");
		}
	}
	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(Width, Height);
	window.load(configPath);
	window.show();
	if (!QTest::qWaitForWindowExposed(&window))
		report(QStringLiteral("card_list_window_%1").arg(skin), false, QStringLiteral("the window was not exposed"));
	QTest::qWait(500);

	FilterTable* table = window.probe().currentFilterTable();
	QScrollArea* area = nullptr;
	for (QWidget* parent = table != nullptr ? table->parentWidget() : nullptr; parent != nullptr && area == nullptr;
		parent = parent->parentWidget())
		area = qobject_cast<QScrollArea*>(parent);
	if (table == nullptr || area == nullptr || !QScroller::hasScroller(area->viewport()))
	{
		report(QStringLiteral("card_list_%1").arg(skin), false, QStringLiteral("no card list with a finger scroller"));
		return;
	}
	QWidget* viewport = area->viewport();
	QScrollBar* bar = area->verticalScrollBar();
	const QList<QString> lines = table->getLines();
	auto* drags = new DragCounter(table);
	// On the phone a drag and drop starts after Qt's 10 px and a scroll after
	// 2.5 mm, about 16 px at Android's 160 px per inch. This screen measures
	// 2.5 mm as fewer pixels, so the drag threshold comes down in the same
	// proportion, and the drag gets the head start it has on the phone.
	const int startDragDistance = QApplication::startDragDistance();
	QApplication::setStartDragDistance(qMax(1, qRound(QScroller::scroller(viewport)->pixelPerMeter().y()
		* PhoneScroll::DragStartMeters * 10.0 / 16.0)));
	auto middle = [&]() {
		settle(viewport);
		bar->setValue(bar->maximum() / 2);
		QTest::qWait(50);
	};
	auto header = [&]() {
		// The header on show nearest the lower third. A card itself can be
		// too tall to be on show whole.
		const QRect visible(viewport->mapTo(&window, QPoint(0, 0)), viewport->size());
		QPoint best;
		for (const FilterCardRow* card : table->findChildren<FilterCardRow*>())
		{
			const QRect area = card->getHeaderRect().translated(card->mapTo(&window, QPoint(0, 0)));
			if (!card->isVisible() || !visible.contains(area))
				continue;
			if (best.isNull() || qAbs(area.center().y() - Height * 2 / 3) < qAbs(best.y() - Height * 2 / 3))
				best = area.center();
		}
		return best;
	};

	{
		// A finger that starts slowly moves a pixel or two per frame, so each
		// threshold is met on its own pixel.
		middle();
		const QPoint from = header();
		const int before = bar->value();
		const int travel = pixels(viewport, 20);
		drag(&window, from, from - QPoint(0, travel), travel, int(PhoneScroll::PressDelaySeconds * 1000) + 100);
		settle(viewport);
		const int scrolled = bar->value() - before;
		const bool same = table->getLines() == lines;
		report(QStringLiteral("rest_then_drag_card_header_%1").arg(skin),
			!from.isNull() && same && drags->count == 0 && scrolled > pixels(viewport, 5),
			QStringLiteral("scrolled %1 px, drags started %2, lines unchanged %3").arg(scrolled).arg(drags->count)
				.arg(yesNo(same)));
	}
	{
		middle();
		const QPoint from = header();
		const int before = bar->value();
		sidewaysStartDrag(&window, viewport, from, from - QPoint(0, pixels(viewport, 25)), 8);
		settle(viewport);
		const int scrolled = bar->value() - before;
		report(QStringLiteral("sideways_start_drag_card_list_%1").arg(skin), !from.isNull() && scrolled > pixels(viewport, 5),
			QStringLiteral("scrolled %1 px").arg(scrolled));
	}
	QApplication::setStartDragDistance(startDragDistance);

	{
		// A finger that pulls the list past its top and lets go. Qt shows the
		// pull, and the bounce back, by moving the viewport itself; a moving
		// viewport cannot keep the pixels already drawn, so the whole list was
		// drawn again in every frame of both (PhoneScroll::enable). The list's
		// own widget moves instead and the viewport stays where it is.
		settle(viewport);
		bar->setValue(0);
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		QWidget* content = area->widget();
		const QPoint viewportAt = viewport->pos();
		const QPoint from = header();
		const int travel = pixels(viewport, 15);
		constexpr int steps = 10;
		press(&window, from);
		QTest::qWait(StepMs);
		for (int step = 1; step <= steps; ++step)
		{
			move(&window, from + QPoint(0, travel * step / steps));
			QTest::qWait(StepMs);
		}
		const QPoint viewportPulled = viewport->pos() - viewportAt;
		const int contentPulled = content != nullptr ? content->y() : 0;
		lift(&window, from + QPoint(0, travel));
		QTest::qWait(StepMs);
		settle(viewport);
		const QPoint viewportAfter = viewport->pos() - viewportAt;
		const int contentAfter = content != nullptr ? content->y() : -1;
		report(QStringLiteral("pull_past_top_card_list_%1").arg(skin),
			!from.isNull() && viewportPulled.isNull() && contentPulled > 0 && viewportAfter.isNull() && contentAfter == 0
				&& bar->value() == 0,
			QStringLiteral("while pulled the viewport moved %1 px and the list %2 px; after the bounce the viewport is %3 px "
				"off and the list at %4 px, scrolled %5 px").arg(viewportPulled.y()).arg(contentPulled)
				.arg(viewportAfter.y()).arg(contentAfter).arg(bar->value()));
	}

	{
		// The row at the end of the list that adds a filter, tapped as a
		// finger taps. The list's scroller holds the tap back and, when the
		// finger lifts, sends the row its press and release from inside its
		// own handling; the row opens the picker sheet, which runs an event
		// loop until it closes. A drag in the sheet's list must scroll it.
		// On the phone it did not: the scroller ignores every finger while it
		// is sending, and it was sending for as long as the sheet was open.
		AddCardRow* addRow = table->findChild<AddCardRow*>();
		settle(viewport);
		if (addRow != nullptr)
			area->ensureWidgetVisible(addRow, 0, Height / 4);
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		int sheetScrolled = -1;
		// A picker that fits in the sheet (the Matrix board) has nothing to
		// scroll.
		bool fits = false;
		QString detail = QStringLiteral("the picker sheet did not open");
		QTimer::singleShot(400, &window, [&]() {
			const QPointer<BottomSheet> sheet = window.findChild<BottomSheet*>(QStringLiteral("FilterPickerSheet"));
			if (sheet == nullptr)
				return;
			QAbstractScrollArea* list = nullptr;
			for (QAbstractScrollArea* candidate : sheet->findChildren<QAbstractScrollArea*>())
			{
				if (candidate->isVisible() && (list == nullptr || candidate->viewport()->height() > list->viewport()->height()))
					list = candidate;
			}
			if (list == nullptr || !QScroller::hasScroller(list->viewport()))
			{
				detail = QStringLiteral("no list with a finger scroller in the sheet");
				sheet->dismiss();
				return;
			}
			QWidget* listViewport = list->viewport();
			QScrollBar* listBar = list->verticalScrollBar();
			const QPoint from = listViewport->mapTo(&window, QPoint(listViewport->width() * 2 / 3, listViewport->height() * 3 / 4));
			const int before = listBar->value();
			drag(&window, from, from - QPoint(0, pixels(listViewport, 25)), 8);
			settle(listViewport);
			sheetScrolled = listBar->value() - before;
			fits = listBar->maximum() == 0;
			detail = QStringLiteral("range %1 px, scrolled %2 px").arg(listBar->maximum()).arg(sheetScrolled);
			if (sheet != nullptr)
				sheet->dismiss();
		});
		if (addRow != nullptr)
			tap(&window, addRow->mapTo(&window, addRow->rect().center()));
		QTest::qWait(300);
		report(QStringLiteral("tap_add_then_drag_picker_%1").arg(skin),
			fits ? sheetScrolled == 0 : sheetScrolled > pixels(viewport, 5), detail);
	}

	// The Send card's routing board, eight channels wide: a sideways drag on it
	// moves the board and leaves the list, which only scrolls up and down; a
	// vertical one scrolls the list.
	QAbstractScrollArea* board = nullptr;
	for (QAbstractScrollArea* candidate : table->findChildren<QAbstractScrollArea*>())
	{
		if (QScroller::hasScroller(candidate->viewport()))
			board = candidate;
	}
	if (board == nullptr)
	{
		report(QStringLiteral("send_board_%1").arg(skin), false, QStringLiteral("no routing board with a finger scroller"));
		return;
	}
	settle(viewport);
	area->ensureWidgetVisible(board, 0, Height / 4);
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
	QScrollBar* boardBar = board->horizontalScrollBar();
	boardBar->setValue(boardBar->maximum());
	QTest::qWait(30);
	const QPoint centre = board->viewport()->mapTo(&window, board->viewport()->rect().center());
	{
		const int listBefore = bar->value();
		const int boardBefore = boardBar->value();
		// Sideways, with the little vertical travel a real swipe has.
		drag(&window, centre, centre + QPoint(pixels(viewport, 25), -pixels(viewport, 5)), 8);
		settle(board->viewport());
		settle(viewport);
		const int listMoved = bar->value() - listBefore;
		const int boardMoved = boardBar->value() - boardBefore;
		report(QStringLiteral("sideways_drag_send_board_%1").arg(skin),
			listMoved == 0 && (boardBar->maximum() == 0 || boardMoved != 0),
			QStringLiteral("board range %1 px, board moved %2 px, list moved %3 px").arg(boardBar->maximum())
				.arg(boardMoved).arg(listMoved));
	}
	{
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		const QPoint at = board->viewport()->mapTo(&window, board->viewport()->rect().center());
		const int listBefore = bar->value();
		drag(&window, at, at - QPoint(0, pixels(viewport, 25)), 8);
		settle(board->viewport());
		settle(viewport);
		const int listMoved = bar->value() - listBefore;
		report(QStringLiteral("vertical_drag_send_board_%1").arg(skin), listMoved > pixels(viewport, 5),
			QStringLiteral("list moved %1 px").arg(listMoved));
	}
}

// Each skin's own picker in the real sheet, readied as FilterTable readies it
// on a phone (PhonePicker::prepare). Only a tap chooses a filter: a drag
// that starts on an entry, at once, a little sideways or after a rest, scrolls
// the list and chooses nothing.
void checkSkinPicker(const QString& skin)
{
	SkinManager::instance()->applySkin(skin, true);
	QWidget window;
	window.resize(Width, Height);
	window.show();
	if (!QTest::qWaitForWindowExposed(&window))
		report(QStringLiteral("skin_picker_window_%1").arg(skin), false, QStringLiteral("the window was not exposed"));
	auto* sheet = new BottomSheet(&window);
	FilterPickerView* view = SkinManager::instance()->createFilterPicker(sheet->panel());
	view->setEntries(catalogueEntries());
	sheet->setContentWidget(PhonePicker::prepare(view));
	int chosen = 0;
	QObject::connect(view, &FilterPickerView::entryChosen, &window, [&chosen](int) { ++chosen; });
	sheet->open();
	QTest::qWait(300);

	// The list is the tallest scroll area on show in the sheet.
	QAbstractScrollArea* list = nullptr;
	for (QAbstractScrollArea* area : sheet->findChildren<QAbstractScrollArea*>())
	{
		if (area->isVisible() && (list == nullptr || area->viewport()->height() > list->viewport()->height()))
			list = area;
	}
	// A picker that fits in the sheet (the Matrix board on a tall screen) has
	// nothing to scroll; its drags must still choose nothing.
	const bool fits = list != nullptr && list->verticalScrollBar()->maximum() == 0;
	report(QStringLiteral("picker_scrolls_%1").arg(skin), list != nullptr && QScroller::hasScroller(list->viewport()),
		list == nullptr ? QStringLiteral("no scroll area in the sheet")
			: QStringLiteral("range %1 px, finger scroller %2").arg(list->verticalScrollBar()->maximum())
				.arg(yesNo(QScroller::hasScroller(list->viewport()))));
	auto scrolledEnough = [&](int scrolled, int travel) {
		return fits ? scrolled == 0 : scrolled > travel / 5;
	};
	if (list == nullptr)
	{
		sheet->dismiss();
		return;
	}
	QWidget* viewport = list->viewport();
	QScrollBar* bar = list->verticalScrollBar();
	// The spot of each drag was found by tapping it, and a press there soon
	// after is a double tap, so every scenario waits out the double-click
	// interval first.
	auto middle = [&]() {
		if (QScroller::hasScroller(viewport))
			settle(viewport);
		bar->setValue(bar->maximum() / 2);
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
		chosen = 0;
	};

	// A spot that a tap turns into a choice, searched from the lower part of
	// the list upwards (a heading or an empty cell chooses nothing).
	middle();
	QPoint entry;
	const int x = viewport->width() * 2 / 3;
	for (int y = viewport->height() * 3 / 4; y > viewport->height() / 3 && entry.isNull(); y -= PhoneLayout::TouchTarget / 2)
	{
		const QPoint at = viewport->mapTo(&window, QPoint(x, y));
		tap(&window, at);
		QTest::qWait(60);
		if (chosen > 0)
			entry = at;
		chosen = 0;
	}
	report(QStringLiteral("tap_picker_%1").arg(skin), !entry.isNull(),
		entry.isNull() ? QStringLiteral("no tap chose an entry") : QStringLiteral("a tap chose an entry"));
	if (entry.isNull())
	{
		sheet->dismiss();
		return;
	}

	const int travel = pixels(viewport, 25);
	{
		middle();
		const int before = bar->value();
		drag(&window, entry, entry - QPoint(0, travel), 8);
		if (QScroller::hasScroller(viewport))
			settle(viewport);
		const int scrolled = bar->value() - before;
		report(QStringLiteral("drag_picker_%1").arg(skin), chosen == 0 && scrolledEnough(scrolled, travel),
			QStringLiteral("chosen %1, scrolled %2 px").arg(chosen).arg(scrolled));
	}
	{
		middle();
		const int before = bar->value();
		sidewaysStartDrag(&window, viewport, entry, entry - QPoint(0, travel), 8);
		if (QScroller::hasScroller(viewport))
			settle(viewport);
		const int scrolled = bar->value() - before;
		report(QStringLiteral("sideways_start_drag_picker_%1").arg(skin), chosen == 0 && scrolledEnough(scrolled, travel),
			QStringLiteral("chosen %1, scrolled %2 px").arg(chosen).arg(scrolled));
	}
	{
		middle();
		const int before = bar->value();
		drag(&window, entry, entry - QPoint(0, travel), 8, int(PhoneScroll::PressDelaySeconds * 1000) + 100);
		if (QScroller::hasScroller(viewport))
			settle(viewport);
		const int scrolled = bar->value() - before;
		report(QStringLiteral("rest_then_drag_picker_%1").arg(skin), chosen == 0 && scrolledEnough(scrolled, travel),
			QStringLiteral("chosen %1, scrolled %2 px").arg(chosen).arg(scrolled));
	}
	sheet->dismiss();
	QTest::qWait(100);
}

// Cards with knobs and a two-way switch, in the window's own card list. A switch
// that stacks its two words keeps the height both need, and
// what stands beside the knob stands level with it.
void checkSwitchCard(const QString& skin)
{
	const QString scenario = QStringLiteral("switch_card_%1").arg(skin);
	useSkin(skin);
	const QString configPath = QDir(EditorSettingsStore::configDirectory()).filePath(QStringLiteral("switch-check.txt"));
	{
		QFile config(configPath);
		if (!config.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
		{
			report(scenario, false, QStringLiteral("cannot write %1").arg(configPath));
			return;
		}
		config.write("BassShape: Mode=Deep Amount=30%\nFilter: ON AP Fc 900 Hz Q 0.7\n");
	}
	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(Width, Height);
	window.load(configPath);
	window.show();
	const bool exposed = QTest::qWaitForWindowExposed(&window);
	QTest::qWait(300);

	const FilterTable* table = window.probe().currentFilterTable();
	const QList<QWidget*> blocks = table != nullptr
		? table->findChildren<QWidget*>(QStringLiteral("EffectCardParamBlock")) : QList<QWidget*>();
	const QList<SegmentedControl*> switches = table != nullptr
		? table->findChildren<SegmentedControl*>() : QList<SegmentedControl*>();
	if (!exposed || blocks.size() != 2 || switches.size() != 2)
	{
		report(scenario, false, QStringLiteral("no Bass shape and all-pass cards with a switch each"));
		return;
	}
	bool whole = true;
	QStringList heights;
	for (const SegmentedControl* segments : switches)
	{
		const bool stacked = SkinManager::instance()->segmentedControlAxis(int(segments->labels().size())) == Qt::Vertical;
		const int needed = segments->minimumSizeHint().height();
		// What its block leaves of it on show, not the height it was given.
		const int shown = qMin(segments->height(), segments->parentWidget()->height() - segments->y());
		whole = whole && (!stacked || shown >= needed);
		heights.append(QStringLiteral("%1 px of %2%3").arg(shown).arg(needed)
			.arg(stacked ? QStringLiteral(" stacked") : QString()));
	}
	const QRect first = blocks[0]->geometry();
	const QRect second = blocks[1]->geometry();
	const bool sameLine = first.top() <= second.bottom() && second.top() <= first.bottom();
	const int offset = qAbs(first.center().y() - second.center().y());
	report(scenario, whole && (!sameLine || offset <= 1),
		QStringLiteral("switches %1; on the knob's line %2, %3 px off its centre")
			.arg(heights.join(QStringLiteral(", ")), yesNo(sameLine)).arg(offset));
}
}

int run(const QStringList& arguments)
{
	touchGesture = arguments.contains(QStringLiteral("--touch-gesture"));
	PhoneLayout::setPreviewActive(true);
	// The device's point-size fix, as --phone-shots applies it: without it the
	// text, and every control sized from it, is smaller than on a phone.
	if (const QScreen* screen = QGuiApplication::primaryScreen();
		screen != nullptr && qRound(screen->logicalDotsPerInchY()) != 96)
		PointSizeDpi::install(*static_cast<QApplication*>(QCoreApplication::instance()));

	QTemporaryDir temporary;
	if (!temporary.isValid())
	{
		std::fprintf(stderr, "phone touch check: cannot create temporary settings directory\n");
		return 1;
	}
	EditorSettingsStore::setTemporaryRoot(temporary.path());
	qputenv("XDG_CONFIG_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-config"))));
	qputenv("XDG_DATA_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-data"))));
	qApp->setStyle(new CustomStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
	SkinThemeData::registerBundledFonts(true);
	touchscreen = QTest::createTouchDevice();

	std::printf("PHONE_TOUCH mode %s\n", touchGesture ? "touch gesture, Qt defaults" : "PhoneScroll");
	SkinManager::instance()->applySkin(QStringLiteral("flat"), true);
	checkButtons();
	checkKnobs(QStringLiteral("flat"));
	checkKnobs(QStringLiteral("minimal"));
	SkinManager::instance()->applySkin(QStringLiteral("flat"), true);
	checkPicker();
	checkSheet();
	for (const char* skin : { "flat", "rack", "studio", "minimal", "matrix" })
		checkSkinPicker(QString::fromLatin1(skin));
	for (const char* skin : { "flat", "matrix" })
		checkCardList(QString::fromLatin1(skin));
	for (const char* skin : { "flat", "rack", "studio", "minimal", "matrix" })
		checkSwitchCard(QString::fromLatin1(skin));
	std::printf("PHONE_TOUCH drag start %d px, press delay %d ms\n",
		qRound(QGuiApplication::primaryScreen()->physicalDotsPerInchY() * PhoneScroll::DragStartMeters / 0.0254),
		int(PhoneScroll::PressDelaySeconds * 1000));
	std::printf("PHONE_TOUCH %d failed\n", failures);
	return failures == 0 ? 0 : 1;
}
}
