/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/phone/PhoneLayout.h"
#include "MatrixFilterPicker.h"
#include "Editor/skins/shared/SkinPaint.h"

#include <algorithm>

#include <QFontMetrics>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "Editor/helpers/GUIHelper.h"

namespace
{
// Metric constants in logical pixels; s() rounds each to a whole pixel so the
// board keeps its 1px-rule density (Qt's device pixel ratio does the scaling).
namespace Metrics
{
constexpr double headerHeight = 32.0;
constexpr double footerHeight = 22.0;
constexpr double cellHeight = 30.0;
// The faint column grid behind the entry cells; same pitch as the card
// chrome's graph paper (MatrixMetrics::gridPitch).
constexpr double gridPitch = 24.0;
constexpr double railMinWidth = 132.0;
constexpr double railMaxWidth = 204.0;
constexpr double entryMinWidth = 240.0;
// Keeps the whole instrument inside the host's ~300-460px width window.
constexpr double panelMaxWidth = 458.0;
constexpr double panelMaxHeight = 478.0;
}

int s(double pixel)
{
	return qRound(pixel);
}
}

MatrixFilterPickerView::MatrixFilterPickerView(const SkinTokens& tokens, QWidget* parent)
	: FilterPickerView(parent),
	  skinTokens(tokens)
{
	setObjectName(QStringLiteral("MatrixFilterPicker"));
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
}

void MatrixFilterPickerView::entriesChanged()
{
	query.clear();
	rebuildBuses(pickerEntries());
	applyQuery();
	computeMetrics();
	setFixedSize(computedSize);
	updateGeometry();
	update();
}

QSize MatrixFilterPickerView::sizeHint() const
{
	return computedSize.isValid() ? computedSize : QSize(s(360.0), s(220.0));
}

void MatrixFilterPickerView::galleryShowcase(GalleryShowcase kind)
{
	if (kind == GalleryShowcase::PhaseAndTimeSearch)
	{
		// Where Delay and the two all-pass sections went. The category is part
		// of what the shared predicate searches, so one term returns the whole
		// group.
		query = QStringLiteral("phase");
		applyQuery();
		update();
		return;
	}

	if (kind == GalleryShowcase::ControlSearch)
	{
		// The Control bus: its cells are the ones with a board annotation
		// beside the name, which the resting board (opened on the parametric
		// filters) never shows.
		query = QStringLiteral("control");
		applyQuery();
		update();
		return;
	}

	if (kind == GalleryShowcase::EffectsSearch)
	{
		query = effectsSectionName();
		applyQuery();
		update();
		return;
	}

	if (kind == GalleryShowcase::EmptySearch)
	{
		// A scan no template answers: every bus count drops to 0, the rail
		// dims, and the entry column posts the NO SIGNAL board notation
		// painted by paintEvent.
		query = QStringLiteral("zzzz");
		applyQuery();
		update();
		return;
	}

	// HoverFirstEntry: the pointer rests on the second entry cell, which the
	// pointer engages exactly as the arrow keys would, and the next answering
	// bus shows the rail's pre-light (the rail stays pre-light only: a
	// diagonal sweep across it toward a cell must not switch buses).
	query.clear();
	applyQuery();
	cursorRow = visibleRows(activeBus).size() > 1 ? 1 : 0;
	hoverBus = -1;
	for (int b = 0; b < buses.size(); b++)
	{
		if (b != activeBus && busHasMatches(b))
		{
			hoverBus = b;
			break;
		}
	}
	update();
}

