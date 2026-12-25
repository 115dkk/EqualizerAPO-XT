/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
// Unlike the Windows adapter, choose storage from the saved bytes, not VST2's
// chunk-capability flag: nonempty state becomes ChunkData with an empty map;
// otherwise keep every parameter by name with an empty chunk. IsolatedVstFilter
// restores these exact bytes through the same host, which already supplies a
// parameter-state format for chunk-less VST2 plug-ins. Failed loads never replace
// the state the caller supplied (or the last successful readback).
#include "VSTBusVerdict.h"
#include "VstCardBackend.h"
#include "VstForeignRuntime.h"
#include "VstParameterPanel.h"
#include "filters/VSTPluginCommand.h"
#include "phone/AndroidVstHostEdit.h"
#include "services/logging/Logging.h"
#include "vst/isolated/EditSession.h"
#include "vst/isolated/PluginFile.h"
#include "vst/isolated/StateCodec.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QMetaType>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <utility>

namespace
{
using namespace eapo::vst::isolated;

namespace editwire = eapo::vst::editwire;
namespace editbridge = eapo::vst::editbridge;
using editbridge::BridgeReply;
using editwire::ReplyStatus;

constexpr size_t maximumStateBytes = size_t{16} << 20;

void logLoadException(const QString& file)
{
	try { throw; }
	catch (const std::exception& error)
	{
		LogFStatic(L"[Editor] plug-in load failed for %ls: %hs", file.toStdWString().c_str(), error.what());
	}
	catch (...)
	{
		LogFStatic(L"[Editor] plug-in load failed for %ls: unknown exception", file.toStdWString().c_str());
	}
}

bool hasStatus(const BridgeReply& reply, ReplyStatus status)
{
	return reply.status == static_cast<uint32_t>(status);
}

BridgeReply windowsFailure(std::u16string_view message)
{
	return {static_cast<uint32_t>(ReplyStatus::PluginFailed),
		editwire::encodeFailure(message).value_or(std::vector<uint8_t>())};
}

QString fromUtf16(std::u16string_view text)
{
	return QString::fromUtf16(text.data(), static_cast<qsizetype>(text.size()));
}

QString stateBody(const std::wstring& chunk, const VstCardBackend::Parameters& parameters)
{
	VSTPluginCommand command;
	command.chunkData = chunk;
	command.paramMap = parameters;
	return QString::fromStdWString(command.serialize());
}

struct WindowsSession
{
	explicit WindowsSession(quint64 handle) : handle(handle) {}
	~WindowsSession()
	{
		if (handle != 0)
			androidvsthostedit::close(handle);
	}
	WindowsSession(const WindowsSession&) = delete;
	WindowsSession& operator=(const WindowsSession&) = delete;
	quint64 handle;
};

struct FileIdentity
{
	bool missing = true;
	qint64 size = 0;
	qint64 modified = 0;
	bool operator==(const FileIdentity&) const = default;
};

FileIdentity fileIdentity(const QString& path)
{
	if (path.isEmpty())
		return {};
	// PluginFolder replaces the module inside an existing VST3 bundle, not
	// the bundle directory. Compare that module just as for a standalone .so.
	QString module = path;
	const QFileInfo direct(path);
	if (!direct.isFile() && path.endsWith(QStringLiteral(".vst3"), Qt::CaseInsensitive))
	{
		const QDir bundle(path);
		const QString name = QFileInfo(path).completeBaseName() + QStringLiteral(".so");
		module = bundle.filePath(QStringLiteral("Contents/aarch64-android/") + name);
		const QString glibc = bundle.filePath(QStringLiteral("Contents/aarch64-linux/") + name);
		if (!QFileInfo(module).isFile() && QFileInfo(glibc).isFile())
			module = glibc;
	}
	const QFileInfo info(module);
	if (!info.exists())
		return {};
	return {false, info.size(), info.lastModified().toMSecsSinceEpoch()};
}

struct SnapshotValues
{
	std::wstring chunk;
	VstCardBackend::Parameters parameters;
	QList<VstParameterSource::Parameter> parametersForPanel;
};

struct PreparedSnapshot
{
	bool loaded = false;
	std::string error;
	// Queued delivery copies its arguments. Share only the completed payload
	// so those copies cannot copy a large wstring on the GUI thread. The worker
	// never accesses it after publication; the sole receiver moves its values.
	std::shared_ptr<SnapshotValues> values;
};
}

