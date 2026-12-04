/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include "FileReferenceController.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>

#define WIN32_LEAN_AND_MEAN
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"
#include "Editor/helpers/GUIHelper.h"
#include "Editor/import/ConfigDependencyScanner.h"
#include "Editor/import/ImportDialog.h"
#include "Editor/import/ImportExecutor.h"
#include "services/security/AudioEngineAccess.h"

namespace
{
// The existing-file dialog every reference chooser opens. skinned dresses it
// in the active skin; the frozen legacy rows keep the stock dialog.
QString runExistingFileDialog(QWidget* parent, const QString& title, const QString& initialPath,
	const QString& nameFilter, const QString& selectedFile, bool selectVst3Bundles, bool skinned)
{
	QFileDialog dialog(parent, title, initialPath, nameFilter);
	dialog.setFileMode(QFileDialog::ExistingFile);
	dialog.setNameFilter(nameFilter);
	if (skinned)
		GUIHelper::prepareFileDialog(dialog);
	if (selectVst3Bundles)
		GUIHelper::enableVst3BundleSelection(dialog);
	if (!selectedFile.isEmpty())
		dialog.selectFile(selectedFile);
	if (dialog.exec() != QDialog::Accepted)
		return {};
	const QString selected = dialog.selectedFiles().first();
	return selectVst3Bundles ? GUIHelper::vst3BundleForInnerBinary(selected) : selected;
}
}

QString FileReferenceController::chooseExistingFile(QWidget* parent,
	const QString& title, const QString& initialPath,
	const QString& nameFilter, const QString& referenceBaseDirectory,
	const QString& selectedFile, bool selectVst3Bundles)
{
	const QString selected = runExistingFileDialog(parent, title, initialPath, nameFilter,
		selectedFile, selectVst3Bundles, /*skinned=*/ true);
	if (selected.isEmpty())
		return {};

	adoptChosenFile(selected, referenceBaseDirectory);
	return selected;
}

void FileReferenceController::chooseFile(QWidget* parent, const QString& title, const QString& nameFilter)
{
	if (!configPathSource)
		return;

	const QString configPath = configPathSource();
	const QString currentAbsolute = resolvedAbsolutePath();
	QFileInfo startInfo(currentAbsolute.isEmpty() ? configPath : currentAbsolute);

	const QString selected = chooseExistingFile(
		parent, title, startInfo.absolutePath(), nameFilter,
		QFileInfo(configPath).absolutePath(),
		written.isEmpty() ? QString() : startInfo.fileName());
	if (!selected.isEmpty() && onCommitted)
		onCommitted();
}

void FileReferenceController::importIntoConfigDirectory(QWidget* parent)
{
	if (!configPathSource)
		return;

	setResolvedPath(resolvedAbsolutePath());
	if (!importIntoConfig(parent, configPathSource()))
		return;
	if (onCommitted)
		onCommitted();
}

QString FileReferenceController::chooseVstLibrary(QWidget* parent, const QString& title,
	const QString& nameFilter, const QString& writtenPath, const QString& pluginsDirectory, bool skinned)
{
	const QDir pluginsDir(pluginsDirectory);

	QSettings settings = EditorSettingsStore::openStore();
	QString lastDir = settings.value(QLatin1String(EditorSettings::Keys::VstLastDir), "").toString();
	if (lastDir == "")
		lastDir = pluginsDir.absolutePath();

	QFileInfo fileInfo(lastDir);
	if (!writtenPath.isEmpty())
		fileInfo.setFile(pluginsDir, writtenPath);

	const QString selected = runExistingFileDialog(parent, title, fileInfo.absoluteFilePath(), nameFilter,
		writtenPath.isEmpty() ? QString() : fileInfo.fileName(), /*selectVst3Bundles=*/ true, skinned);
	if (!selected.isEmpty())
		settings.setValue(QLatin1String(EditorSettings::Keys::VstLastDir),
			QDir::toNativeSeparators(QFileInfo(selected).absolutePath()));
	return selected;
}

bool FileReferenceController::importIntoConfig(
	QWidget* parent, const QString& configPath, bool pluginLibrary)
{
	placedByLastImport.clear();
	if (resolved.isEmpty() || !QFileInfo::exists(resolved))
		return false;
	// The copy goes into the configuration root when the line's own file
	// lies outside it (importDirectory), so the folder the reference is
	// written from and the folder the copy lands in can differ.
	const QString lineDir = configPath.isEmpty() ? QString() : QFileInfo(configPath).absolutePath();
	const QString configDir = importDirectory(configPath, configRoot());
	if (configDir.isEmpty())
		return false;
	EqAPO::Import::ImportManifest manifest = pluginLibrary
		? EqAPO::Import::ConfigDependencyScanner::scanPluginLibrary(resolved, configPath)
		: EqAPO::Import::ConfigDependencyScanner::scan(resolved, configDir);
	if (manifest.items.isEmpty())
	{
		QMessageBox::warning(parent,
			QCoreApplication::translate("FileReferenceController", "Import"),
			QCoreApplication::translate("FileReferenceController", "Nothing to import: %1")
				.arg(manifest.warnings.join('\n')));
		return false;
	}
	EqAPO::Import::ImportDialog dialog(manifest, configDir, parent);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	EqAPO::Import::ExecutionResult result = EqAPO::Import::ImportExecutor::execute(
		manifest, configDir, EqAPO::Import::Disposition::KeepSources);
#ifdef Q_OS_WIN
	if (result.success && result.filesAlreadyInPlace > 0)
	{
		for (const QString& destination : result.alreadyInPlace)
		{
			if (AudioEngineAccess::grantOwnedFileReadAccess(
					QDir::toNativeSeparators(destination).toStdWString()) != AudioEngineAccess::Grant::Applied)
			{
				result.success = false;
				result.errors.append(QCoreApplication::translate("FileReferenceController",
					"Could not grant audio service access to %1.").arg(destination));
			}
		}
	}
#endif
	if (!result.success)
	{
		QMessageBox::warning(parent,
			QCoreApplication::translate("FileReferenceController", "Import"),
			QCoreApplication::translate("FileReferenceController", "Some files could not be copied:\n%1")
				.arg(result.errors.join('\n')));
		return false;
	}
	placedByLastImport = result.placed;
	// Inside the root this is manifest.rootDest, relative to the line's
	// folder, as before; from a file outside it the copy is reached by the
	// rule a chosen file is written with.
	const QString destination = QDir::cleanPath(QDir(configDir).absoluteFilePath(manifest.rootDest));
	written = lineDir.isEmpty()
		? QDir::toNativeSeparators(destination)
		: displayPathForBaseDirectory(lineDir, destination);
	resolveAgainstConfig(configPath);
	return true;
}
