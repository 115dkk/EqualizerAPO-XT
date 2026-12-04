/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstPluginSheet.h"

#include <cmath>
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
using Activity = VstPluginLibrary::Activity;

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
	// The activity the list was built for; the list changes with it.
	Activity shownActivity = Activity::Idle;
	// The unpacking row, updated in place while the counters move.
	QPointer<SheetProgress> progress;
	// The import waiting for consent has been asked about; cleared once the
	// library leaves AwaitingConsent, so a later import asks again.
	bool consentAsked = false;
};

// A row's detail: the format, and the kind for a plug-in that is not built
// for Android (saying Android on every row of an Android app tells nothing).
QString detailFor(const VstPluginLibrary::Entry& entry)
{
	const QString format = entry.vst3 ? QStringLiteral("VST3") : QStringLiteral("VST2");
	switch (entry.kind)
	{
	case VstPluginLibrary::Kind::Linux:
		return format + QStringLiteral(" · Linux");
	case VstPluginLibrary::Kind::Windows:
		return format + QStringLiteral(" · Windows");
	case VstPluginLibrary::Kind::Android:
		break;
	}
	return format;
}

void showProgress(const std::shared_ptr<PluginSheetState>& state)
{
	if (state->progress == nullptr || state->library == nullptr)
		return;
	const VstPluginLibrary::Progress progress = state->library->progress();
	if (progress.total <= 0)
	{
		state->progress->setProgress(-1.0, QString());
		return;
	}
	const double fraction = qBound(0.0, double(progress.done) / double(progress.total), 1.0);
	// Floored: the row never says 100% before the unpacking has ended.
	const int percent = int(std::floor(fraction * 100.0));
	state->progress->setProgress(fraction, text("%1%").arg(percent));
}

void rebuild(const std::shared_ptr<PluginSheetState>& state)
{
	BottomSheet* sheet = state->sheet;
	VstPluginLibrary* library = state->library;
	if (sheet == nullptr || library == nullptr)
		return;
	sheet->clearRows();
	state->progress = nullptr;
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
		row->setDetail(detailFor(entry));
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
	const Activity activity = library->progress().activity;
	state->shownActivity = activity;
	// The runtime's unpacking, only while it runs; the Import row under it
	// waits for it.
	if (activity == Activity::Unpacking)
	{
		state->progress = sheet->addProgress(text("Unpacking the plug-in runtime…"));
		showProgress(state);
	}
	const bool importing = activity == Activity::Copying || activity == Activity::AwaitingConsent;
	SheetRow* import = sheet->addCheckedAction(importing ? text("Importing…") : text("Import…"), [state]() {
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
	import->setEnabled(activity == Activity::Idle);
	sheet->refit();
}

// The runtime is unpacked into the phone's storage once, about 427 MB: the
// person agrees before that storage is taken.
void askConsent(const std::shared_ptr<PluginSheetState>& state)
{
	if (state->library == nullptr || state->parent == nullptr
		|| state->library->progress().activity != Activity::AwaitingConsent)
	{
		state->consentAsked = false;
		return;
	}
	const qint64 total = state->library->progress().total;
	// Counted as the phone's own storage screen counts: decimal megabytes,
	// rounded up.
	const QString sentence = total > 0
		? text("Linux and Windows plug-ins need a runtime that takes about %1 MB of this phone's storage. "
			"It is unpacked once.").arg((total + 999999) / 1000000)
		: text("Linux and Windows plug-ins need a runtime that is unpacked into this phone's storage once.");
	const QMessageBox::StandardButton answer = PhoneMessage::ask(state->parent, text("Plug-in runtime"), sentence,
		text("Unpack it now?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	// The answer applies only to the import it was asked for.
	if (state->library == nullptr || state->library->progress().activity != Activity::AwaitingConsent)
		return;
	if (answer == QMessageBox::Yes)
		state->library->unpackRuntime();
	else
		state->library->cancelImport();
}

void followProgress(const std::shared_ptr<PluginSheetState>& state)
{
	if (state->library == nullptr || state->sheet == nullptr)
		return;
	const Activity activity = state->library->progress().activity;
	if (activity != state->shownActivity)
		rebuild(state);
	else
		showProgress(state);
	if (activity != Activity::AwaitingConsent)
	{
		state->consentAsked = false;
		return;
	}
	if (state->consentAsked)
		return;
	state->consentAsked = true;
	// Asked from the event loop, not from inside the library's signal: the
	// message runs a loop of its own until it is answered.
	QTimer::singleShot(0, state->sheet, [state]() { askConsent(state); });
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
	QObject::connect(library, &VstPluginLibrary::progressChanged, sheet, [state]() { followProgress(state); });
	rebuild(state);
	sheet->open();
	// An unpacking that runs on from an earlier sheet shows at once; an import
	// that waits for an answer asks it now.
	followProgress(state);
}