Q_DECLARE_METATYPE(FileIdentity)
Q_DECLARE_METATYPE(PreparedSnapshot)

namespace
{
class ParameterSource final : public VstParameterSource
{
public:
	using VstParameterSource::VstParameterSource;
	QString title() const override { return name; }
	QList<Parameter> parameters() const override { return values; }
	void setParameter(quint32 id, double value) override { change(id, value); }
	bool busy() const override { return changing; }

	QString name;
	QList<Parameter> values;
	bool changing = false;
	std::function<void(quint32, double)> change;
};

class EditWorker final : public QObject
{
	Q_OBJECT
public:
	// Only cancellation is shared. The session is created, called and destroyed
	// on this object's thread, including when that thread finishes.
	std::atomic<quint64> generation{0};
	std::unique_ptr<EditSession> session;
	std::unique_ptr<WindowsSession> windowsSession;
	// Successful sets since the last read are not in the card's saved body yet.
	// Reapply them after reopening, including a set whose following read failed.
	QMap<quint32, double> windowsUnstored;

	bool cancelled(quint64 ticket) const
	{
		return generation.load() != ticket || QThread::currentThread()->isInterruptionRequested();
	}

	void resetSessions()
	{
		session.reset();
		windowsSession.reset();
		windowsUnstored.clear();
	}

	PreparedSnapshot failWindows(const BridgeReply& reply)
	{
		resetSessions();
		const auto message = editbridge::firstLine(editwire::decodeFailure(reply.payload).value_or(u""));
		return {false, fromUtf16(message).toUtf8().toStdString(), {}};
	}

	BridgeReply openWindows(const QString& file, const QString& body)
	{
		windowsSession.reset();
		auto opened = std::make_unique<WindowsSession>(0);
		auto reply = androidvsthostedit::open(file, body);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		const auto decoded = editbridge::decodeOpened(reply.payload);
		if (!decoded || decoded->handle == 0)
			return windowsFailure(u"The plug-in host returned an invalid session.");
		opened->handle = decoded->handle;
		windowsSession = std::move(opened);
		return reply;
	}

	// Reads the session's state into values. A reply that is not Ok comes back
	// for the caller to fail with.
	BridgeReply readWindowsState(quint64 ticket, const QString& file, const QString& body, SnapshotValues& values)
	{
		auto reply = androidvsthostedit::read(windowsSession->handle);
		if ((hasStatus(reply, ReplyStatus::NotOpen) || hasStatus(reply, ReplyStatus::PluginFailed))
			&& !cancelled(ticket))
		{
			reply = recoverWindows(ticket, file, body, values.parametersForPanel);
			if (hasStatus(reply, ReplyStatus::Ok) && !cancelled(ticket))
				reply = androidvsthostedit::read(windowsSession->handle);
		}
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		if (reply.payload.size() > maximumStateBytes)
			return windowsFailure(u"The plug-in state is too large to store.");
		const auto text = editwire::decodeReadReply(reply.payload);
		if (!text)
			return windowsFailure(u"The plug-in host returned invalid state text.");
		QString quotedFile = file;
		quotedFile.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		auto command = VSTPluginCommand::parse((QStringLiteral("Library \"") + quotedFile
			+ QLatin1Char('"') + fromUtf16(*text)).toStdWString());
		if (!command.valid)
			return windowsFailure(u"The plug-in state could not be read.");
		values.chunk = std::move(command.chunkData);
		values.parameters = std::move(command.paramMap);
		windowsUnstored.clear();
		return reply;
	}

