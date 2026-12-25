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
#include "VstEditorExchange.h"
#include "VstEditorPanel.h"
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
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QMap>
#include <QMetaType>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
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

// The one refusal of PanelOpen that passes: the host shows one editor at a time,
// and one that was cut off can hold its place for a moment (HostEditServer.cpp).
bool anotherEditorOpen(const BridgeReply& reply)
{
	return editwire::decodeFailure(reply.payload) == u"Another plug-in editor is open.";
}

struct WindowsSession
{
	explicit WindowsSession(quint64 handle) : handle(handle) {}
	~WindowsSession()
	{
		closePanel();
		if (handle != 0)
			androidvsthostedit::close(handle);
	}
	WindowsSession(const WindowsSession&) = delete;
	WindowsSession& operator=(const WindowsSession&) = delete;
	void closePanel()
	{
		if (std::exchange(panelOpen, false))
			androidvsthostedit::panelClose(handle);
	}
	quint64 handle;
	bool panelOpen = false;
};

// The session or its transport is gone; opening it again can help.
bool sessionLost(const BridgeReply& reply)
{
	return hasStatus(reply, ReplyStatus::NotOpen) || hasStatus(reply, ReplyStatus::PluginFailed);
}

QSize toSize(const editwire::PanelSize& size)
{
	return {static_cast<int>(size.width), static_cast<int>(size.height)};
}

// The plug-in's editor on the worker thread, from start() to stop() or failure.
struct EditorRun
{
	quint64 ticket = 0;
	quint64 generation = 0;
	QString file;
	// The state the card holds, which a reopened session starts from.
	QString body;
	double scale = 1.0;
	std::shared_ptr<VstEditorInputs> inputs;
	// Set while the session named by handle shows the panel.
	std::optional<VstEditorExchange> exchange;
	quint64 handle = 0;
	std::span<const uint8_t> picture;
	QSize sentEditorSize;
	// Set until an exchange succeeds after the session was opened again.
	bool reopened = false;
};

// A changed part of the canvas on its way to the GUI thread. Without pixels
// only the editor's size changed.
struct EditorPiece
{
	QSize canvas;
	QSize editor;
	QPoint position;
	QImage pixels;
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
Q_DECLARE_METATYPE(EditorPiece)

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

class EditorSource final : public VstEditorSource
{
public:
	using VstEditorSource::VstEditorSource;
	QString title() const override { return name; }
	void start(double scale) override { begin(scale); }
	void stop() override { end(); }
	void send(Input input, const QPoint& position, int value) override { deliver(input, position, value); }
	const QImage& canvas() const override { return picture; }
	QSize editorSize() const override { return size; }

	QString name;
	QImage picture;
	QSize size;
	std::function<void(double)> begin;
	std::function<void()> end;
	std::function<void(Input, const QPoint&, int)> deliver;
};

editwire::PanelInputType wireType(VstEditorSource::Input input)
{
	switch (input)
	{
	case VstEditorSource::Input::PointerMove: return editwire::PanelInputType::PointerMove;
	case VstEditorSource::Input::PointerDown: return editwire::PanelInputType::PointerDown;
	case VstEditorSource::Input::PointerUp: return editwire::PanelInputType::PointerUp;
	case VstEditorSource::Input::Wheel: return editwire::PanelInputType::Wheel;
	case VstEditorSource::Input::KeyDown: return editwire::PanelInputType::KeyDown;
	case VstEditorSource::Input::KeyUp: return editwire::PanelInputType::KeyUp;
	case VstEditorSource::Input::Text: return editwire::PanelInputType::Text;
	}
	return editwire::PanelInputType::PointerMove;
}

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
	std::unique_ptr<EditorRun> editor;
	// Pieces the GUI thread has not painted yet. The worker counts up, the GUI
	// thread down.
	std::atomic<unsigned> editorPieces{0};

	bool cancelled(quint64 ticket) const
	{
		return generation.load() != ticket || QThread::currentThread()->isInterruptionRequested();
	}

