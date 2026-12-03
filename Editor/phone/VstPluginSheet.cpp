/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstPluginSheet.h"

#include <memory>

#include <QCoreApplication>
#include <QFileDialog>
#include <QLabel>
#include <QPointer>
#include <QTimer>

#include "BottomSheet.h"
#include "PhoneMessage.h"
#include "PhoneStyle.h"
#include "Editor/SkinManager.h"
#include "Editor/widgets/cards/VstPluginLibrary.h"

namespace
{
QString text(const char* source)
{
	return QCoreApplication::translate("VstPluginSheet", source);
}

// What the sheet keeps between rebuilds of its list.
struct PluginSheetState
{
	QPointer<BottomSheet> sheet;
	QPointer<VstPluginLibrary> library;
	QPointer<QWidget> parent;
	QString currentPath;
	std::function<void(const QString&)> chosen;
	QString error;
	bool busyShown = false;
};

void rebuild(const std::shared_ptr<PluginSheetState>& state)
{
	BottomSheet* sheet = state->sheet;
	VstPluginLibrary* library = state->library;
	if (sheet == nullptr || library == nullptr)
		return;
	sheet->clearRows();
	const SkinTokens& tokens = SkinManager::instance()->tokens();
	// A failed import says why inside the sheet, until the next action.
	if (!state->error.isEmpty())
	{
		QLabel* error = sheet->addNote(state->error);
		error->setObjectName(QStringLiteral("VstPluginError"));
		QPalette palette = error->palette();
		palette.setColor(QPalette::WindowText, QColor(tokens.danger));
		error->setPalette(palette);
		error->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(tokens.danger));
	}
	const QList<VstPluginLibrary::Entry> entries = library->entries();
	if (entries.isEmpty())
		sheet->addNote(text("There are no plug-ins yet. A VST plug-in can be imported from the phone's storage."));
	const QColor ink(tokens.text);
	for (const VstPluginLibrary::Entry& entry : entries)
	{
		const QString path = entry.path;
		SheetRow* row = sheet->addRow(entry.name, [state, path]() {
			state->error.clear();
			if (state->chosen)
				state->chosen(path);
		}, SheetRow::Trailing::Check, path == state->currentPath);
		row->setDetail(entry.vst3 ? QStringLiteral("VST3") : QStringLiteral("VST2"));
		const QAbstractButton* remove = row->addTrailingButton(
			PhoneStyle::icon(QStringLiteral(":/icons/modern/trash.svg"), ink, 18),
			text("Remove %1").arg(entry.name));
		const QString name = entry.name;
		QObject::connect(remove, &QAbstractButton::clicked, sheet, [state, path, name]() {
			state->error.clear();
			if (state->parent == nullptr || state->library == nullptr)
				return;
			if (PhoneMessage::ask(state->parent, text("Remove plug-in"),
				text("Remove %1 from this phone?").arg(name), QString(),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
				state->library->remove(path);
			rebuild(state);
		});
	}
	const bool busy = library->busy();
	state->busyShown = busy;
	SheetRow* import = sheet->addCheckedAction(busy ? text("Importing…") : text("Import…"), [state]() {
		if (state->library == nullptr || state->library->busy())
			return false;
		state->error.clear();
		const QUrl source = QFileDialog::getOpenFileUrl(state->parent, text("Import plug-in"));
		if (!source.isEmpty() && state->library != nullptr)
			state->library->importFrom(source);
		rebuild(state);
		return false;
	});
	import->setObjectName(QStringLiteral("VstPluginImport"));
	import->setEnabled(!busy);
	sheet->refit();
}
}

void openVstPluginSheet(QWidget* parent, VstPluginLibrary* library, const QString& currentPath,
	std::function<void(const QString&)> chosen)
{
	if (parent == nullptr || parent->window() == nullptr || library == nullptr)
		return;
	auto state = std::make_shared<PluginSheetState>();
	auto* sheet = new BottomSheet(parent->window());
	sheet->setObjectName(QStringLiteral("VstPluginSheet"));
	sheet->setTitle(text("Plug-ins"));
	state->sheet = sheet;
	state->library = library;
	state->parent = parent;
	state->currentPath = currentPath;
	state->chosen = std::move(chosen);

	QObject::connect(library, &VstPluginLibrary::changed, sheet, [state]() { rebuild(state); });
	QObject::connect(library, &VstPluginLibrary::imported, sheet, [state](const QString& path) {
		state->error.clear();
		if (state->chosen)
			state->chosen(path);
		if (state->sheet != nullptr)
			state->sheet->dismiss();
	});
	QObject::connect(library, &VstPluginLibrary::failed, sheet, [state](const QString& message) {
		state->error = message;
		rebuild(state);
	});
	// busy() has no signal; the Import row follows it while the sheet is open.
	auto* busyPoll = new QTimer(sheet);
	busyPoll->setInterval(300);
	QObject::connect(busyPoll, &QTimer::timeout, sheet, [state]() {
		if (state->library != nullptr && state->library->busy() != state->busyShown)
			rebuild(state);
	});
	busyPoll->start();
	rebuild(state);
	sheet->open();
}