	// readState: the card's library was just replaced. Its saved values belong to
	// the previous plug-in; the line takes the state the new one holds once they
	// were offered, as the Linux path stores what its session reads back.
	PreparedSnapshot loadWindows(quint64 ticket, const QString& file, const std::wstring& savedChunk,
		const VstCardBackend::Parameters& savedParameters, bool readState)
	{
		const QString body = stateBody(savedChunk, savedParameters);
		auto reply = openWindows(file, body);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return failWindows(reply);
		if (cancelled(ticket))
			return {};
		reply = androidvsthostedit::list(windowsSession->handle);
		if (hasStatus(reply, ReplyStatus::NotOpen) && !cancelled(ticket))
		{
			reply = openWindows(file, body);
			if (hasStatus(reply, ReplyStatus::Ok) && !cancelled(ticket))
				reply = androidvsthostedit::list(windowsSession->handle);
		}
		if (!hasStatus(reply, ReplyStatus::Ok))
			return failWindows(reply);
		const auto listed = editwire::decodeListReply(reply.payload);
		if (!listed)
			return failWindows(windowsFailure(u"The plug-in host returned an invalid parameter list."));
		auto values = std::make_shared<SnapshotValues>();
		values->chunk = savedChunk;
		values->parameters = savedParameters;
		for (const auto& parameter : *listed)
		{
			if (!editbridge::listedOnPhone(parameter.flags))
				continue;
			values->parametersForPanel.append({parameter.id, fromUtf16(parameter.name), parameter.value,
				editbridge::writableOnPhone(parameter.flags), fromUtf16(parameter.display),
				fromUtf16(parameter.unit)});
		}
		if (readState && !cancelled(ticket))
		{
			reply = readWindowsState(ticket, file, body, *values);
			if (!hasStatus(reply, ReplyStatus::Ok))
				return failWindows(reply);
		}
		return {true, {}, std::move(values)};
	}

	BridgeReply setWindows(quint32 id, double value, QList<VstParameterSource::Parameter>& panel)
	{
		auto reply = androidvsthostedit::set(windowsSession->handle, id, value);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		const auto changed = editwire::decodeSetReply(reply.payload);
		if (!changed || !std::isfinite(changed->value) || changed->value < 0.0 || changed->value > 1.0)
			return windowsFailure(u"The plug-in host returned an invalid parameter value.");
		for (auto& parameter : panel)
		{
			if (parameter.id != id)
				continue;
			parameter.value = changed->value;
			parameter.display = fromUtf16(changed->display);
			break;
		}
		return reply;
	}

	BridgeReply recoverWindows(quint64 ticket, const QString& file, const QString& body,
		QList<VstParameterSource::Parameter>& panel)
	{
		auto reply = openWindows(file, body);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		for (auto it = windowsUnstored.cbegin(); it != windowsUnstored.cend(); ++it)
		{
			if (cancelled(ticket))
				break;
			reply = setWindows(it.key(), it.value(), panel);
			if (!hasStatus(reply, ReplyStatus::Ok))
				return reply;
		}
		return reply;
	}

	PreparedSnapshot changeWindows(quint64 ticket, const QString& file, quint32 id, double value,
		bool readState, std::shared_ptr<SnapshotValues> values)
	{
		const QString body = stateBody(values->chunk, values->parameters);
		auto reply = setWindows(id, value, values->parametersForPanel);
		if ((hasStatus(reply, ReplyStatus::NotOpen) || hasStatus(reply, ReplyStatus::PluginFailed))
			&& !cancelled(ticket))
		{
			reply = recoverWindows(ticket, file, body, values->parametersForPanel);
			if (hasStatus(reply, ReplyStatus::Ok) && !cancelled(ticket))
				reply = setWindows(id, value, values->parametersForPanel);
		}
		if (!hasStatus(reply, ReplyStatus::Ok))
			return failWindows(reply);
		windowsUnstored[id] = value;
		if (!readState || cancelled(ticket))
			return {true, {}, std::move(values)};
		reply = readWindowsState(ticket, file, body, *values);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return failWindows(reply);
		return {true, {}, std::move(values)};
	}

