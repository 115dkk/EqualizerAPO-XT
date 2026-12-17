/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstPluginLibrary.h"
#include "VstForeignRuntime.h"
#include "vst/isolated/PluginFile.h"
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
#include <memory>
#include <optional>
#include <utility>

namespace
{
using namespace eapo::vst::isolated;

struct StagedResult
{
	InstallProblem problem = InstallProblem::None;
	PluginFileInfo info;
	QString stagedPath;
	QString displayName;
};

struct LibraryResult
{
	InstallProblem problem = InstallProblem::None;
	PluginRuntime runtime = PluginRuntime::Unknown;
	QString importedPath;
	QList<VstPluginLibrary::Entry> entries;
};
}

Q_DECLARE_METATYPE(StagedResult)
Q_DECLARE_METATYPE(LibraryResult)

namespace
{
bool interrupted()
{
	return QThread::currentThread()->isInterruptionRequested();
}

VstPluginLibrary::Kind libraryKind(PluginRuntime runtime)
{
	if (runtime == PluginRuntime::Glibc)
		return VstPluginLibrary::Kind::Linux;
	if (runtime == PluginRuntime::Windows)
		return VstPluginLibrary::Kind::Windows;
	return VstPluginLibrary::Kind::Android;
}

QList<VstPluginLibrary::Entry> listEntries(const PluginFolder* elfFolder, const PluginFolder* windowsFolder)
{
	QList<VstPluginLibrary::Entry> result;
	const auto append = [&result](const PluginFolder* folder) {
		if (!folder)
			return;
		for (const auto& entry : folder->entries())
			result.append({QString::fromUtf8(entry.name), QString::fromUtf8(entry.path), entry.vst3,
				libraryKind(entry.runtime)});
	};
	append(elfFolder);
	append(windowsFolder);
	std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
		if (left.name != right.name)
			return left.name < right.name;
		if (left.vst3 != right.vst3)
			return left.vst3 < right.vst3;
		return left.path < right.path;
	});
	return result;
}

std::optional<StagedResult> stageFile(PluginFolder& folder, const QUrl& url)
{
	if (interrupted())
		return std::nullopt;
	if (!url.isLocalFile() && url.scheme() != QStringLiteral("content"))
		return StagedResult{InstallProblem::Unreadable, {}, {}, {}};
	// Qt 6.12's AndroidContentFileEngine accepts the encoded content URI.
	// QFileInfo::fileName requests BaseName, which the engine obtains from
	// DocumentFile::getName (OpenableColumns.DISPLAY_NAME), not the URI leaf.
	QFile source(url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::FullyEncoded));
	if (!source.open(QIODevice::ReadOnly))
		return StagedResult{InstallProblem::Unreadable, {}, {}, {}};
	if (interrupted())
		return std::nullopt;
	const QString displayName = QFileInfo(source).fileName();
	const QString staging = QString::fromUtf8(folder.stagingDirectory());
	if (staging.isEmpty())
		return StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}};
	QTemporaryFile target(staging + QStringLiteral("/module-XXXXXX"));
	if (!target.open() || !target.setPermissions(QFile::ReadOwner | QFile::WriteOwner))
		return StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}};
	constexpr qint64 maximumSize = qint64{512} * 1024 * 1024;
	std::array<char, 65536> buffer{};
	qint64 total = 0;
	while (true)
	{
		if (interrupted())
			return std::nullopt;
		const qint64 count = source.read(buffer.data(), buffer.size());
		if (count < 0)
			return StagedResult{InstallProblem::Unreadable, {}, {}, {}};
		if (count == 0)
			break;
		if (count > maximumSize - total)
			return StagedResult{InstallProblem::TooLarge, {}, {}, {}};
		if (target.write(buffer.data(), count) != count)
			return StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}};
		total += count;
	}
	if (interrupted())
		return std::nullopt;
	if (!target.flush())
		return StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}};
	target.close();
	if (interrupted())
		return std::nullopt;
	const QString path = target.fileName();
	const auto info = inspectPluginFile(path.toUtf8().toStdString());
	target.setAutoRemove(false);
	return StagedResult{InstallProblem::None, info, path, displayName};
}