void MatrixFilterPickerView::rebuildBuses(const QList<FilterPickerEntry>& entries)
{
	buses.clear();

	QHash<QString, int> busOf;
	for (int i = 0; i < entries.size(); i++)
	{
		const FilterPickerEntry& entry = entries[i];
		const bool general = entry.path.isEmpty();
		const QString key = general ? QString() : entry.path.join(QStringLiteral(" / "));
		int busIndex = busOf.value(key, -1);
		if (busIndex < 0)
		{
			Bus bus;
			bus.label = (general ? tr("General") : key).toUpper();
			buses.append(bus);
			busIndex = buses.size() - 1;
			busOf.insert(key, busIndex);
		}
		Cell cell;
		cell.entryIndex = i;
		cell.name = entry.name;
		// The cell prints the name and, at its right edge, the parenthetical
		// as a board annotation; the scan still searches the full name.
		const FilterPickerTitleParts parts = filterPickerTitleParts(entry.name);
		cell.title = parts.title;
		cell.note = parts.note;
		cell.line = entry.line;
		buses[busIndex].cells.append(cell);
	}

	// The buses keep the order the entries first name them in, the unnamed
	// General group (comments and includes) at the top included.

	// Stable board coordinates: bus letter + 1-based cell number. They never
	// renumber while scanning.
	for (int b = 0; b < buses.size(); b++)
	{
		buses[b].letter = QString(QChar('A' + (b % 26)));
		for (int c = 0; c < buses[b].cells.size(); c++)
			buses[b].cells[c].coordinate = buses[b].letter + QString::number(c + 1);
	}

	// The board opens on the bus of the first Filter: line, the parametric
	// filters, so the instrument never opens onto a near-empty column. Without
	// such a line it opens on the first bus.
	activeBus = buses.isEmpty() ? -1 : 0;
	const auto firstFilter = std::find_if(entries.begin(), entries.end(),
		[](const FilterPickerEntry& entry) { return entry.line.startsWith(QLatin1String("Filter:")); });
	if (firstFilter != entries.end())
		activeBus = busOf.value(firstFilter->path.join(QStringLiteral(" / ")), activeBus);
	cursorRow = buses.isEmpty() ? -1 : 0;
	hoverBus = -1;
}

void MatrixFilterPickerView::computeMetrics()
{
	headerH = s(Metrics::headerHeight);
	footerH = s(Metrics::footerHeight);
	// A phone's finger needs a 48 px cell; the board then grows instead of
	// squeezing its cells back under the desktop panel height.
	const bool phone = PhoneLayout::active();
	cellH = phone ? qMax(s(Metrics::cellHeight), PhoneLayout::TouchTarget) : s(Metrics::cellHeight);

	const QFontMetrics busMetrics(monoFont(7.5, true, 0.5));
	const QFontMetrics nameMetrics(monoFont(8.5, false));
	const QFontMetrics noteMetrics(monoFont(7.5, false));
	const QFontMetrics coordMetrics(monoFont(7.0, true));

	int maxLabel = 0;
	int maxName = 0;
	int maxNote = 0;
	int maxCells = 0;
	QString widestCoordinate = QStringLiteral("A1");
	for (const Bus& bus : buses)
	{
		maxLabel = qMax(maxLabel, busMetrics.horizontalAdvance(bus.label));
		maxCells = qMax(maxCells, bus.cells.size());
		for (const Cell& cell : bus.cells)
		{
			maxName = qMax(maxName, nameMetrics.horizontalAdvance(cell.title));
			maxNote = qMax(maxNote, noteMetrics.horizontalAdvance(cell.note));
			if (cell.coordinate.size() > widestCoordinate.size())
				widestCoordinate = cell.coordinate;
		}
	}
	coordW = qMax(s(22.0), coordMetrics.horizontalAdvance(widestCoordinate) + s(8.0));

	const int countW = coordMetrics.horizontalAdvance(QStringLiteral("88"));
	railW = qBound(s(Metrics::railMinWidth),
			s(8.0) + s(16.0) + s(6.0) + maxLabel + s(6.0) + countW + s(8.0),
			s(Metrics::railMaxWidth));
	// The widest annotation gets a bounded allowance beside the widest
	// name; past it the annotation yields at paint time, so no board
	// widens to the panel limit for the sake of one long note.
	const int noteAllowance = maxNote > 0 ? s(12.0) + qMin(maxNote, s(140.0)) : 0;
	entryW = qBound(s(Metrics::entryMinWidth),
			s(8.0) + coordW + s(8.0) + maxName + noteAllowance + s(10.0),
			qMax(s(Metrics::entryMinWidth), s(Metrics::panelMaxWidth) - railW - 3));

	// Both columns share one fixed body height so switching buses never
	// resizes the popup; the grid simply has dark cells where a bus is short.
	bodyRows = qMax(buses.size(), maxCells);
	if (bodyRows < 1)
		bodyRows = 1;
	if (!phone && headerH + bodyRows * cellH + footerH + 2 > s(Metrics::panelMaxHeight))
		cellH = qMax(s(20.0), (s(Metrics::panelMaxHeight) - headerH - footerH - 2) / bodyRows);

	computedSize = QSize(railW + entryW + 3, headerH + bodyRows * cellH + footerH + 2);
}