	PreparedSnapshot prepare(const EditSnapshot& snapshot)
	{
		if (snapshot.state.size() > maximumStateBytes)
		{
			resetSessions();
			return {false, "The plug-in state is too large to store.", {}};
		}
		if (!snapshot.loaded)
			return {false, snapshot.error.substr(0, snapshot.error.find_first_of("\r\n")), {}};
		try
		{
			auto values = std::make_shared<SnapshotValues>();
			values->chunk = encodeState(snapshot.state);
			for (const auto& parameter : snapshot.parameters)
			{
				const QString name = QString::fromUtf8(parameter.name);
				values->parametersForPanel.append({parameter.id, name, parameter.value, true, {}, {}});
				if (snapshot.state.empty())
					values->parameters[name.toStdWString()] = static_cast<float>(parameter.value);
			}
			return {true, {}, std::move(values)};
		}
		catch (...)
		{
			resetSessions();
			return {false, "The plug-in state could not be read.", {}};
		}
	}

signals:
	void loadFinished(quint64 ticket, FileIdentity identity, PreparedSnapshot snapshot);
	void changeFinished(quint64 ticket, PreparedSnapshot snapshot);
};

class VstCardBackendIsolated final : public VstCardBackend
{
	Q_OBJECT
public:
	VstCardBackendIsolated(const std::wstring& path, const std::wstring& chunk, const Parameters& parameters)
		: path(QString::fromStdWString(path)), chunk(chunk), parameters(parameters), source(this), worker(new EditWorker)
	{
		qRegisterMetaType<FileIdentity>();
		qRegisterMetaType<PreparedSnapshot>();
		inspectPlugin();
		source.name = pluginName();
		source.change = [this](quint32 id, double value) { changeParameter(id, value); };
		stateTimer.setSingleShot(true);
		stateTimer.setInterval(150);
		stateTimer.setTimerType(Qt::PreciseTimer);
		connect(&stateTimer, &QTimer::timeout, this, [this] {
			// Storing a line can rebuild the card. Deliver only after the final
			// queued value has arrived, so that rebuild cannot cancel that value.
			if (source.changing)
				stateTimer.start();
			else
				emit stateChanged();
		});
		worker->moveToThread(thread);
		connect(thread, &QThread::finished, worker, &QObject::deleteLater);
		connect(thread, &QThread::finished, thread, &QObject::deleteLater);
		connect(worker, &EditWorker::loadFinished, this,
			[this](quint64 ticket, const FileIdentity& identity, PreparedSnapshot snapshot) {
				if (ticket != generation)
					return;
				loadedIdentity = identity;
				applySnapshot(std::move(snapshot));
				if (identity.missing)
					currentStatus = {{}, true, true, false};
				finishLoadSignals(ticket);
			}, Qt::QueuedConnection);
		connect(worker, &EditWorker::changeFinished, this, [this](quint64 ticket, PreparedSnapshot snapshot) {
			if (ticket != generation)
				return;
			changeInFlight = false;
			applySnapshot(std::move(snapshot));
			if (!isLoaded)
				pending.clear();
			source.changing = !pending.isEmpty();
			if (isLoaded)
			{
				if (!stateTimer.isActive())
					stateTimer.start();
				dispatchChange();
			}
			const QPointer<VstCardBackendIsolated> guard(this);
			if (!isLoaded)
				emit source.closed();
			if (!isCurrent(guard, ticket))
				return;
			emit source.parametersChanged();
			if (isCurrent(guard, ticket))
				emit statusChanged();
		}, Qt::QueuedConnection);
		thread->start();
		// An app update unpacks its runtime in the background. Until that ends a
		// Windows plug-in's file is not there and a Linux plug-in has no worker,
		// so a card made meanwhile fails; it tries again once the runtime is ready.
		if (VstForeignRuntime* runtime = vstForeignRuntime())
			connect(runtime, &VstForeignRuntime::changed, this, [this, runtime] {
				if (runtime->status().state != VstForeignRuntime::State::Ready || isLoaded
					|| currentStatus.loading || this->path.isEmpty())
					return;
				currentStatus = {};
				requestPlugin();
			});
	}

	~VstCardBackendIsolated() override
	{
		// Stop accepting results and wait at most 200 ms without pumping GUI
		// events. A blocked host call finishes on its own timeout; the detached
		// worker then exits and destroys its session on that thread.
		isLoaded = false;
		source.changing = false;
		stateTimer.stop();
		worker->generation.fetch_add(1);
		thread->requestInterruption();
		thread->quit();
		thread->wait(200);
		emit source.closed();
	}