std::string moveToStaging(PluginFolder& folder, const QString& sourcePath)
{
	const QString staging = QString::fromUtf8(folder.stagingDirectory());
	if (staging.isEmpty())
	{
		QFile::remove(sourcePath);
		return {};
	}
	QTemporaryFile placeholder(staging + QStringLiteral("/module-XXXXXX"));
	if (!placeholder.open())
	{
		QFile::remove(sourcePath);
		return {};
	}
	const QString destination = placeholder.fileName();
	placeholder.setAutoRemove(false);
	placeholder.close();
	if (!QFile::remove(destination))
	{
		QFile::remove(sourcePath);
		return {};
	}
	if (!QFile::rename(sourcePath, destination))
	{
		if (!QFile::copy(sourcePath, destination))
		{
			QFile::remove(sourcePath);
			QFile::remove(destination);
			return {};
		}
		QFile::remove(sourcePath);
	}
	return destination.toUtf8().toStdString();
}

class LibraryWorker final : public QObject
{
	Q_OBJECT
public:
	explicit LibraryWorker(std::string directory) : elfDirectory(std::move(directory)) {}
	~LibraryWorker() override { QFile::remove(stagedPath); }

	void initialize(const QString& windowsDirectory)
	{
		elfFolder = std::make_unique<PluginFolder>(elfDirectory);
		setWindowsFolder(windowsDirectory);
	}

	void setWindowsFolder(const QString& path)
	{
		windowsDirectory = path.toUtf8().toStdString();
		windowsFolder = windowsDirectory.empty() ? nullptr
			: std::make_unique<PluginFolder>(windowsDirectory, PluginFolderKind::Windows);
	}

	QList<VstPluginLibrary::Entry> entries() const
	{
		return listEntries(elfFolder.get(), windowsFolder.get());
	}

	std::string elfDirectory;
	std::string windowsDirectory;
	QString stagedPath;
	std::unique_ptr<PluginFolder> elfFolder;
	std::unique_ptr<PluginFolder> windowsFolder;

signals:
	void refreshed(QList<VstPluginLibrary::Entry> entries);
	void staged(StagedResult result);
	void installed(LibraryResult result);
	void removed(LibraryResult result);
	void discarded(QString error);
};

class VstPluginLibraryIsolated final : public VstPluginLibrary
{
	Q_OBJECT
public:
	explicit VstPluginLibraryIsolated(QObject* parent)
		: VstPluginLibrary(parent)
	{
		qRegisterMetaType<StagedResult>();
		qRegisterMetaType<LibraryResult>();
		const auto directory = (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
			+ QStringLiteral("/plugins")).toUtf8().toStdString();
		worker = new LibraryWorker(directory);
		worker->moveToThread(thread);
		connect(thread, &QThread::finished, worker, &QObject::deleteLater);
		connect(thread, &QThread::finished, thread, &QObject::deleteLater);
		connect(worker, &LibraryWorker::refreshed, this, &VstPluginLibraryIsolated::refresh,
			Qt::QueuedConnection);
		connect(worker, &LibraryWorker::staged, this, &VstPluginLibraryIsolated::staged,
			Qt::QueuedConnection);
		connect(worker, &LibraryWorker::installed, this, &VstPluginLibraryIsolated::installed,
			Qt::QueuedConnection);
		connect(worker, &LibraryWorker::removed, this, [this](LibraryResult result) {
			const QPointer<VstPluginLibraryIsolated> guard(this);
			refresh(std::move(result.entries));
			if (!guard.isNull() && result.problem != InstallProblem::None)
				emit failed(errorText(result.problem, result.runtime));
		}, Qt::QueuedConnection);
		connect(worker, &LibraryWorker::discarded, this, [this](const QString& error) {
			pending.reset();
			installQueued = false;
			const QPointer<VstPluginLibraryIsolated> guard(this);
			setProgress({});
			if (!guard.isNull() && !error.isEmpty())
				emit failed(error);
		}, Qt::QueuedConnection);
		foreignRuntime = vstForeignRuntime();
		if (foreignRuntime)
			connect(foreignRuntime, &VstForeignRuntime::changed, this,
				&VstPluginLibraryIsolated::runtimeChanged);
		thread->start();
		configureFolders();
	}

