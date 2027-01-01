/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "QtAppBootstrap.h"
#include "Editor/SkinManager.h"
#include "Editor/helpers/GUIHelper.h"
#include "services/settings/EditorSettings.h"

void QtAppBootstrap::startEditor(QCoreApplication& app, const QSettings& settings, bool legacy,
	QTranslator& qtTranslator, QTranslator& editorTranslator)
{
	if (legacy)
		SkinManager::instance()->applyHeritage();
	else
	{
		const auto choice = EditorSettings::readSkinChoice(settings, GUIHelper::isSystemDarkMode());
		SkinManager::instance()->applySkin(choice.id, choice.dark);
	}
	applyUserLocale();
	installTranslators(app, QStringLiteral("Editor"), qtTranslator, editorTranslator);
}