	// The line keeps the library relative to the plug-ins folder, as the
	// engine reads it. The card asks whether this file exists and the plug-in
	// sheet marks its current row with it, so hand them the absolute file: a
	// relative one resolves against the app's working directory (/), where the
	// card found every chosen plug-in missing.
	QString libraryPath() const override { return path.isEmpty() ? QString() : QDir::cleanPath(pluginFile()); }
	QString defaultPluginsDirectory() const override
	{
		return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/plugins");
	}
	bool loaded() const override { return isLoaded; }
	bool isVST3() const override
	{
		if (windowsPlugin)
			return windowsVst3;
		const auto parts = QDir::fromNativeSeparators(path).split(QLatin1Char('/'));
		return std::any_of(parts.begin(), parts.end(), [](const QString& part) {
			return part.endsWith(QStringLiteral(".vst3"), Qt::CaseInsensitive);
		});
	}
	QString pluginName() const override { return QFileInfo(path).completeBaseName(); }
	bool panelsAvailable() const override
	{
		return isLoaded && !source.values.isEmpty() && vstParameterPanelAvailable();
	}
	const std::wstring& chunkData() const override { return chunk; }
	const Parameters& paramMap() const override { return parameters; }
	Status status() const override { return currentStatus; }
	bool embedded() const override { return false; }
	bool autoApplyDialog() const override { return autoApply; }
	void setAutoApplyDialog(bool value) override { autoApply = value; }
	bool libraryDiffers(const QString& writtenPath) const override
	{
		// The same path with another file behind it is a plug-in imported again
		// under its name. While a load is under way there is nothing to compare
		// with yet; its result will carry the identity of the file it opened.
		return path != writtenPath || (!currentStatus.loading && fileIdentity(pluginFile()) != loadedIdentity);
	}
	void setEmbedHost(QWidget*, std::function<void(bool)>) override {}
	void requestEmbed(bool) override { emit embedStateChanged(); }
	bool embedPending() const override { return false; }
	bool requestPanel(QWidget* parent) override
	{
		return panelsAvailable() && openVstParameterPanel(parent, &source);
	}
	QString libraryPermissionWarning() const override { return {}; }
	QString chunkPermissionWarning() override { return {}; }
	void negotiate(VSTBusFacts& facts, const std::optional<VST3BusContract>& contract,
		const std::vector<std::wstring>&) override
	{
		// The hosts run a plug-in on the channels of its line and pass the audio
		// through when the line asks for a layout (WineHostVstFilter,
		// IsolatedVstFilter). They do not report the buses, so the channel
		// counts stay unknown.
		facts.accepted = facts.negotiates() && !contract;
	}

	void replaceLibrary(const QString& writtenPath) override
	{
		path = writtenPath;
		inspectPlugin();
		replacementPending = true;
		stateTimer.stop();
		++generation;
		worker->generation.store(generation);
		isLoaded = false;
		currentStatus = {};
		pending.clear();
		changeInFlight = false;
		source.values.clear();
		source.changing = false;
		source.name = pluginName();
		const QPointer<VstCardBackendIsolated> guard(this);
		emit source.closed();
		if (guard.isNull())
			return;
		requestPlugin();
	}