	void resetSessions()
	{
		session.reset();
		editor.reset();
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

	static BridgeReply noSession()
	{
		return {static_cast<uint32_t>(ReplyStatus::NotOpen),
			editwire::encodeFailure(u"The edit session has closed").value_or(std::vector<uint8_t>())};
	}

	// Reads the session's state into values. A reply that is not Ok comes back
	// for the caller to fail with.
	BridgeReply readWindowsState(quint64 ticket, const QString& file, const QString& body, SnapshotValues& values)
	{
		auto reply = androidvsthostedit::read(windowsSession->handle);
		if (sessionLost(reply) && !cancelled(ticket))
		{
			reply = recoverWindows(ticket, file, body, values.parametersForPanel);
			if (hasStatus(reply, ReplyStatus::Ok) && !cancelled(ticket))
				reply = androidvsthostedit::read(windowsSession->handle);
		}
		return takeWindowsState(std::move(reply), file, values);
	}

	// Puts the state of a Read reply into values.
	BridgeReply takeWindowsState(BridgeReply reply, const QString& file, SnapshotValues& values)
	{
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
		if (editor)
		{
			editor->body = stateBody(values.chunk, values.parameters);
			if (editor->exchange)
				editor->exchange->stateRead();
		}
		return reply;
	}

	static QList<VstParameterSource::Parameter> listedParameters(const std::vector<editwire::Parameter>& listed)
	{
		QList<VstParameterSource::Parameter> panel;
		for (const auto& parameter : listed)
		{
			if (!editbridge::listedOnPhone(parameter.flags))
				continue;
			panel.append({parameter.id, fromUtf16(parameter.name), parameter.value,
				editbridge::writableOnPhone(parameter.flags), fromUtf16(parameter.display),
				fromUtf16(parameter.unit)});
		}
		return panel;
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
		values->parametersForPanel = listedParameters(*listed);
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
		// The editor's own recovery can leave no session behind.
		if (!windowsSession)
			return noSession();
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

	void startEditor(std::unique_ptr<EditorRun> run)
	{
		if (cancelled(run->generation))
			return;
		editor = std::move(run);
		editorPaused = false;
		auto reply = openPanel();
		if (sessionLost(reply) && !cancelled(editor->generation))
			reply = reopenEditor(std::move(reply));
		if (cancelled(editor->generation))
			return;
		if (!hasStatus(reply, ReplyStatus::Ok))
		{
			// With a session open this is the host's answer to a valid PanelOpen:
			// this plug-in or this host has no editor to show, and asking again
			// changes nothing.
			failEditor(reply, windowsSession != nullptr
				&& (hasStatus(reply, ReplyStatus::BadRequest) || hasStatus(reply, ReplyStatus::Unsupported))
				&& !anotherEditorOpen(reply));
			return;
		}
		editor->sentEditorSize = toSize(editor->exchange->editorSize());
		emit editorOpened(editor->ticket, editor->sentEditorSize);
		queueEditorStep(0);
	}

	void stopEditor(quint64 ticket)
	{
		if (!editor || editor->ticket != ticket || cancelled(editor->generation))
			return;
		if (panelConnected())
		{
			// A last release or key may still be on its way.
			for (auto inputs = editor->inputs->take(); !inputs.empty(); inputs = editor->inputs->take())
			{
				const auto update = exchangeInputs(std::move(inputs));
				if (!hasStatus(update, ReplyStatus::Ok))
					break;
			}
			if (editor->exchange->readOnStop())
			{
				const auto reply = readEditorState();
				if (!hasStatus(reply, ReplyStatus::Ok))
					LogFStatic(L"[Editor] the state of %ls could not be read after its editor closed (status %u)",
						editor->file.toStdWString().c_str(), reply.status);
			}
		}
		dropEditor();
	}

	void dropEditor()
	{
		if (windowsSession)
			windowsSession->closePanel();
		editor.reset();
	}

	// The GUI thread has painted a piece or sent an input.
	void wakeEditor()
	{
		if (std::exchange(editorPaused, false))
			stepEditor();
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
	void editorOpened(quint64 ticket, QSize editorSize);
	void editorPainted(quint64 ticket, EditorPiece piece);
	void editorFailed(quint64 ticket, QString message, bool refused);
	// ticket is the load's, not the editor's: what stop() read is stored as well.
	void editorStateRead(quint64 ticket, PreparedSnapshot snapshot);

private:
	bool panelConnected() const
	{
		return windowsSession && editor->exchange && editor->handle == windowsSession->handle;
	}

	BridgeReply openPanel()
	{
		editor->exchange.reset();
		editor->picture = {};
		if (!windowsSession)
			return noSession();
		auto reply = androidvsthostedit::panelOpen(windowsSession->handle, editor->scale);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		windowsSession->panelOpen = true;
		auto size = editwire::decodePanelOpenReply(reply.payload);
		if (const auto fitting = size ? fittingEditorScale(*size, editor->scale) : std::nullopt)
		{
			// A lost session opens at the smaller scale at once.
			editor->scale = *fitting;
			androidvsthostedit::panelClose(windowsSession->handle);
			windowsSession->panelOpen = false;
			reply = androidvsthostedit::panelOpen(windowsSession->handle, editor->scale);
			if (!hasStatus(reply, ReplyStatus::Ok))
				return reply;
			windowsSession->panelOpen = true;
			size = editwire::decodePanelOpenReply(reply.payload);
		}
		if (!size)
			return windowsFailure(u"The plug-in host returned an invalid editor size.");
		editor->handle = windowsSession->handle;
		editor->exchange.emplace(*size);
		return reply;
	}

	// Opens the session with the stored state and the panel in it. A session
	// that is lost again before any exchange succeeded returns lost.
	BridgeReply reopenEditor(BridgeReply lost)
	{
		if (std::exchange(editor->reopened, true))
			return lost;
		QList<VstParameterSource::Parameter> unused;
		auto reply = recoverWindows(editor->generation, editor->file, editor->body, unused);
		if (hasStatus(reply, ReplyStatus::Ok) && !cancelled(editor->generation))
			reply = openPanel();
		return reply;
	}

	void failEditor(const BridgeReply& reply, bool refused = false)
	{
		const auto message = editbridge::firstLine(editwire::decodeFailure(reply.payload).value_or(u""));
		const quint64 ticket = editor->ticket;
		dropEditor();
		emit editorFailed(ticket, fromUtf16(message), refused);
	}

	// One exchange. An Ok reply has been taken into editor->exchange.
	BridgeReply exchangeInputs(std::vector<editwire::PanelInput> inputs)
	{
		VstEditorExchange& exchange = *editor->exchange;
		const auto request = editwire::encodePanelExchangeRequest(
			exchange.request(std::move(inputs), editorPieces.load(), clock.elapsed()));
		if (!request)
			return windowsFailure(u"The input for the plug-in editor could not be sent.");
		auto exchanged = androidvsthostedit::panelExchange(editor->handle, *request);
		if (!hasStatus(exchanged.reply, ReplyStatus::Ok))
			return std::move(exchanged.reply);
		const auto update = editbridge::decodePanelUpdate(exchanged.reply.payload);
		if (!update || ((update->flags & editbridge::panelPictureMissed) == 0
			&& !editbridge::panelPictureFits(update->width, update->height, exchanged.picture.size())))
			return windowsFailure(u"The plug-in host returned an invalid editor picture.");
		editor->picture = exchanged.picture;
		editor->reopened = false;
		exchange.accept(*update, clock.elapsed());
		return std::move(exchanged.reply);
	}

	void sendPiece()
	{
		VstEditorExchange& exchange = *editor->exchange;
		if (exchange.canvas().width == 0)
			return;
		const unsigned queued = editorPieces.load();
		const auto area = exchange.takePiece(queued);
		const QSize editorSize = toSize(exchange.editorSize());
		if (!area && (queued >= VstEditorExchange::maxQueuedPieces || editorSize == editor->sentEditorSize))
			return;
		EditorPiece piece{toSize(exchange.canvas()), editorSize, {}, {}};
		if (area)
		{
			// The next exchange writes into the shared picture, so take a copy.
			const size_t stride = size_t{exchange.canvas().width} * 4;
			piece.position = {static_cast<int>(area->left), static_cast<int>(area->top)};
			piece.pixels = QImage(editor->picture.data() + area->top * stride + size_t{area->left} * 4,
				static_cast<int>(area->width), static_cast<int>(area->height),
				static_cast<qsizetype>(stride), QImage::Format_RGB32).copy();
		}
		editor->sentEditorSize = editorSize;
		editorPieces.fetch_add(1);
		emit editorPainted(editor->ticket, std::move(piece));
	}

	// Sends the state and the parameter values for the card to store.
	BridgeReply readEditorState()
	{
		auto values = std::make_shared<SnapshotValues>();
		auto reply = takeWindowsState(androidvsthostedit::read(windowsSession->handle), editor->file, *values);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		const auto list = androidvsthostedit::list(windowsSession->handle);
		if (hasStatus(list, ReplyStatus::Ok))
			if (const auto listed = editwire::decodeListReply(list.payload))
				values->parametersForPanel = listedParameters(*listed);
		emit editorStateRead(editor->generation, {true, {}, std::move(values)});
		return reply;
	}

	void queueEditorStep(int delayMs)
	{
		// Through the event queue, so that parameter changes, stop and
		// cancellation get their turn between two exchanges.
		if (std::exchange(editorStepQueued, true))
			return;
		auto step = [this] {
			editorStepQueued = false;
			stepEditor();
		};
		if (delayMs == 0)
			QMetaObject::invokeMethod(this, step, Qt::QueuedConnection);
		else
			QTimer::singleShot(delayMs, this, step);
	}

	void stepEditor()
	{
		if (!editor || editorPaused || cancelled(editor->generation))
			return;
		BridgeReply reply;
		try
		{
			reply = exchangeEditor();
		}
		catch (...)
		{
			reply = windowsFailure(u"The plug-in editor could not be shown.");
		}
		if (cancelled(editor->generation))
			return;
		if (!hasStatus(reply, ReplyStatus::Ok))
			failEditor(reply);
		else if (!editorPaused)
			queueEditorStep(editor->exchange->pictureMissed() ? 100 : 0);
	}

	BridgeReply exchangeEditor()
	{
		const BridgeReply ok;
		if (!panelConnected())
		{
			// A parameter change found the session lost and opened another one, or
			// could not.
			auto reply = openPanel();
			return sessionLost(reply) ? reopenEditor(std::move(reply)) : reply;
		}
		sendPiece();
		auto inputs = editor->inputs->take();
		if (inputs.empty() && editorPieces.load() >= VstEditorExchange::maxQueuedPieces)
		{
			// wakeEditor follows every painted piece and every input.
			editorPaused = true;
			return ok;
		}
		auto reply = exchangeInputs(std::move(inputs));
		if (sessionLost(reply))
			return cancelled(editor->generation) ? reply : reopenEditor(std::move(reply));
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		if (editor->exchange->pictureMissed() && editor->exchange->canvas().width == 0)
			return windowsFailure(u"The plug-in editor is too large to show.");
		sendPiece();
		if (editor->exchange->readDue(clock.elapsed()))
		{
			reply = readEditorState();
			// The next exchange finds a lost session and opens it again.
			if (!hasStatus(reply, ReplyStatus::Ok) && !sessionLost(reply))
				return reply;
		}
		return ok;
	}

	QElapsedTimer clock = [] {
		QElapsedTimer started;
		started.start();
		return started;
	}();
	bool editorStepQueued = false;
	bool editorPaused = false;
};

class VstCardBackendIsolated final : public VstCardBackend
{
	Q_OBJECT
public:
	VstCardBackendIsolated(const std::wstring& path, const std::wstring& chunk, const Parameters& parameters)
		: path(QString::fromStdWString(path)), chunk(chunk), parameters(parameters), source(this), editorSource(this), worker(new EditWorker)
	{
		qRegisterMetaType<FileIdentity>();
		qRegisterMetaType<PreparedSnapshot>();
		qRegisterMetaType<EditorPiece>();
		inspectPlugin();
		source.name = pluginName();
		source.change = [this](quint32 id, double value) { changeParameter(id, value); };
		editorSource.name = source.name;
		editorSource.begin = [this](double scale) { startEditor(scale); };
		editorSource.end = [this] { stopEditor(); };
		editorSource.deliver = [this](VstEditorSource::Input input, const QPoint& position, int value) {
			sendEditorInput(input, position, value);
		};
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
			if (!isLoaded)
				closeEditorSource();
			if (!isCurrent(guard, ticket))
				return;
			emit source.parametersChanged();
			if (isCurrent(guard, ticket))
				emit statusChanged();
		}, Qt::QueuedConnection);
		connect(worker, &EditWorker::editorOpened, this, [this](quint64 ticket, const QSize& size) {
			if (ticket != editorTicket)
				return;
			editorSource.size = size;
			emit editorSource.opened();
		}, Qt::QueuedConnection);
		connect(worker, &EditWorker::editorPainted, this, [this](quint64 ticket, const EditorPiece& piece) {
			// Count a piece of a stopped editor as well: the worker counted it.
			worker->editorPieces.fetch_sub(1);
			QMetaObject::invokeMethod(worker, &EditWorker::wakeEditor, Qt::QueuedConnection);
			if (ticket == editorTicket)
				paintEditorPiece(piece);
		}, Qt::QueuedConnection);
		connect(worker, &EditWorker::editorFailed, this, [this](quint64 ticket, const QString& message, bool refused) {
			if (ticket != editorTicket)
				return;
			++editorTicket;
			editorRunning = false;
			editorRefused = editorRefused || refused;
			const quint64 load = generation;
			const QPointer<VstCardBackendIsolated> guard(this);
			emit editorSource.failed(message);
			if (refused && isCurrent(guard, load))
				emit statusChanged();
		}, Qt::QueuedConnection);
		connect(worker, &EditWorker::editorStateRead, this, [this](quint64 ticket, const PreparedSnapshot& snapshot) {
			if (ticket != generation || !isLoaded)
				return;
			SnapshotValues& read = *snapshot.values;
			// Some plug-ins count an edit that changed nothing, and stop() reads
			// after every input.
			if (read.chunk != this->chunk || read.parameters != this->parameters)
			{
				this->chunk = std::move(read.chunk);
				this->parameters = std::move(read.parameters);
				if (!stateTimer.isActive())
					stateTimer.start();
			}
			if (!read.parametersForPanel.isEmpty())
			{
				source.values = std::move(read.parametersForPanel);
				emit source.parametersChanged();
			}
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
		closeEditorSource();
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
	bool editorAvailable() const override
	{
		return isLoaded && windowsPlugin && !editorRefused && vstEditorPanelAvailable();
	}
	bool requestEditor(QWidget* parent) override
	{
		if (!editorAvailable())
			return false;
		std::function<void()> showParameters;
		if (panelsAvailable())
			showParameters = [guard = QPointer<VstCardBackendIsolated>(this), window = QPointer<QWidget>(parent)] {
				if (!guard.isNull() && !window.isNull())
					guard->requestPanel(window);
			};
		return openVstEditorPanel(parent, &editorSource, std::move(showParameters));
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
		editorRefused = false;
		const quint64 replaced = generation;
		const QPointer<VstCardBackendIsolated> guard(this);
		emit source.closed();
		if (!isCurrent(guard, replaced))
			return;
		closeEditorSource();
		if (!isCurrent(guard, replaced))
			return;
		editorSource.name = pluginName();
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

	void startEditor(double scale)
	{
		if (std::exchange(editorRunning, true))
			return;
		const quint64 ticket = ++editorTicket;
		editorSource.picture = QImage();
		editorSource.size = QSize();
		if (!isLoaded || !windowsPlugin)
		{
			QMetaObject::invokeMethod(this, [this, ticket] {
				if (ticket != editorTicket)
					return;
				++editorTicket;
				editorRunning = false;
				emit editorSource.failed(QString());
			}, Qt::QueuedConnection);
			return;
		}
		editorInputs = std::make_shared<VstEditorInputs>();
		// The host answers a scale outside its range as it answers when it has no
		// editors at all, so never send one.
		const double hostScale = std::isfinite(scale)
			? std::clamp(scale, editwire::minPanelScale, editwire::maxPanelScale) : 1.0;
		QMetaObject::invokeMethod(worker, [target = worker, ticket, load = generation, file = pluginFile(),
			savedChunk = chunk, savedParameters = parameters, hostScale, inputs = editorInputs] {
			try
			{
				auto run = std::make_unique<EditorRun>();
				run->ticket = ticket;
				run->generation = load;
				run->file = file;
				run->body = stateBody(savedChunk, savedParameters);
				run->scale = hostScale;
				run->inputs = inputs;
				target->startEditor(std::move(run));
			}
			catch (...)
			{
				target->dropEditor();
				emit target->editorFailed(ticket, {}, false);
			}
		}, Qt::QueuedConnection);
	}

	void stopEditor()
	{
		if (!std::exchange(editorRunning, false))
			return;
		const quint64 ticket = editorTicket++;
		QMetaObject::invokeMethod(worker, [target = worker, ticket] {
			try
			{
				target->stopEditor(ticket);
			}
			catch (...)
			{
				target->dropEditor();
			}
		}, Qt::QueuedConnection);
	}

	void sendEditorInput(VstEditorSource::Input input, const QPoint& position, int value)
	{
		const editwire::PanelInput wireInput{wireType(input), position.x(), position.y(), value};
		// One value the wire refuses would take the whole request with it.
		if (!editorRunning || editorInputs == nullptr || !editwire::validPanelInput(wireInput))
			return;
		editorInputs->add(wireInput);
		QMetaObject::invokeMethod(worker, &EditWorker::wakeEditor, Qt::QueuedConnection);
	}

	void paintEditorPiece(const EditorPiece& piece)
	{
		QRect dirty(piece.position, piece.pixels.size());
		if (editorSource.size != piece.editor)
			dirty = QRect(QPoint(), piece.canvas);
		editorSource.size = piece.editor;
		QImage& canvas = editorSource.picture;
		// The first piece of a new size is the whole canvas.
		if (canvas.size() != piece.canvas)
			canvas = QImage(piece.canvas, QImage::Format_RGB32);
		if (canvas.isNull())
			return;
		const size_t rowBytes = static_cast<size_t>(piece.pixels.width()) * 4;
		for (int row = 0; row < piece.pixels.height(); ++row)
			std::memcpy(canvas.scanLine(piece.position.y() + row) + static_cast<size_t>(piece.position.x()) * 4,
				piece.pixels.constScanLine(row), rowBytes);
		emit editorSource.canvasChanged(dirty);
	}

	void closeEditorSource()
	{
		// The worker ends the panel with its session; nothing it still sends is
		// for this source.
		++editorTicket;
		editorRunning = false;
		emit editorSource.closed();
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
	EditorSource editorSource;
	std::shared_ptr<VstEditorInputs> editorInputs;
	// One for each start; a result with an older one is not for the view.
	quint64 editorTicket = 0;
	bool editorRunning = false;
	// The host has no editor for this library.
	bool editorRefused = false;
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
