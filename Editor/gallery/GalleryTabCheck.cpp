/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/gallery/GalleryTabCheck.h"

#include <QApplication>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QWidget>
#include <QtMath>

#include <utility>

#include "Editor/widgets/DocumentTabWidget.h"

namespace
{
QImage grabImage(QWidget* widget, qreal* ratio = nullptr)
{
	const QPixmap pixmap = widget->grab();
	if (ratio != nullptr)
		*ratio = pixmap.devicePixelRatio();
	return pixmap.toImage().convertToFormat(QImage::Format_RGB32);
}

// A logical rect as the device pixels it covers.
QRect toDevice(const QRect& rect, qreal ratio)
{
	const QPoint topLeft(qFloor(rect.left() * ratio), qFloor(rect.top() * ratio));
	const QPoint bottomRight(qCeil((rect.right() + 1) * ratio) - 1, qCeil((rect.bottom() + 1) * ratio) - 1);
	return QRect(topLeft, bottomRight);
}

QRect changedBounds(const QImage& before, const QImage& after)
{
	QRect bounds;
	for (int y = 0; y < before.height(); y++)
	{
		for (int x = 0; x < before.width(); x++)
		{
			if (before.pixel(x, y) != after.pixel(x, y))
				bounds |= QRect(x, y, 1, 1);
		}
	}
	return bounds;
}

// Where the tab bar paints, with its close buttons hidden, measured against
// an empty bar of the same skin.
class TabPaint
{
public:
	TabPaint(const QImage& bareImage, const QImage& emptyImage)
		: bare(bareImage), empty(emptyImage)
	{
	}

	bool at(int x, int y) const
	{
		return bare.pixel(x, y) != empty.pixel(x, y);
	}

private:
	const QImage& bare;
	const QImage& empty;
};

struct Breach
{
	QPoint at;
	const char* what = nullptr;
};

// The first changed pixel outside the tab or on or beyond an edge the tab
// paints over the changed span, or none.
Breach findBreach(const QImage& rest, const QImage& hover, const TabPaint& paint, const QRect& tab,
	const QRect& changed)
{
	for (int y = changed.top(); y <= changed.bottom(); y++)
	{
		int right = -1;
		for (int x = tab.right(); x >= changed.left() && right < 0; x--)
		{
			if (paint.at(x, y))
				right = x;
		}
		for (int x = changed.left(); x <= changed.right(); x++)
		{
			if (rest.pixel(x, y) == hover.pixel(x, y))
				continue;
			if (!tab.contains(x, y))
				return { QPoint(x, y), "outside the tab's rect" };
			if (right >= 0 && x >= right)
				return { QPoint(x, y), "on or right of the tab's right edge" };
			int top = -1;
			for (int edgeY = tab.top(); edgeY <= changed.bottom() && top < 0; edgeY++)
			{
				if (paint.at(x, edgeY))
					top = edgeY;
			}
			if (top >= 0 && y <= top)
				return { QPoint(x, y), "on or above the tab's top edge" };
			int bottom = -1;
			for (int edgeY = tab.bottom(); edgeY >= changed.top() && bottom < 0; edgeY--)
			{
				if (paint.at(x, edgeY))
					bottom = edgeY;
			}
			if (bottom >= 0 && y >= bottom)
				return { QPoint(x, y), "on or below the tab's bottom edge" };
		}
	}
	return {};
}
}

namespace SkinGalleryDetail
{
QTabWidget* buildDocumentTabsReplica(QWidget* parent)
{
	DocumentTabWidget* tabs = new DocumentTabWidget(parent);
	tabs->setObjectName(QStringLiteral("MainTabWidget"));
	tabs->setDocumentMode(true);
	// Before the first tab, as MainWindow.ui does: DocumentTabBar swaps in
	// its own close button when a tab is inserted.
	tabs->setTabsClosable(true);
	tabs->setMovable(true);
	tabs->addTab(new QWidget(tabs), QStringLiteral("config.txt"));
	tabs->addTab(new QWidget(tabs), QStringLiteral("headphones.txt"));
	tabs->addTab(new QWidget(tabs), QStringLiteral("room.txt"));
	tabs->setCurrentIndex(0);
	return tabs;
}

int checkTabCloseInsideTabs(QTabWidget* tabs, const char* scope, const QString& name)
{
	QApplication::processEvents();
	QTabBar* bar = tabs->tabBar();
	const QTabBar::ButtonPosition side = static_cast<QTabBar::ButtonPosition>(
		bar->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr, bar));
	QList<QWidget*> buttons;
	for (int index = 0; index < bar->count(); index++)
		buttons.append(bar->tabButton(index, side));

	// In the same parent, so the same style sheet rules reach it.
	QTabBar emptyBar(tabs);
	emptyBar.setDocumentMode(bar->documentMode());
	emptyBar.setGeometry(bar->geometry());
	emptyBar.show();
	emptyBar.lower();
	const QImage empty = grabImage(&emptyBar);

	for (QWidget* button : std::as_const(buttons))
	{
		if (button != nullptr)
			button->hide();
	}
	qreal ratio = 1.0;
	const QImage bare = grabImage(bar, &ratio);
	for (QWidget* button : std::as_const(buttons))
	{
		if (button != nullptr)
			button->show();
	}
	if (bare.size() != empty.size())
	{
		qWarning("%s: %s empty tab bar grabbed at %dx%d, the tab bar at %dx%d", scope, qPrintable(name),
			empty.width(), empty.height(), bare.width(), bare.height());
		return 1;
	}
	const TabPaint paint(bare, empty);

	int failures = 0;
	for (int index = 0; index < bar->count(); index++)
	{
		QWidget* button = buttons.value(index);
		if (button == nullptr)
		{
			qWarning("%s: %s tab %d has no close button", scope, qPrintable(name), index);
			failures++;
			continue;
		}
		const QImage rest = grabImage(bar);
		button->setAttribute(Qt::WA_UnderMouse, true);
		const QImage hover = grabImage(bar);
		button->setAttribute(Qt::WA_UnderMouse, false);
		const QRect changed = changedBounds(rest, hover);
		const QRect tab = toDevice(bar->tabRect(index), ratio) & rest.rect();
		if (changed.isEmpty())
		{
			qWarning("%s: %s tab %d: hovering its close button changed no pixel", scope, qPrintable(name), index);
			failures++;
			continue;
		}
		const Breach breach = findBreach(rest, hover, paint, tab, changed);
		if (breach.what != nullptr)
		{
			qWarning("%s: %s tab %d: the close button's hover reaches (%d,%d), %s "
					 "(tab x %d..%d y %d..%d, hover x %d..%d y %d..%d, device pixels at %.2gx)",
				scope, qPrintable(name), index, breach.at.x(), breach.at.y(), breach.what, tab.left(), tab.right(),
				tab.top(), tab.bottom(), changed.left(), changed.right(), changed.top(), changed.bottom(), ratio);
			failures++;
		}
	}
	return failures;
}
}