void MatrixFilterPickerView::applyQuery()
{
	for (Bus& bus : buses)
	{
		for (Cell& cell : bus.cells)
		{
			const FilterPickerEntry entry{ {}, cell.name, cell.line, {} };
			cell.matches = filterPickerMatches(entry, bus.label, query);
		}
	}

	// Keep the operator's bus when it still answers; otherwise jump to the
	// first bus that does.
	if (activeBus < 0 || !busHasMatches(activeBus))
		activeBus = firstBusWithMatches();
	const int visibleCount = activeBus >= 0 ? visibleRows(activeBus).size() : 0;
	if (visibleCount == 0)
		cursorRow = -1;
	else
		cursorRow = qBound(0, cursorRow, visibleCount - 1);
}

QVector<int> MatrixFilterPickerView::visibleRows(int busIndex) const
{
	QVector<int> rows;
	if (busIndex < 0 || busIndex >= buses.size())
		return rows;
	for (int c = 0; c < buses[busIndex].cells.size(); c++)
	{
		if (buses[busIndex].cells[c].matches)
			rows.append(c);
	}
	return rows;
}

bool MatrixFilterPickerView::busHasMatches(int busIndex) const
{
	if (busIndex < 0 || busIndex >= buses.size())
		return false;
	for (const Cell& cell : buses[busIndex].cells)
	{
		if (cell.matches)
			return true;
	}
	return false;
}

int MatrixFilterPickerView::firstBusWithMatches() const
{
	for (int b = 0; b < buses.size(); b++)
	{
		if (busHasMatches(b))
			return b;
	}
	return -1;
}

const MatrixFilterPickerView::Cell* MatrixFilterPickerView::cursorCell() const
{
	if (activeBus < 0 || cursorRow < 0)
		return nullptr;
	const QVector<int> rows = visibleRows(activeBus);
	if (cursorRow >= rows.size())
		return nullptr;
	return &buses[activeBus].cells[rows[cursorRow]];
}

void MatrixFilterPickerView::chooseCursor()
{
	const Cell* cell = cursorCell();
	if (cell != nullptr)
		emit entryChosen(cell->entryIndex);
}

void MatrixFilterPickerView::moveCursor(int delta)
{
	if (buses.isEmpty())
		return;
	if (activeBus < 0)
	{
		activeBus = firstBusWithMatches();
		cursorRow = activeBus >= 0 ? 0 : -1;
		update();
		return;
	}
	const int count = visibleRows(activeBus).size();
	const int next = cursorRow + delta;
	if (next >= 0 && next < count)
	{
		cursorRow = next;
		update();
		return;
	}
	// Walking off either end of a bus continues onto the adjacent bus, so
	// Up/Down alone traverses the whole catalog.
	int b = activeBus;
	for (int step = 0; step < buses.size(); step++)
	{
		b = (b + (delta > 0 ? 1 : -1) + buses.size()) % buses.size();
		const int n = visibleRows(b).size();
		if (n > 0)
		{
			activeBus = b;
			cursorRow = delta > 0 ? 0 : n - 1;
			update();
			return;
		}
	}
}

void MatrixFilterPickerView::switchBus(int delta)
{
	if (buses.isEmpty())
		return;
	int b = activeBus < 0 ? firstBusWithMatches() : activeBus;
	if (b < 0)
		return;
	for (int step = 0; step < buses.size(); step++)
	{
		b = (b + (delta > 0 ? 1 : -1) + buses.size()) % buses.size();
		if (busHasMatches(b))
		{
			activeBus = b;
			cursorRow = 0;
			update();
			return;
		}
	}
}

QRect MatrixFilterPickerView::headerRect() const
{
	return QRect(1, 1, width() - 2, headerH);
}

QRect MatrixFilterPickerView::bodyRect() const
{
	return QRect(1, 1 + headerH, width() - 2, height() - 2 - headerH - footerH);
}

QRect MatrixFilterPickerView::railRect() const
{
	const QRect body = bodyRect();
	return QRect(body.left(), body.top(), railW, body.height());
}

QRect MatrixFilterPickerView::entriesRect() const
{
	const QRect body = bodyRect();
	return QRect(body.left() + railW + 1, body.top(), body.width() - railW - 1, body.height());
}

QRect MatrixFilterPickerView::footerRect() const
{
	return QRect(1, height() - 1 - footerH, width() - 2, footerH);
}

