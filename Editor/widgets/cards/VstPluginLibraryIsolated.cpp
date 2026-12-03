/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstPluginLibrary.h"
#include "vst/isolated/PluginFolder.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QMetaType>
#include <QPointer>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QThread>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace
{
using namespace eapo::vst::isolated;

struct LibraryResult
{
	InstallProblem problem = InstallProblem::None;
	QString importedPath;
	QList<VstPluginLibrary::Entry> entries;
};
}

Q_DECLARE_METATYPE(LibraryResult)

namespace
{
bool interrupted()
{
	return QThread::currentThread()->isInterruptionRequested();
}

QList<VstPluginLibrary::Entry> listEntries(const PluginFolder& folder)
{
	QList<VstPluginLibrary::Entry> result;
	for (const auto& entry : folder.entries())
		result.append({QString::fromUtf8(entry.name), QString::fromUtf8(entry.path), entry.vst3});
	return result;
}

std::optional<InstallResult> importFile(PluginFolder& folder, const QUrl& url)
{
	if (interrupted())
		return std::nullopt;
	if (!url.isLocalFile() && url.scheme() != QStringLiteral("content"))
		return InstallResult{InstallProblem::Unreadable, {}};
	// Qt 6.12's AndroidContentFileEngine accepts the encoded content URI.
	// QFileInfo::fileName requests BaseName, which the engine obtains from
	// DocumentFile::getName (OpenableColumns.DISPLAY_NAME), not the URI leaf.
	QFile source(url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::FullyEncoded));
	if (!source.open(QIODevice::ReadOnly))
		return InstallResult{InstallProblem::Unreadable, {}};
	if (interrupted())
		return std::nullopt;
	const QString displayName = QFileInfo(source).fileName();
	if (interrupted())
		return std::nullopt;
	const QString staging = QString::fromUtf8(folder.stagingDirectory());
	if (staging.isEmpty())
		return InstallResult{InstallProblem::FolderNotWritable, {}};
	// autoRemove is on by default, including every interrupted return below.
	QTemporaryFile target(staging + QStringLiteral("/module-XXXXXX"));
	if (interrupted())
		return std::nullopt;
	if (!target.open() || !target.setPermissions(QFile::ReadOwner | QFile::WriteOwner))
		return InstallResult{InstallProblem::FolderNotWritable, {}};
	constexpr qint64 maximumSize = qint64{512} * 1024 * 1024;
	std::array<char, 65536> buffer{};
	qint64 total = 0;
	while (true)
	{
		if (interrupted())
			return std::nullopt;
		const qint64 count = source.read(buffer.data(), buffer.size());
		if (interrupted())
			return std::nullopt;
		if (count < 0)
			return InstallResult{InstallProblem::Unreadable, {}};
		if (count == 0)
			break;
		if (count > maximumSize - total)
			return InstallResult{InstallProblem::TooLarge, {}};
		if (target.write(buffer.data(), count) != count)
			return InstallResult{InstallProblem::FolderNotWritable, {}};
		total += count;
	}
	if (interrupted())
		return std::nullopt;
	if (!target.flush())
		return InstallResult{InstallProblem::FolderNotWritable, {}};
	target.close();
	if (interrupted())
		return std::nullopt;
	return folder.install(target.fileName().toUtf8().toStdString(), displayName.toUtf8().toStdString(), PluginFormat::None);
}

class LibraryWorker final : public QObject
{
	Q_OBJECT
public:
	explicit LibraryWorker(const std::string& directory) : folder(directory) {}
	PluginFolder folder;

signals:
	void importFinished(LibraryResult result);
	void removeFinished(LibraryResult result);
};