	void requestPlugin() override
	{
		if (isLoaded || currentStatus.loading)
			return;
		// The file may have appeared or changed since the last request.
		inspectPlugin();
		const quint64 ticket = ++generation;
		worker->generation.store(ticket);
		if (windowsPlugin)
		{
			currentStatus = {};
			currentStatus.loading = true;
			const QString file = pluginFile();
			const auto savedChunk = chunk;
			const auto savedParameters = parameters;
			const bool readState = replacementPending;
			QMetaObject::invokeMethod(worker, [target = worker, ticket, file, savedChunk, savedParameters, readState] {
				if (target->cancelled(ticket))
					return;
				target->resetSessions();
				if (target->cancelled(ticket))
					return;
				const FileIdentity identity = fileIdentity(file);
				PreparedSnapshot prepared;
				if (!identity.missing)
				{
					try
					{
						prepared = target->loadWindows(ticket, file, savedChunk, savedParameters, readState);
					}
					catch (...)
					{
						logLoadException(file);
						prepared = target->failWindows(windowsFailure(u"The plug-in could not be loaded."));
					}
				}
				if (!target->cancelled(ticket))
					emit target->loadFinished(ticket, identity, std::move(prepared));
			}, Qt::QueuedConnection);
			emit statusChanged();
			return;
		}
		const auto locations = runtimeLocations();
		if (!locations)
		{
			// A replacement may have left an old session waiting for disposal.
			QMetaObject::invokeMethod(worker, [target = worker, ticket] {
				if (!target->cancelled(ticket))
					target->resetSessions();
			}, Qt::QueuedConnection);
			currentStatus = {tr("The VST host is not available in this build."), true, false, false};
			finishLoadSignals(ticket);
			return;
		}
		currentStatus = {};
		currentStatus.loading = true;
		const QString file = pluginFile();
		const auto savedChunk = chunk;
		const auto savedParameters = parameters;
		// File-system checks, decoding and all host calls belong to the worker.
		QMetaObject::invokeMethod(worker, [target = worker, ticket, locations = *locations,
			file, savedChunk, savedParameters] {
			if (target->cancelled(ticket))
				return;
			target->resetSessions();
			if (target->cancelled(ticket))
				return;
			EditSnapshot result;
			const FileIdentity identity = fileIdentity(file);
			if (!identity.missing)
			{
				try
				{
					if (target->cancelled(ticket))
						return;
					std::vector<uint8_t> bytes;
					try
					{
						bytes = decodeState(savedChunk);
					}
					catch (const std::exception&)
					{
						result.error = "The saved plug-in state is not valid base64.";
					}
					if (target->cancelled(ticket))
						return;
					if (result.error.empty())
					{
						std::vector<std::pair<std::string, double>> named;
						for (const auto& [name, value] : savedParameters)
							named.emplace_back(QString::fromStdWString(name).toUtf8().toStdString(), value);
						if (target->cancelled(ticket))
							return;
						target->session = std::make_unique<EditSession>(locations, file.toUtf8().toStdString());
						if (target->cancelled(ticket))
							return;
						result = target->session->load(bytes, named);
					}
				}
				catch (...)
				{
					logLoadException(file);
					target->resetSessions();
					result.error = "The plug-in could not be loaded.";
				}
			}
			if (target->cancelled(ticket))
				return;
			auto prepared = target->prepare(result);
			if (!target->cancelled(ticket))
				emit target->loadFinished(ticket, identity, std::move(prepared));
		}, Qt::QueuedConnection);
		emit statusChanged();
	}

private:
	void inspectPlugin()
	{
		const auto info = inspectPluginFile(pluginFile().toUtf8().toStdString());
		windowsPlugin = info.problem == PluginFileProblem::None && info.runtime == PluginRuntime::Windows;
		windowsVst3 = windowsPlugin && info.vst3;
	}

	QString pluginFile() const
	{
		return path.isEmpty() ? QString() : QDir(defaultPluginsDirectory()).absoluteFilePath(path);
	}

	QString errorText(const std::string& first) const
	{
		// The worker sends only the session's plain first line, never details.
		if (first == "The saved plug-in state could not be restored.")
			return tr("The saved plug-in state could not be restored.");
		if (first == "The plug-in parameters could not be read or changed.")
			return tr("The plug-in parameters could not be read or changed.");
		if (first == "The plug-in state could not be read.")
			return tr("The plug-in state could not be read.");
		if (first == "The plug-in state is too large to store.")
			return tr("The plug-in state is too large to store.");
		if (first == "The plug-in is not loaded.")
			return tr("The plug-in is not loaded.");
		if (first == "The saved plug-in state is not valid base64.")
			return tr("The saved plug-in state is invalid.");
		return tr("The plug-in could not be loaded.");
	}

