/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "MainWindow.h"
#include "ui_MainWindow.h"
#include <QAction>
#include <QMenu>
#include <QSet>

void MainWindow::removeWindowsActions()
{
	QSet<QMenu*> menus;
	for (QAction* action : {ui->actionApoSettings, ui->actionAutomaticUpdates,
		ui->actionRestartAudioService, ui->actionCheckForUpdates, ui->actionOpenBenchmark,
		ui->actionIgnoreConvolutionSilence, ui->actionParallelConvolution,
		ui->actionManageProcessorMinimum, ui->actionEfficiencyCoreProcessing,
		ui->actionReloadCrashedPlugins})
	{
		for (QObject* object : action->associatedObjects())
		{
			if (auto* widget = qobject_cast<QWidget*>(object))
				widget->removeAction(action);
			if (auto* menu = qobject_cast<QMenu*>(object))
				menus.insert(menu);
		}
		action->setEnabled(false);
		action->setVisible(false);
	}
	for (QMenu* menu : menus)
	{
		while (!menu->actions().isEmpty() && menu->actions().first()->isSeparator())
			menu->removeAction(menu->actions().first());
		while (!menu->actions().isEmpty() && menu->actions().last()->isSeparator())
			menu->removeAction(menu->actions().last());
		// A submenu that held only Windows actions would open empty.
		if (menu->actions().isEmpty())
			menu->menuAction()->setVisible(false);
	}
}

void MainWindow::startSkinSwitchStorm()
{
	// The Windows diagnostic probe is not part of the Android application.
}