class VstPluginLibraryIsolated final : public VstPluginLibrary
{
	Q_OBJECT
public:
	explicit VstPluginLibraryIsolated(QObject* parent)
		: VstPluginLibrary(parent)
	{
		qRegisterMetaType<LibraryResult>();
		const auto directory = (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
			+ QStringLiteral("/plugins")).toUtf8().toStdString();
		cached = listEntries(PluginFolder(directory));
		worker = new LibraryWorker(directory);
		worker->moveToThread(thread);
		connect(thread, &QThread::finished, worker, &QObject::deleteLater);
		connect(thread, &QThread::finished, thread, &QObject::deleteLater);
		connect(worker, &LibraryWorker::importFinished, this, [this](LibraryResult result) {
			importing = false;
			const QPointer<VstPluginLibraryIsolated> guard(this);
			refresh(std::move(result.entries));
			if (guard.isNull())
				return;
			if (result.problem == InstallProblem::None)
				emit imported(result.importedPath);
			else
				emit failed(errorText(result.problem));
		}, Qt::QueuedConnection);
		connect(worker, &LibraryWorker::removeFinished, this, [this](LibraryResult result) {
			const QPointer<VstPluginLibraryIsolated> guard(this);
			refresh(std::move(result.entries));
			if (!guard.isNull() && result.problem != InstallProblem::None)
				emit failed(errorText(result.problem));
		}, Qt::QueuedConnection);
		thread->start();
	}

	~VstPluginLibraryIsolated() override
	{
		// A provider's read cannot be interrupted here. Wait at most 200 ms;
		// the detached worker checks cancellation when that read returns, removes
		// its temporary file and destroys its folder when the thread finishes.
		thread->requestInterruption();
		thread->quit();
		thread->wait(200);
	}

	QList<Entry> entries() const override { return cached; }
	bool busy() const override { return importing; }

	void importFrom(const QUrl& source) override
	{
		if (importing)
		{
			emit failed(tr("Another plug-in import is under way."));
			return;
		}
		importing = true;
		QMetaObject::invokeMethod(worker, [target = worker, source] {
			if (interrupted())
				return;
			std::optional<InstallResult> result;
			try
			{
				result = importFile(target->folder, source);
			}
			catch (...)
			{
				result = InstallResult{InstallProblem::FolderNotWritable, {}};
			}
			if (!result || interrupted())
				return;
			LibraryResult updated{result->problem, QString::fromUtf8(result->entry.path), listEntries(target->folder)};
			if (!interrupted())
				emit target->importFinished(std::move(updated));
		}, Qt::QueuedConnection);
	}

	void remove(const QString& path) override
	{
		QMetaObject::invokeMethod(worker, [target = worker, path] {
			if (interrupted())
				return;
			const bool removed = target->folder.remove(path.toUtf8().toStdString());
			if (interrupted())
				return;
			LibraryResult updated{removed ? InstallProblem::None : InstallProblem::FolderNotWritable,
				{}, listEntries(target->folder)};
			if (!interrupted())
				emit target->removeFinished(std::move(updated));
		}, Qt::QueuedConnection);
	}

private:
	void refresh(QList<Entry> updated)
	{
		const bool same = cached.size() == updated.size() && std::equal(cached.begin(), cached.end(), updated.begin(),
			[](const Entry& a, const Entry& b) { return a.name == b.name && a.path == b.path && a.vst3 == b.vst3; });
		cached = std::move(updated);
		if (!same)
			emit changed();
	}

	QString errorText(InstallProblem problem) const
	{
		switch (problem)
		{
		case InstallProblem::WrongMachine:
			return tr("This plug-in was built for a different processor.");
		case InstallProblem::GlibcNotSupported:
			return tr("Desktop Linux (glibc) plug-ins are not supported yet.");
		case InstallProblem::TooLarge:
			return tr("The plug-in file is larger than 512 MiB.");
		case InstallProblem::Unreadable:
			return tr("The plug-in file could not be read.");
		case InstallProblem::FolderNotWritable:
			return tr("The plug-in folder could not be changed.");
		default:
			return tr("This is not a supported plug-in file.");
		}
	}

	QList<Entry> cached;
	bool importing = false;
	QThread* thread = new QThread;
	LibraryWorker* worker;
};
}

VstPluginLibrary* vstPluginLibrary()
{
	static auto* library = new VstPluginLibraryIsolated(QCoreApplication::instance());
	return library;
}

#include "VstPluginLibraryIsolated.moc"