QRect MatrixFilterPickerView::busCellRect(int busIndex) const
{
	const QRect rail = railRect();
	return QRect(rail.left(), rail.top() + busIndex * cellH, rail.width(), cellH);
}

QRect MatrixFilterPickerView::entryCellRect(int visibleRow) const
{
	const QRect entries = entriesRect();
	return QRect(entries.left(), entries.top() + visibleRow * cellH, entries.width(), cellH);
}

QFont MatrixFilterPickerView::monoFont(double pointSize, bool bold, double letterSpacing) const
{
	const SkinTokens& tokens = skinTokens;
	QFont font(tokens.monoFontFamily);
	font.setFamilies(QStringList()
		<< tokens.monoFontFamily
		<< QStringLiteral("Consolas")
		<< QStringLiteral("Malgun Gothic"));
	font.setPointSizeF(pointSize);
	font.setBold(bold);
	if (letterSpacing > 0.0)
		font.setLetterSpacing(QFont::AbsoluteSpacing, letterSpacing);
	return font;
}

void MatrixFilterPickerView::paintEvent(QPaintEvent* event)
{
	Q_UNUSED(event);
	const SkinTokens& tokens = skinTokens;
	const QColor border(tokens.border);
	const QColor accent(tokens.accent);
	const QColor textColor(tokens.text);
	const QColor muted(tokens.mutedText);
	const QColor dimmed = withAlpha(muted, 110);
	const QColor sunken(tokens.surfaceSunken);

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, false);

	painter.fillRect(rect(), QColor(tokens.surface));

	// ---- Header: panel designation + scan readout strip ----
	const QRect header = headerRect();
	painter.fillRect(header, QColor(tokens.cardHover));

	const int pad = s(10.0);
	const QRect lamp(header.left() + pad, header.center().y() - s(2.0), s(5.0), s(5.0));
	painter.fillRect(lamp, accent);
	painter.setFont(monoFont(7.5, true, 2.0));
	painter.setPen(muted);
	painter.drawText(QRect(lamp.right() + s(8.0), header.top(), header.width() / 2, header.height()),
		Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("INSERT"));

	// Scan readout: a sunken status cell, not a search box. Typing anywhere
	// in the panel writes into it.
	const int boxW = qMin(s(160.0), header.width() / 2);
	const QRect box(header.right() - pad - boxW,
		header.top() + (header.height() - s(18.0)) / 2, boxW, s(18.0));
	painter.fillRect(box, sunken);
	painter.setPen(QPen(query.isEmpty() ? border : accent, 1));
	painter.drawRect(box.adjusted(0, 0, -1, -1));
	const QFont scanFont = monoFont(8.0, false);
	const QFontMetrics scanMetrics(scanFont);
	painter.setFont(scanFont);
	int textX = box.left() + s(6.0);
	painter.setPen(accent);
	painter.drawText(QRect(textX, box.top(), box.width(), box.height()),
		Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral(">"));
	textX += scanMetrics.horizontalAdvance(QStringLiteral("> "));
	const int caretWidth = s(6.0);
	const int queryAvail = box.right() - s(6.0) - caretWidth - textX;
	const QString shownQuery = scanMetrics.elidedText(query, Qt::ElideLeft, qMax(0, queryAvail));
	painter.setPen(textColor);
	painter.drawText(QRect(textX, box.top(), qMax(0, queryAvail), box.height()),
		Qt::AlignVCenter | Qt::AlignLeft, shownQuery);
	textX += scanMetrics.horizontalAdvance(shownQuery) + 1;
	painter.fillRect(QRect(textX, box.top() + s(4.0), caretWidth, box.height() - s(8.0)), accent);
	if (query.isEmpty())
	{
		painter.setPen(dimmed);
		painter.drawText(box.adjusted(0, 0, -s(6.0), 0),
			Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("SCAN"));
	}

	painter.setPen(QPen(border, 1));
	painter.drawLine(header.left(), header.bottom(), header.right(), header.bottom());

	// ---- Bus rail (left column of category selects) ----
	const QRect rail = railRect();
	const QFont busFont = monoFont(7.5, true, 0.5);
	const QFont coordFont = monoFont(7.0, true);
	const QFontMetrics coordMetrics(coordFont);
	const int countW = coordMetrics.horizontalAdvance(QStringLiteral("88"));
	for (int b = 0; b < buses.size(); b++)
	{
		const QRect cell = busCellRect(b);
		const bool active = b == activeBus;
		const bool answering = busHasMatches(b);
		const bool hovered = b == hoverBus && answering && !active;

		if (active)
		{
			painter.fillRect(cell, withAlpha(accent, 48));
			painter.fillRect(QRect(cell.left(), cell.top(), s(3.0), cell.height()), accent);
		}
		else if (hovered)
		{
			// Pre-light alpha: values around 16 measured ~3.5% brightness delta
			// on the rendered board - below the perceptual threshold, so hover
			// appeared to highlight nothing. Engagement stays clearly above it
			// (fill + 3px band).
			painter.fillRect(cell, withAlpha(accent, 40));
		}
		painter.setPen(QPen(border, 1));
		painter.drawLine(cell.left(), cell.bottom(), cell.right(), cell.bottom());

		// Bus designation cell.
		const QRect letterBox(cell.left() + s(8.0), cell.center().y() - s(8.0), s(16.0), s(16.0));
		painter.fillRect(letterBox, sunken);
		painter.setPen(QPen(active ? accent : border, 1));
		painter.drawRect(letterBox.adjusted(0, 0, -1, -1));
		painter.setFont(coordFont);
		painter.setPen(!answering ? dimmed : (active ? accent : muted));
		painter.drawText(letterBox, Qt::AlignCenter, buses[b].letter);

		// Channel count: how many cells of this bus answer the scan.
		const int visibleCount = visibleRows(b).size();
		painter.setPen(!answering ? dimmed : muted);
		painter.drawText(QRect(cell.right() - s(8.0) - countW, cell.top(), countW, cell.height()),
			Qt::AlignVCenter | Qt::AlignRight, QString::number(visibleCount));

		// Bus caption.
		painter.setFont(busFont);
		const QFontMetrics busMetrics(busFont);
		const int labelX = letterBox.right() + s(6.0);
		const int labelAvail = cell.right() - s(8.0) - countW - s(4.0) - labelX;
		painter.setPen(!answering ? dimmed : (active ? textColor : muted));
		painter.drawText(QRect(labelX, cell.top(), qMax(0, labelAvail), cell.height()),
			Qt::AlignVCenter | Qt::AlignLeft,
			busMetrics.elidedText(buses[b].label, Qt::ElideRight, qMax(0, labelAvail)));
	}

	// ---- Entry column (the active bus's cells) ----
	const QRect entries = entriesRect();
	painter.fillRect(entries, QColor(tokens.card));

	// Faint column grid: the graph paper the cells sit on.
	painter.setPen(QPen(withAlpha(border, 50), 1));
	for (int x = entries.left() + s(Metrics::gridPitch); x < entries.right(); x += s(Metrics::gridPitch))
		painter.drawLine(x, entries.top(), x, entries.bottom());

	const QVector<int> rows = visibleRows(activeBus);
	const QFont nameFont = monoFont(8.5, false);
	const QFontMetrics nameMetrics(nameFont);
	const QFont noteFont = monoFont(7.5, false);
	const QFontMetrics noteMetrics(noteFont);
	for (int r = 0; r < rows.size(); r++)
	{
		const Cell& cell = buses[activeBus].cells[rows[r]];
		const QRect cellRect = entryCellRect(r);
		// The pointer engages a cell the way the arrow keys do (mouseMoveEvent),
		// so an entry cell has no pre-light of its own.
		const bool engaged = r == cursorRow;

		if (engaged)
			painter.fillRect(cellRect, withAlpha(accent, 56));
		painter.setPen(QPen(border, 1));
		painter.drawLine(cellRect.left(), cellRect.bottom(), cellRect.right(), cellRect.bottom());
		if (engaged)
		{
			painter.setPen(QPen(accent, 1));
			painter.drawRect(cellRect.adjusted(0, 0, -1, -1));
		}

		// Coordinate cell.
		const QRect coordBox(cellRect.left() + s(8.0), cellRect.center().y() - s(8.0), coordW, s(16.0));
		painter.fillRect(coordBox, sunken);
		painter.setPen(QPen(engaged ? accent : border, 1));
		painter.drawRect(coordBox.adjusted(0, 0, -1, -1));
		painter.setFont(coordFont);
		painter.setPen(engaged ? accent : muted);
		painter.drawText(coordBox, Qt::AlignCenter, cell.coordinate);

		// Template name in board mono.
		painter.setFont(nameFont);
		painter.setPen(textColor);
		const int nameX = coordBox.right() + s(8.0);
		const int nameAvail = cellRect.right() - s(8.0) - nameX;
		const QRect nameRect(nameX, cellRect.top(), qMax(0, nameAvail), cellRect.height());
		painter.drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft,
			nameMetrics.elidedText(cell.title, Qt::ElideRight, qMax(0, nameAvail)));

		// The board annotation: what the template does, printed at the
		// cell's right edge in the caption mono the bus rail and footer use,
		// muted ink. The name keeps the right of way; the annotation yields.
		const int noteSpace = nameAvail - nameMetrics.horizontalAdvance(cell.title) - s(12.0);
		if (!cell.note.isEmpty() && noteSpace > s(48.0))
		{
			painter.setFont(noteFont);
			painter.setPen(muted);
			painter.drawText(nameRect, Qt::AlignVCenter | Qt::AlignRight,
				noteMetrics.elidedText(cell.note, Qt::ElideRight, noteSpace));
		}
	}

	// A fruitless scan never blanks the board: the entry column posts the
	// NO SIGNAL notation where the cells would be.
	if (rows.isEmpty())
	{
		painter.setFont(monoFont(8.5, true, 2.0));
		painter.setPen(dimmed);
		painter.drawText(entries, Qt::AlignCenter, QStringLiteral("-- NO SIGNAL --"));
	}

	// Divider rule between rail and entry column.
	const int dividerX = rail.right() + 1;
	painter.setPen(QPen(border, 1));
	painter.drawLine(dividerX, bodyRect().top(), dividerX, bodyRect().bottom());

	// Patch trace: the engaged crosspoint is wired from its bus cell to the
	// cursor cell across the divider.
	if (activeBus >= 0 && cursorRow >= 0 && cursorRow < rows.size())
	{
		const int busY = busCellRect(activeBus).center().y();
		const int cursorY = entryCellRect(cursorRow).center().y();
		painter.fillRect(QRect(dividerX - s(6.0), busY, s(6.0), 2), accent);
		painter.fillRect(QRect(dividerX, qMin(busY, cursorY), 2, qAbs(cursorY - busY) + 2), accent);
		painter.fillRect(QRect(dividerX + 2, cursorY, s(6.0), 2), accent);
	}

	// ---- Footer: readout of the line the engaged coordinate inserts ----
	const QRect footer = footerRect();
	painter.fillRect(footer, sunken);
	painter.setPen(QPen(border, 1));
	painter.drawLine(footer.left(), footer.top(), footer.right(), footer.top());
	const QFont footFont = monoFont(7.5, false);
	const QFontMetrics footMetrics(footFont);
	painter.setFont(footFont);
	const Cell* engagedCell = cursorCell();
	const QString coordText = engagedCell != nullptr ? engagedCell->coordinate : QStringLiteral("--");
	const int coordTextW = footMetrics.horizontalAdvance(coordText);
	painter.setPen(engagedCell != nullptr ? accent : dimmed);
	painter.drawText(QRect(footer.right() - pad - coordTextW, footer.top(), coordTextW, footer.height()),
		Qt::AlignVCenter | Qt::AlignRight, coordText);
	const QString lineText = engagedCell != nullptr
		? QStringLiteral("> ") + engagedCell->line
		: QStringLiteral("> NO MATCH");
	const int lineAvail = footer.width() - 2 * pad - coordTextW - s(12.0);
	painter.setPen(muted);
	painter.drawText(QRect(footer.left() + pad, footer.top(), qMax(0, lineAvail), footer.height()),
		Qt::AlignVCenter | Qt::AlignLeft,
		footMetrics.elidedText(lineText, Qt::ElideRight, qMax(0, lineAvail)));

	// Outer 1px rule, square corners.
	painter.setPen(QPen(border, 1));
	painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