	void applySnapshot(PreparedSnapshot snapshot)
	{
		isLoaded = snapshot.loaded;
		currentStatus = {};
		if (!snapshot.loaded)
		{
			if (windowsPlugin)
				currentStatus = {tr("The parameters of this Windows plug-in could not be opened: %1")
					.arg(fromUtf16(editbridge::firstLine(QString::fromUtf8(snapshot.error).toStdU16String()))),
					false, false, false};
			else
			{
				currentStatus.critical = true;
				currentStatus.text = errorText(snapshot.error);
			}
			source.values.clear();
			return;
		}
		chunk = std::move(snapshot.values->chunk);
		parameters = std::move(snapshot.values->parameters);
		source.values = std::move(snapshot.values->parametersForPanel);
		currentStatus.text = pluginName();
	}

	static bool isCurrent(const QPointer<VstCardBackendIsolated>& guard, quint64 ticket)
	{
		// A direct signal handler can destroy this backend or replace its library.
		return !guard.isNull() && guard->generation == ticket;
	}

	void finishLoadSignals(quint64 ticket)
	{
		const QPointer<VstCardBackendIsolated> guard(this);
		emit source.parametersChanged();
		if (!isCurrent(guard, ticket))
			return;
		emit statusChanged();
		if (!isCurrent(guard, ticket))
			return;
		if (replacementPending)
		{
			replacementPending = false;
			emit stateChanged();
		}
		if (isCurrent(guard, ticket))
			emit loadFinished();
	}

	void changeParameter(quint32 id, double value)
	{
		if (!isLoaded || !std::isfinite(value) || value < 0.0 || value > 1.0)
			return;
		if (std::none_of(source.values.begin(), source.values.end(),
			[id](const auto& parameter) { return parameter.id == id && parameter.writable; }))
			return;
		pending[id] = value;
		source.changing = true;
		dispatchChange();
	}

	void dispatchChange()
	{
		if (changeInFlight || pending.isEmpty() || !isLoaded)
			return;
		const auto next = pending.begin();
		const quint32 id = next.key();
		const double value = next.value();
		pending.erase(next);
		changeInFlight = true;
		const quint64 ticket = generation;
		// Only one change is in flight. Further gestures keep the last value for
		// each id instead of extending shutdown by an unbounded queue of calls.
		if (windowsPlugin)
		{
			const QString file = pluginFile();
			auto values = std::make_shared<SnapshotValues>();
			values->chunk = chunk;
			values->parameters = parameters;
			values->parametersForPanel = source.values;
			const bool readState = pending.isEmpty();
			QMetaObject::invokeMethod(worker, [target = worker, ticket, file, id, value, readState, values] {
				if (target->cancelled(ticket))
					return;
				PreparedSnapshot prepared;
				try
				{
					prepared = target->changeWindows(ticket, file, id, value, readState, values);
				}
				catch (...)
				{
					prepared = target->failWindows(windowsFailure(u"The plug-in parameters could not be read or changed."));
				}
				if (!target->cancelled(ticket))
					emit target->changeFinished(ticket, std::move(prepared));
			}, Qt::QueuedConnection);
			return;
		}
		QMetaObject::invokeMethod(worker, [target = worker, ticket, id, value] {
			if (target->cancelled(ticket))
				return;
			const auto result = target->session->setParameter(id, value);
			if (target->cancelled(ticket))
				return;
			auto prepared = target->prepare(result);
			if (!target->cancelled(ticket))
				emit target->changeFinished(ticket, std::move(prepared));
		}, Qt::QueuedConnection);
	}

	QString path;
	FileIdentity loadedIdentity;
	std::wstring chunk;
	Parameters parameters;
	Status currentStatus;
	bool isLoaded = false;
	bool autoApply = true;
	bool changeInFlight = false;
	bool replacementPending = false;
	bool windowsPlugin = false;
	bool windowsVst3 = false;
	quint64 generation = 0;
	QMap<quint32, double> pending;
	ParameterSource source;
	QTimer stateTimer;
	QThread* thread = new QThread;
	EditWorker* worker;
};
}

std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row,
	const std::wstring& path, const std::wstring& chunk, const VstCardBackend::Parameters& parameters)
{
	return std::make_unique<VstCardBackendIsolated>(path, chunk, parameters);
}

#include "VstCardBackendIsolated.moc"