	~VstPluginLibraryIsolated() override
	{
		// A provider's read cannot be interrupted here. Wait at most 200 ms;
		// the detached worker checks cancellation when that read returns.
		if (pending)
		{
			const QString stagedPath = pending->stagedPath;
			QMetaObject::invokeMethod(worker, [stagedPath] { QFile::remove(stagedPath); },
				Qt::QueuedConnection);
		}
		thread->requestInterruption();
		thread->quit();
		thread->wait(200);
	}

	QList<Entry> entries() const override { return cached; }
	Progress progress() const override { return currentProgress; }

	void importFrom(const QUrl& source) override
	{
		if (currentProgress.activity != Activity::Idle)
		{
			emit failed(tr("Another plug-in import is under way."));
			return;
		}
		currentProgress = {Activity::Copying, 0, 0};
		QMetaObject::invokeMethod(worker, [target = worker, source] {
			if (interrupted())
				return;
			if (!target->elfFolder)
			{
				emit target->staged(StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}});
				return;
			}
			std::optional<StagedResult> result;
			try
			{
				result = stageFile(*target->elfFolder, source);
			}
			catch (...)
			{
				result = StagedResult{InstallProblem::FolderNotWritable, {}, {}, {}};
			}
			if (!result)
				return;
			if (interrupted())
			{
				QFile::remove(result->stagedPath);
				return;
			}
			target->stagedPath = result->stagedPath;
			emit target->staged(std::move(*result));
		}, Qt::QueuedConnection);
		emit progressChanged();
	}

	void unpackRuntime() override
	{
		if (currentProgress.activity != Activity::AwaitingConsent || !foreignRuntime)
			return;
		const QPointer<VstPluginLibraryIsolated> guard(this);
		foreignRuntime->unpack();
		if (!guard.isNull())
			runtimeChanged();
	}

	void cancelImport() override
	{
		if (currentProgress.activity != Activity::AwaitingConsent || !pending || installQueued)
			return;
		discardPending({});
	}

	void remove(const QString& path) override
	{
		QMetaObject::invokeMethod(worker, [target = worker, path] {
			if (interrupted())
				return;
			const std::string written = path.toUtf8().toStdString();
			const std::string parent = QFileInfo(path).absolutePath().toUtf8().toStdString();
			bool removed = false;
			if (target->elfFolder && parent == target->elfDirectory)
				removed = target->elfFolder->remove(written);
			else if (target->windowsFolder && parent == target->windowsDirectory)
				removed = target->windowsFolder->remove(written);
			LibraryResult result{removed ? InstallProblem::None : InstallProblem::FolderNotWritable,
				PluginRuntime::Unknown, {}, target->entries()};
			if (!interrupted())
				emit target->removed(std::move(result));
		}, Qt::QueuedConnection);
	}