void MatrixFilterPickerView::keyPressEvent(QKeyEvent* event)
{
	switch (event->key())
	{
	case Qt::Key_Down:
		moveCursor(1);
		return;
	case Qt::Key_Up:
		moveCursor(-1);
		return;
	case Qt::Key_Right:
	case Qt::Key_PageDown:
		switchBus(1);
		return;
	case Qt::Key_Left:
	case Qt::Key_PageUp:
		switchBus(-1);
		return;
	case Qt::Key_Home:
		if (!visibleRows(activeBus).isEmpty())
		{
			cursorRow = 0;
			update();
		}
		return;
	case Qt::Key_End:
	{
		const int count = visibleRows(activeBus).size();
		if (count > 0)
		{
			cursorRow = count - 1;
			update();
		}
		return;
	}
	case Qt::Key_Return:
	case Qt::Key_Enter:
		chooseCursor();
		return;
	case Qt::Key_Backspace:
		if (!query.isEmpty())
		{
			query.chop(1);
			applyQuery();
			update();
		}
		return;
	default:
		break;
	}

	// Printable input writes into the scan readout. Esc is deliberately not
	// handled: the popup host owns dismissal.
	const QString input = event->text();
	if (!input.isEmpty() && input.at(0).isPrint()
		&& !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
	{
		query += input;
		applyQuery();
		update();
		return;
	}
	FilterPickerView::keyPressEvent(event);
}

void MatrixFilterPickerView::mouseMoveEvent(QMouseEvent* event)
{
	const QPoint pos = event->pos();
	int newHoverBus = -1;
	if (railRect().contains(pos))
	{
		const int b = (pos.y() - railRect().top()) / qMax(1, cellH);
		if (b >= 0 && b < buses.size())
			newHoverBus = b;
	}
	else if (entriesRect().contains(pos) && event->globalPosition() != lastPointer)
	{
		// The pointer engages the entry cell under it, the same cursor the
		// arrow keys move, so the board shows one crosspoint Return will
		// patch. Only a pointer that really moved takes it.
		const int r = (pos.y() - entriesRect().top()) / qMax(1, cellH);
		if (r >= 0 && r < visibleRows(activeBus).size() && r != cursorRow)
		{
			cursorRow = r;
			update();
		}
	}
	lastPointer = event->globalPosition();
	if (newHoverBus != hoverBus)
	{
		hoverBus = newHoverBus;
		update();
	}
	FilterPickerView::mouseMoveEvent(event);
}

void MatrixFilterPickerView::mousePressEvent(QMouseEvent* event)
{
	pressedBus = -1;
	pressedRow = -1;
	if (event->button() == Qt::LeftButton)
	{
		// A finger's press is not yet a choice: a finger that rests and then
		// scrolls the board has pressed too, and the shell's scroller then
		// sends the release far away (PhoneScroll). The finger acts where it
		// lifts.
		const bool phone = PhoneLayout::active();
		const QPoint pos = event->pos();
		if (railRect().contains(pos))
		{
			const int b = (pos.y() - railRect().top()) / qMax(1, cellH);
			if (b >= 0 && b < buses.size() && busHasMatches(b) && b != activeBus)
			{
				if (phone)
				{
					pressedBus = b;
					return;
				}
				activeBus = b;
				cursorRow = 0;
				update();
			}
			return;
		}
		if (entriesRect().contains(pos))
		{
			const int r = (pos.y() - entriesRect().top()) / qMax(1, cellH);
			const QVector<int> rows = visibleRows(activeBus);
			if (r >= 0 && r < rows.size())
			{
				cursorRow = r;
				if (phone)
				{
					pressedRow = r;
					update();
					return;
				}
				// Dropdown semantics: engaging a crosspoint inserts.
				emit entryChosen(buses[activeBus].cells[rows[r]].entryIndex);
			}
			return;
		}
	}
	FilterPickerView::mousePressEvent(event);
}

void MatrixFilterPickerView::mouseReleaseEvent(QMouseEvent* event)
{
	const int bus = pressedBus;
	const int row = pressedRow;
	pressedBus = -1;
	pressedRow = -1;
	if (event->button() != Qt::LeftButton || (bus < 0 && row < 0))
	{
		FilterPickerView::mouseReleaseEvent(event);
		return;
	}
	const QPoint pos = event->pos();
	if (bus >= 0 && railRect().contains(pos) && (pos.y() - railRect().top()) / qMax(1, cellH) == bus)
	{
		activeBus = bus;
		cursorRow = 0;
		update();
		return;
	}
	if (row >= 0 && entriesRect().contains(pos) && (pos.y() - entriesRect().top()) / qMax(1, cellH) == row)
	{
		const QVector<int> rows = visibleRows(activeBus);
		if (row < rows.size())
			emit entryChosen(buses[activeBus].cells[rows[row]].entryIndex);
	}
}

void MatrixFilterPickerView::leaveEvent(QEvent* event)
{
	if (hoverBus != -1)
	{
		hoverBus = -1;
		update();
	}
	FilterPickerView::leaveEvent(event);
}
