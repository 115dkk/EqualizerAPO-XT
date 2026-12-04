/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "OpenDocument.h"

#include <QDir>
#include <QFileInfo>

#include <utility>

DocumentState::DocumentState(QString title, QString path)
	: titleText(std::move(title)), filePath(std::move(path))
{
}

const QString& DocumentState::title() const
{
	return titleText;
}

const QString& DocumentState::path() const
{
	return filePath;
}

bool DocumentState::dirty() const
{
	return unsaved;
}

QString DocumentState::tabText() const
{
	return unsaved ? titleText + QLatin1Char('*') : titleText;
}

void DocumentState::setDirty(bool dirty)
{
	unsaved = dirty;
}

bool DocumentState::edited(bool instantMode, bool hasFile)
{
	if (instantMode && hasFile)
		return true;
	unsaved = true;
	return false;
}

void DocumentState::savedAs(QString newTitle, QString newPath)
{
	titleText = std::move(newTitle);
	filePath = std::move(newPath);
	unsaved = false;
}

void DocumentState::movedTo(QString newTitle, QString newPath)
{
	titleText = std::move(newTitle);
	filePath = std::move(newPath);
}

QString DocumentSaveCore::targetPath(const DocumentState& document, DocumentSaveReason reason,
	const QString& newPath)
{
	return reason == DocumentSaveReason::NewPath ? newPath : document.path();
}

DocumentSaveTransition DocumentSaveCore::transition(const DocumentState& document,
	DocumentSaveReason reason, const QString& newPath, const DocumentWriteResult& writeResult)
{
	DocumentSaveTransition result;
	result.title = document.title();
	result.path = document.path();
	result.dirty = document.dirty();
	result.errorMessage = writeResult.errorMessage;

	if (!writeResult.opened)
		result.failure = DocumentSaveFailure::WriteError;

	if (result.failure != DocumentSaveFailure::None)
	{
		// Instant mode normally leaves a tab clean while its debounce waits. A
		// failed write has to put the close prompt back; explicit saves preserve
		// the dirty state they were called with.
		if (reason == DocumentSaveReason::InstantModeFlush)
			result.dirty = true;
		return result;
	}

	result.restartAnalysis = true;
	switch (reason)
	{
	case DocumentSaveReason::CurrentPath:
		result.dirty = false;
		break;
	case DocumentSaveReason::NewPath:
	{
		const QFileInfo fileInfo(newPath);
		result.title = fileInfo.fileName();
		result.path = QDir::toNativeSeparators(fileInfo.absoluteFilePath());
		result.dirty = false;
		break;
	}
	case DocumentSaveReason::InstantModeFlush:
		// The write covers the whole document, so a dirty flag left by an
		// earlier failed instant save is cleared: the file now matches, and the
		// close prompt would ask about nothing (audit #467 TD-44).
		result.dirty = false;
		break;
	}
	return result;
}

void RecentFiles::remember(QStringList& recentFiles, const QString& path)
{
	// A document that was never saved (a closed "Unsaved" tab) has no file
	// to reopen.
	if (path.isEmpty())
		return;
	recentFiles.removeAll(path);
	recentFiles.prepend(path);
	if (recentFiles.size() > 10)
		recentFiles.removeLast();
}

bool DocumentPaths::sameFile(const QString& left, const QString& right)
{
	if (left.isEmpty() || right.isEmpty())
		return false;
	// Windows document identity ignores case and separator spelling. Cleaning
	// also removes redundant and trailing separators (audit #566 TD-102).
	const QString cleanLeft = QDir::cleanPath(QDir::fromNativeSeparators(left));
	const QString cleanRight = QDir::cleanPath(QDir::fromNativeSeparators(right));
#ifdef Q_OS_WIN
	return QString::compare(cleanLeft, cleanRight, Qt::CaseInsensitive) == 0;
#else
	return cleanLeft == cleanRight;
#endif
}

int DocumentPaths::findOpenDocument(const QStringList& openPaths, const QString& path)
{
	int found = -1;
	for (int i = 0; i < openPaths.size(); ++i)
	{
		if (sameFile(openPaths[i], path))
			found = i;
	}
	return found;
}

OpenDocument::OpenDocument(QWidget* page, FilterTable* table, DocumentState state)
	: page(page), table(table), state(std::move(state))
{
	saveTimer.setSingleShot(true);
}

QStringList DocumentPaths::followImport(const QStringList& openPaths,
	const QVector<EqAPO::Import::PlacedFile>& placed)
{
	QStringList targets;
	targets.reserve(openPaths.size());
	QStringList occupied = openPaths;
	for (const QString& path : openPaths)
	{
		QString target;
		for (const EqAPO::Import::PlacedFile& file : placed)
		{
			if (!sameFile(path, file.source))
				continue;
			// A file that was already in place has nowhere else to go.
			if (!sameFile(file.source, file.destination) && findOpenDocument(occupied, file.destination) < 0)
			{
				target = QDir::toNativeSeparators(QDir::cleanPath(file.destination));
				occupied.append(target);
			}
			break;
		}
		targets.append(target);
	}
	return targets;
}

QStringList DocumentPaths::stackOverHome(const QStringList& openPaths, const QString& homePath, bool homeExists)
{
	QStringList stack;
	if (homeExists)
		stack.append(homePath);
	for (const QString& path : openPaths)
	{
		if (!sameFile(path, homePath) && findOpenDocument(stack, path) < 0)
			stack.append(path);
	}
	return stack;
}