private:
	void configureFolders()
	{
		QString windowsDirectory;
		if (foreignRuntime && foreignRuntime->status().state == VstForeignRuntime::State::Ready)
			windowsDirectory = foreignRuntime->windowsPluginFolder();
		if (foldersConfigured && configuredWindowsDirectory == windowsDirectory)
			return;
		foldersConfigured = true;
		configuredWindowsDirectory = windowsDirectory;
		QMetaObject::invokeMethod(worker, [target = worker, windowsDirectory] {
			if (!target->elfFolder)
				target->initialize(windowsDirectory);
			else
				target->setWindowsFolder(windowsDirectory);
			if (!interrupted())
				emit target->refreshed(target->entries());
		}, Qt::QueuedConnection);
	}

	void staged(StagedResult result)
	{
		if (result.problem != InstallProblem::None)
		{
			const QString error = errorText(result.problem, PluginRuntime::Unknown);
			const QPointer<VstPluginLibraryIsolated> guard(this);
			setProgress({});
			if (!guard.isNull())
				emit failed(error);
			return;
		}
		pending = std::move(result);
		if (pending->info.problem != PluginFileProblem::None)
		{
			discardPending(errorText(problemForFile(pending->info.problem), pending->info.runtime));
			return;
		}
		if (pending->info.runtime == PluginRuntime::Bionic)
		{
			queueInstall();
			return;
		}
		if (pending->info.runtime != PluginRuntime::Glibc
			&& pending->info.runtime != PluginRuntime::Windows)
		{
			discardPending(tr("This is not a supported plug-in file."));
			return;
		}
		if (!foreignRuntime)
		{
			discardPending(pending->info.runtime == PluginRuntime::Windows
				? tr("Windows plug-ins are not supported by this build.")
				: tr("Desktop Linux (glibc) plug-ins are not supported yet."));
			return;
		}
		const auto status = foreignRuntime->status();
		if (status.state == VstForeignRuntime::State::Ready)
		{
			configureFolders();
			queueInstall();
			return;
		}
		setProgress({Activity::AwaitingConsent, 0, status.total});
	}

	void queueInstall()
	{
		if (!pending || installQueued)
			return;
		installQueued = true;
		const StagedResult installing = *pending;
		QMetaObject::invokeMethod(worker, [target = worker, installing] {
			if (interrupted())
			{
				QFile::remove(installing.stagedPath);
				target->stagedPath.clear();
				return;
			}
			InstallResult installed;
			if (installing.info.runtime == PluginRuntime::Windows)
			{
				if (!target->windowsFolder)
				{
					QFile::remove(installing.stagedPath);
					installed.problem = InstallProblem::FolderNotWritable;
				}
				else
				{
					const std::string moved = moveToStaging(*target->windowsFolder, installing.stagedPath);
					installed = moved.empty() ? InstallResult{InstallProblem::FolderNotWritable, {}}
						: target->windowsFolder->install(moved, installing.displayName.toUtf8().toStdString());
				}
			}
			else if (target->elfFolder)
			{
				installed = target->elfFolder->install(installing.stagedPath.toUtf8().toStdString(),
					installing.displayName.toUtf8().toStdString(), PluginFormat::None,
					{installing.info.runtime == PluginRuntime::Glibc});
			}
			else
			{
				QFile::remove(installing.stagedPath);
				installed.problem = InstallProblem::FolderNotWritable;
			}
			LibraryResult result{installed.problem, installing.info.runtime,
				QString::fromUtf8(installed.entry.path), target->entries()};
			target->stagedPath.clear();
			if (!interrupted())
				emit target->installed(std::move(result));
		}, Qt::QueuedConnection);
	}

	void installed(LibraryResult result)
	{
		pending.reset();
		installQueued = false;
		currentProgress = {};
		const QPointer<VstPluginLibraryIsolated> guard(this);
		refresh(std::move(result.entries));
		if (guard.isNull())
			return;
		emit progressChanged();
		// Any slot of progressChanged() may delete this object, as a slot of
		// changed() may during refresh(); the check repeats after the signal.
		// cppcheck-suppress identicalConditionAfterEarlyExit
		if (guard.isNull())
			return;
		if (result.problem == InstallProblem::None)
			emit imported(result.importedPath);
		else
			emit failed(errorText(result.problem, result.runtime));
	}

	void runtimeChanged()
	{
		if (!foreignRuntime)
			return;
		const auto status = foreignRuntime->status();
		configureFolders();
		if (!pending || installQueued)
			return;
		if (status.state == VstForeignRuntime::State::Ready)
		{
			queueInstall();
			return;
		}
		if (status.state == VstForeignRuntime::State::Unpacking)
		{
			setProgress({Activity::Unpacking, status.done, status.total});
			return;
		}
		if (status.state == VstForeignRuntime::State::Failed)
		{
			discardPending(runtimeError(status));
			return;
		}
		setProgress({Activity::AwaitingConsent, 0, status.total});
	}

	QString runtimeError(const VstForeignRuntime::Status& status) const
	{
		if (status.failure == VstForeignRuntime::Failure::Storage)
		{
			// Megabytes of a million bytes, as the phone's own storage screen counts them.
			const qint64 megabytes = status.total <= 0 ? 0 : 1 + (status.total - 1) / 1000000;
			return tr("There is not enough free storage to unpack the plug-in runtime (about %1 MB).").arg(megabytes);
		}
		if (status.failure == VstForeignRuntime::Failure::Damaged)
			return tr("The plug-in runtime in this app is damaged. Reinstall the app.");
		return tr("The plug-in runtime could not be unpacked.");
	}

	void discardPending(const QString& error)
	{
		if (!pending)
			return;
		const QString stagedPath = pending->stagedPath;
		installQueued = true;
		QMetaObject::invokeMethod(worker, [target = worker, stagedPath, error] {
			QFile::remove(stagedPath);
			target->stagedPath.clear();
			if (!interrupted())
				emit target->discarded(error);
		}, Qt::QueuedConnection);
	}

	static InstallProblem problemForFile(PluginFileProblem problem)
	{
		switch (problem)
		{
		case PluginFileProblem::Unreadable: return InstallProblem::Unreadable;
		case PluginFileProblem::NotAModule: return InstallProblem::NotAModule;
		case PluginFileProblem::WrongMachine: return InstallProblem::WrongMachine;
		case PluginFileProblem::NotAPlugin: return InstallProblem::NotAPlugin;
		case PluginFileProblem::None: return InstallProblem::None;
		}
		return InstallProblem::NotAPlugin;
	}

	void setProgress(const Progress& value)
	{
		if (currentProgress.activity == value.activity && currentProgress.done == value.done
			&& currentProgress.total == value.total)
			return;
		currentProgress = value;
		emit progressChanged();
	}

	void refresh(QList<Entry> updated)
	{
		const bool same = cached.size() == updated.size() && std::equal(cached.begin(), cached.end(), updated.begin(),
			[](const Entry& a, const Entry& b) {
				return a.name == b.name && a.path == b.path && a.vst3 == b.vst3 && a.kind == b.kind;
			});
		cached = std::move(updated);
		if (!same)
			emit changed();
	}

	QString errorText(InstallProblem problem, PluginRuntime runtime) const
	{
		switch (problem)
		{
		case InstallProblem::WrongMachine:
			return runtime == PluginRuntime::Windows
				? tr("This Windows plug-in is not a 64-bit x86 plug-in.")
				: tr("This plug-in was built for a different processor.");
		case InstallProblem::GlibcNotSupported:
			return tr("Desktop Linux (glibc) plug-ins are not supported yet.");
		case InstallProblem::WindowsNotSupported:
			return tr("Windows plug-ins are not supported by this build.");
		case InstallProblem::TooLarge:
			return tr("The plug-in file is larger than 512 MiB.");
		case InstallProblem::Unreadable:
			return tr("The plug-in file could not be read.");
		case InstallProblem::NameTaken:
			return tr("Another file already uses this name. Rename the plug-in file and import it again.");
		// The Editor stages the file itself, so the cause a user can reach is a
		// name PluginFolder::safeName() reduces to nothing.
		case InstallProblem::BadSource:
			return tr("The file name has no letters or digits that can be used. Rename the plug-in file and import it again.");
		case InstallProblem::FolderNotWritable:
			return tr("The plug-in folder could not be changed.");
		default:
			return tr("This is not a supported plug-in file.");
		}
	}

	QList<Entry> cached;
	Progress currentProgress;
	std::optional<StagedResult> pending;
	bool installQueued = false;
	bool foldersConfigured = false;
	QString configuredWindowsDirectory;
	QThread* thread = new QThread;
	LibraryWorker* worker;
	VstForeignRuntime* foreignRuntime = nullptr;
};
}

VstPluginLibrary* vstPluginLibrary()
{
	static auto* library = new VstPluginLibraryIsolated(QCoreApplication::instance());
	return library;
}

#include "VstPluginLibraryIsolated.moc"
