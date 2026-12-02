/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ImportFileSystem.h"
#include <QFile>
#include <QFileInfo>
#include <dirent.h>

namespace EqAPO::Import
{
bool isReparsePoint(const QString& path)
{
	return QFileInfo(path).isSymLink();
}

bool canListDirectory(const QString& path)
{
	DIR* directory = opendir(QFile::encodeName(path).constData());
	if (directory == nullptr)
		return false;
	closedir(directory);
	return true;
}
}
