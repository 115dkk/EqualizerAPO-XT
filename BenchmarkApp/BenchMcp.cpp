/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchMcp.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <thread>

#include <QApplication>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QTimer>

#include <io.h>
#include <windows.h>

#include "BenchRunner.h"
#include "BenchTarget.h"
#include "diagnostics/benchmark/MeasurementRecord.h"
#include "services/logging/Logging.h"
#include "version.h"

namespace
{
// Only the two older revisions have an initialize handshake. A modern
// request carries its own version, even when interleaved with legacy calls.
const QString currentVersion = QStringLiteral("2026-07-28");
const QString handshakeVersion = QStringLiteral("2025-11-25");
const QString previousVersion = QStringLiteral("2025-06-18");
const QJsonArray versions{ currentVersion, handshakeVersion, previousVersion };
const QJsonObject capabilities{ { "tools", QJsonObject() } };
constexpr auto& recordKeys = eapo::bench::recordFields;
const QString instructions = QStringLiteral(
	"Measures whether an Equalizer APO XT configuration plays on an audio device without dropouts. "
	"Nothing is played: a test signal is processed at real-time pace and each buffer's processing time is recorded. "
	"Call list_devices to choose a device, then measure. In the record, %1.%2 true means at least one "
	"buffer took longer than %3. %1.%4 means no buffer went over but the slowest used more than 80% "
	"of %3. %1.%5 means the output went over full scale. When %6 is true the run was cut "
	"short and the %1 fields say nothing. %7 lists configuration lines the engine "
	"could not use; they are left out of the measurement and of real playback. A measurement takes as long as "
	"the %8 asked for and loads this machine's CPU, so do not run two at once.")
	.arg(recordKeys.verdict, recordKeys.dropouts, recordKeys.limitMs, recordKeys.tight,
		recordKeys.clipping, recordKeys.stopped, recordKeys.skippedLines, recordKeys.seconds);

// What a client may make this process hold. A request line longer than
// maxLineBytes is refused; the reader stops reading while more than
// maxInboxBytes of lines wait for the Qt thread; calls beyond maxPendingCalls
// are answered as busy; and when replies worth maxOutboxBytes wait for a
// client that does not read them, the server ends with stalledClientExit.
constexpr qsizetype maxLineBytes = 1 << 20;
constexpr size_t maxInboxBytes = size_t(4) << 20;
constexpr size_t maxOutboxBytes = size_t(16) << 20;
constexpr qsizetype maxPendingCalls = 32;
constexpr int stalledClientExit = 4;

QJsonObject serverInfo()
{
	return { { "name", "eqapo-xt-benchmark" }, { "title", "EQ APO XT Benchmark" },
		{ "version", QString::fromStdWString(eapoDisplayVersionW()) } };
}

// The output documents have no optional fields. A non-finite measurement
// (in particular, peakDb for silence) is JSON null in recordJson.
QJsonObject objectSchema(const QJsonObject& properties)
{
	return { { "type", "object" }, { "properties", properties }, { "additionalProperties", false },
		{ "required", QJsonArray::fromStringList(properties.keys()) } };
}

QJsonObject arrayOf(const QJsonObject& items)
{
	return { { "type", "array" }, { "items", items } };
}

QJsonObject integerRange(int low, int high)
{
	return { { "type", "integer" }, { "minimum", low }, { "maximum", high } };
}

QJsonArray toolDefinitions()
{
	const QJsonObject text{ { "type", "string" } };
	const QJsonObject flag{ { "type", "boolean" } };
	const QJsonObject integer{ { "type", "integer" } };
	const QJsonObject number{ { "type", QJsonArray{ "number", "null" } } };
	const auto device = objectSchema({ { "guid", text }, { "name", text }, { "connection", text },
		{ "kind", QJsonObject{ { "enum", QJsonArray{ "endpoint", "asio", "voicemeeter" } } } },
		{ "direction", QJsonObject{ { "enum", QJsonArray{ "playback", "recording" } } } },
		{ "default", flag }, { "installed", flag } });
	const auto& f = recordKeys;
	const auto record = objectSchema({ { f.schema, QJsonObject{ { "const", 1 } } }, { f.product, text },
		{ f.measuredAt, text }, { f.configuration, text },
		{ f.device, objectSchema({ { f.guid, text }, { f.name, text }, { f.connection, text }, { f.kind, text },
			{ f.sampleRate, integer }, { f.channels, integer }, { f.bufferFrames, integer } }) },
		{ f.seconds, number }, { f.limitMs, number }, { f.stopped, flag },
		{ f.verdict, objectSchema({ { f.dropouts, flag }, { f.tight, flag }, { f.clipping, flag } }) },
		{ f.buffers, objectSchema({ { f.count, integer }, { f.overLimit, integer }, { f.meanMs, number },
			{ f.medianMs, number }, { f.p95Ms, number }, { f.p99Ms, number }, { f.slowestMs, number }, { f.fastestMs, number } }) },
		{ f.coreLoadPercent, number }, { f.peakMemoryBytes, integer }, { f.latencyFrames, integer },
		{ f.latencyFramesByChannel, arrayOf(integer) },
		{ f.output, objectSchema({ { f.peakDb, number }, { f.samplesAboveFullScale, integer } }) },
		{ f.skippedLines, arrayOf(text) }, { f.loadMs, number }, { f.bufferMs, arrayOf(number) } });
	const auto response = objectSchema({ { "saved", flag }, { "wavPath", text }, { "includeFile", text }, { "includePath", text },
		{ "includeLine", text }, { "reachedLimit", flag }, { "skippedLines", arrayOf(text) } });

	const auto frames = integerRange(16, 65536);
	auto format = objectSchema({ { "sampleRate", integerRange(8000, 768000) }, { "channels", integerRange(1, 32) },
		{ "bufferFrames", frames } });
	format["description"] = "Use this audio format instead of a device. Sample rate is in Hz.";
	QJsonObject common{
		// An assistant can measure a draft before saving it to the configuration folder.
		// Any file the user who launched BenchmarkApp can read is therefore valid here.
		{ "config", QJsonObject{ { "type", "string" }, { "description", "Configuration file path. Defaults to the installed config.txt." } } },
		{ "device", QJsonObject{ { "type", "string" }, { "description", "GUID from list_devices. Defaults to the default playback device." } } },
		{ "capture", QJsonObject{ { "type", "boolean" }, { "default", false }, { "description", "Select the recording entry for this GUID. Needs device." } } },
		{ "format", format } };
	QJsonObject measure = common;
	measure["seconds"] = QJsonObject{ { "type", "number" }, { "minimum", 1 }, { "maximum", 300 }, { "default", 10 } };
	QJsonObject override = frames;
	override["description"] = "Buffer size in frames, instead of the one the device works with.";
	measure["bufferFrames"] = override;
	QJsonObject save = common;
	save["bufferFrames"] = override;
	save["wavPath"] = QJsonObject{ { "type", "string" }, { "description", "Absolute output path ending in .wav, without % or ` in the file name. Existing names get a number, starting at (2)." } };
	save["maxSeconds"] = QJsonObject{ { "type", "number" }, { "minimum", 1 }, { "maximum", 60 }, { "default", 10 } };
	const QJsonObject exclusive{ { "required", QJsonArray{ "device", "format" } } };
	const QString loads = QStringLiteral(" VSTPlugin lines load the plug-ins they name into this process. Include lines read the files they name.");
	return {
		QJsonObject{ { "name", "list_devices" },
			{ "annotations", QJsonObject{ { "readOnlyHint", true }, { "destructiveHint", false },
				{ "idempotentHint", true }, { "openWorldHint", false } } },
			{ "description", "List playback and recording devices. installed means Equalizer APO XT processes the device." },
			{ "inputSchema", QJsonObject{ { "type", "object" }, { "additionalProperties", false } } },
			{ "outputSchema", objectSchema({ { "devices", arrayOf(device) } }) } },
		QJsonObject{ { "name", "measure" },
			{ "description", "Time a test signal through the configuration without playing sound. Returns the benchmark record." + loads },
			{ "annotations", QJsonObject{ { "readOnlyHint", false }, { "destructiveHint", true },
				{ "idempotentHint", false }, { "openWorldHint", true } } },
			{ "inputSchema", QJsonObject{ { "type", "object" }, { "properties", measure }, { "additionalProperties", false }, { "not", exclusive } } },
			{ "outputSchema", record } },
		QJsonObject{ { "name", "save_impulse_response" },
			{ "description", "Save the configuration's impulse response without replacing files. wavPath and includePath give the actual WAV and text paths. Use includeLine to load the text file from the same folder." + loads },
			{ "annotations", QJsonObject{ { "readOnlyHint", false }, { "destructiveHint", false },
				{ "idempotentHint", false }, { "openWorldHint", true } } },
			{ "inputSchema", QJsonObject{ { "type", "object" }, { "properties", save }, { "additionalProperties", false },
				{ "required", QJsonArray{ "wavPath" } }, { "not", exclusive } } },
			{ "outputSchema", response } }
	};
}

// Check the closed objects and scalar constraints used by our input schemas.
QString checkFields(const QJsonObject& fields, const QJsonObject& schema)
{
	const auto properties = schema.value("properties").toObject();
	const auto required = schema.value("required").toArray();
	for (const auto& key : required)
	{
		if (!fields.contains(key.toString()))
			return "Missing argument: " + key.toString();
	}
	for (auto it = fields.begin(); it != fields.end(); ++it)
	{
		const auto field = properties.value(it.key()).toObject();
		const auto type = field.value("type").toString();
		const auto value = it.value();
		if (field.isEmpty())
			return "Unknown argument: " + it.key();
		if (type == "object" && value.isObject())
		{
			const auto problem = checkFields(value.toObject(), field);
			if (!problem.isEmpty())
				return it.key() + ": " + problem;
			continue;
		}
		if ((type == "boolean" && value.isBool()) || (type == "string" && value.isString() && !value.toString().contains(QChar::Null)))
			continue;
		if ((type == "integer" || type == "number") && value.isDouble())
		{
			const int low = field.value("minimum").toInt();
			const int high = field.value("maximum").toInt();
			const double scalar = value.toDouble();
			if (scalar >= low && scalar <= high && (type == "number" || std::trunc(scalar) == scalar))
				continue;
			return QStringLiteral("%1 must be a %2 from %3 to %4").arg(it.key(), type).arg(low).arg(high);
		}
		return it.key() + " must be of type " + type;
	}
	return {};
}

const QJsonObject* findTool(const QString& name)
{
	static const QJsonArray tools = toolDefinitions();
	static QHash<QString, QJsonObject> byName;
	if (byName.isEmpty())
	{
		for (const auto& entry : tools)
			byName.insert(entry.toObject().value("name").toString(), entry.toObject());
	}
	const auto found = byName.constFind(name);
	return found == byName.constEnd() ? nullptr : &*found;
}

// What is wrong with the arguments of a known tool, in words the calling
// model can act on; empty when they can be used.
QString checkArguments(const QString& name, const QJsonObject& tool, const QJsonObject& args)
{
	const auto problem = checkFields(args, tool.value("inputSchema").toObject());
	if (!problem.isEmpty())
		return problem;
	const bool device = args.contains("device");
	const bool format = args.contains("format");
	if (device && format)
		return "Give either device or format, not both.";
	if (device && args.value("device").toString().trimmed().isEmpty())
		return "device must not be empty. Give a GUID from list_devices, or leave device out for the default playback device.";
	if (args.value("capture").toBool() && (!device || format))
		return "capture needs a device GUID from list_devices. Add device, or leave capture out.";
	if (name == "save_impulse_response")
	{
		// QDir also accepts drive-relative paths like C:out.wav.
		const QString path = args.value("wavPath").toString();
		const std::filesystem::path file(path.toStdWString());
		if (!file.is_absolute() || !path.endsWith(".wav", Qt::CaseInsensitive)
			|| file.relative_path().native().find_first_of(L":\r\n") != std::wstring::npos)
			return "wavPath must be an absolute path of a file ending in .wav.";
		// The line that plays the response names the file, and the
		// configuration reader expands these two characters there.
		if (file.filename().native().find_first_of(L"%`") != std::wstring::npos)
			return "The file name in wavPath must not contain % or `: the Include line for the saved response would not find the file. Choose another name.";
	}
	return {};
}

QJsonObject listDevices()
{
	QJsonArray devices;
	for (const auto& entry : BenchTarget::devices())
	{
		devices.append(QJsonObject{ { "guid", entry.guid }, { "name", entry.name }, { "connection", entry.connection },
			{ "kind", entry.kind }, { "direction", entry.capture ? "recording" : "playback" },
			{ "default", entry.isDefault }, { "installed", entry.installed } });
	}
	return { { "devices", devices } };
}

BenchTarget resolveTarget(const QJsonObject& args)
{
	const auto config = args.value("config").toString();
	const auto format = args.value("format").toObject();
	if (!format.isEmpty())
		return BenchTarget::standIn(config, format.value("sampleRate").toInt(), format.value("channels").toInt(),
			format.value("bufferFrames").toInt());
	return BenchTarget::resolve(config, args.value("device").toString(), args.value("capture").toBool());
}

// A request id, a progress token: a string, or an integer every JSON reader
// keeps exactly (up to 2^53 either way).
bool identifier(const QJsonValue& value)
{
	if (value.isString())
		return true;
	if (!value.isDouble())
		return false;
	constexpr qint64 limit = qint64(1) << 53;
	const double number = value.toDouble();
	if (std::trunc(number) != number || std::fabs(number) > double(limit))
		return false;
	// An integer just past the limit becomes the limit as a double.
	const qint64 integer = value.toInteger(0);
	return integer >= -limit && integer <= limit;
}

// 8 and 8.0 are one id.
bool sameIdentifier(const QJsonValue& first, const QJsonValue& second)
{
	if (first.isString() || second.isString())
		return first.isString() && second.isString() && first.toString() == second.toString();
	return first.toDouble() == second.toDouble();
}

// QJsonDocument reads "\q" as "q". RFC 8259 allows these escapes only, and no
// raw control character inside a string.
bool strictStrings(const QByteArray& line)
{
	bool inString = false;
	for (qsizetype index = 0; index < line.size(); ++index)
	{
		const unsigned char character = static_cast<unsigned char>(line[index]);
		if (!inString)
			inString = character == '"';
		else if (character == '"')
			inString = false;
		else if (character < 0x20)
			return false;
		else if (character == '\\')
		{
			if (++index >= line.size())
				return false;
			const char escape = line[index];
			if (escape == 'u')
			{
				if (index + 4 >= line.size())
					return false;
				for (int digit = 1; digit <= 4; ++digit)
				{
					if (!std::isxdigit(static_cast<unsigned char>(line[index + digit])))
						return false;
				}
				index += 4;
			}
			else if (escape == '\0' || std::strchr("\"\\/bfnrt", escape) == nullptr)
				return false;
		}
	}
	return true;
}

struct Request
{
	QJsonValue id;
	bool modern = false;
};

struct Call
{
	Request request;
	QString name;
	QJsonObject args;
	QJsonValue token;
	quint64 serial = 0;
};

// Writes the protocol on a thread of its own, so a client that reads slowly
// or not at all never holds up the Qt thread: cancellation, ping and the
// plug-ins' calls into that thread go on meanwhile.
class Writer
{
public:
	Writer(HANDLE outputPipe, std::function<void()> whenLost)
		: pipe(outputPipe), lost(std::move(whenLost)), thread([this] { run(); })
	{
	}

	~Writer()
	{
		close();
	}

	// False: the client has not read for so long that the allowance is used
	// up. call marks the progress messages of one call (0: none).
	bool post(const QByteArray& bytes, quint64 call)
	{
		// A record can be larger than the whole allowance (a long run in small
		// buffers). It is charged a quarter of it, so one large reply never
		// ends the server by itself while unread replies still add up.
		const size_t charge = (std::min)(size_t(bytes.size()), maxOutboxBytes / 4);
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (ending)
				return true;
			if (charged + charge > maxOutboxBytes)
				return false;
			charged += charge;
			waiting.push_back(Entry{ bytes, call, charge });
		}
		wake.notify_one();
		return true;
	}

	// Takes back the progress messages of a call that have not gone out.
	void drop(quint64 call)
	{
		std::lock_guard<std::mutex> lock(mutex);
		for (auto entry = waiting.begin(); entry != waiting.end(); )
		{
			if (entry->call == call)
			{
				charged -= entry->charge;
				entry = waiting.erase(entry);
			}
			else
				++entry;
		}
	}

	// Ends the thread. With flush, what already waits may still leave for half
	// a second; a write the client does not take is then interrupted.
	void close(bool flush = true)
	{
		if (!thread.joinable())
			return;
		{
			std::lock_guard<std::mutex> lock(mutex);
			ending = true;
		}
		wake.notify_all();
		const HANDLE handle = thread.native_handle();
		if (!flush || WaitForSingleObject(handle, 500) == WAIT_TIMEOUT)
		{
			abandoned.store(true);
			wake.notify_all();
			while (WaitForSingleObject(handle, 10) == WAIT_TIMEOUT)
				CancelIoEx(pipe, nullptr);
		}
		thread.join();
	}

private:
	struct Entry
	{
		QByteArray bytes;
		quint64 call = 0;
		size_t charge = 0;
	};

	void run()
	{
		for (;;)
		{
			Entry entry;
			{
				std::unique_lock<std::mutex> lock(mutex);
				wake.wait(lock, [this] { return ending || !waiting.empty(); });
				if (waiting.empty() || abandoned.load())
					return;
				entry = std::move(waiting.front());
				waiting.pop_front();
			}
			qsizetype offset = 0;
			while (offset < entry.bytes.size())
			{
				DWORD written = 0;
				const DWORD size = static_cast<DWORD>(qMin<qsizetype>(entry.bytes.size() - offset, 65536));
				if (abandoned.load() || !WriteFile(pipe, entry.bytes.constData() + offset, size, &written, nullptr) || written == 0)
				{
					// The pipe is gone, or the close gave up on it. Nothing
					// more is written; later messages are dropped.
					const bool closing = abandoned.load();
					{
						std::lock_guard<std::mutex> lock(mutex);
						ending = true;
					}
					if (!closing)
						lost();
					return;
				}
				offset += written;
			}
			std::lock_guard<std::mutex> lock(mutex);
			charged -= entry.charge;
		}
	}

	HANDLE pipe;
	std::function<void()> lost;
	std::mutex mutex;
	std::condition_variable wake;
	std::deque<Entry> waiting;
	size_t charged = 0;
	bool ending = false;
	std::atomic<bool> abandoned{ false };
	std::thread thread;
};

class Server : public QObject
{
public:
	explicit Server(HANDLE pipe)
		: writer(pipe, [this] { QMetaObject::invokeMethod(this, &Server::finish, Qt::QueuedConnection); })
	{
		connect(&runner, &BenchRunner::sessionFinished, this, &Server::sessionFinished);
		connect(&runner, &BenchRunner::responseFinished, this, &Server::responseFinished);
		connect(&timer, &QTimer::timeout, this, &Server::progress);
	}

	// What was queued before the end may still leave, within the writer's
	// bound, before the runner is waited for.
	~Server() override
	{
		writer.close();
	}

	void receive(const QByteArray& line);
	void refuseLine();
	void inputClosed()
	{
		// Arm the timeout on the reader: a plug-in can block Qt before
		// it receives the queued finish (audit #669 TD-159).
		runner.beginShutdown();
		QMetaObject::invokeMethod(this, &Server::finish, Qt::QueuedConnection);
	}
	void finish();

private:
	void send(const QJsonObject& message, quint64 call = 0);
	void giveUp();
	void error(const QJsonValue& id, int code, const QString& message, const QJsonObject& data = {});
	void result(const Request& request, QJsonObject body, bool cacheable = false);
	void cancel(const QJsonValue& id);
	void startNext();
	void progress();
	void sessionFinished();
	void responseFinished();
	void success(const Request& request, const QJsonObject& document, const QString& original = {});
	void failure(const Request& request, const QString& reason);

	Writer writer;
	enum class Phase { Initial, Initializing, Ready } phase = Phase::Initial;
	QQueue<Call> pending;
	Call active;
	quint64 lastSerial = 0;
	BenchTarget target;
	unsigned frames = 0;
	double total = 0;
	double lastProgress = -1;
	bool cancelled = false;
	bool closing = false;
	BenchRunner runner;
	QTimer timer;
};

// Never waits for the client: the message is handed to the writer.
void Server::send(const QJsonObject& message, quint64 call)
{
	if (!closing && !writer.post(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n', call))
		giveUp();
}

// The client sends requests and reads no replies. Holding ever more of them
// helps nobody: the measurement stops and the process ends as failed.
void Server::giveUp()
{
	closing = true;
	pending.clear();
	timer.stop();
	runner.stop();
	writer.close(false);
	LogFStatic(L"MCP: the client stopped reading replies (%u MiB of them are waiting), so the server ends",
		static_cast<unsigned>(maxOutboxBytes >> 20));
	QCoreApplication::exit(stalledClientExit);
}

void Server::refuseLine()
{
	if (!closing)
		error(QJsonValue::Null, -32600, QStringLiteral("Invalid request: a line is longer than %1 bytes").arg(maxLineBytes));
}

void Server::error(const QJsonValue& id, int code, const QString& message, const QJsonObject& data)
{
	QJsonObject fault{ { "code", code }, { "message", message } };
	if (!data.isEmpty())
		fault["data"] = data;
	send({ { "jsonrpc", "2.0" }, { "id", id }, { "error", fault } });
}

void Server::result(const Request& request, QJsonObject body, bool cacheable)
{
	if (request.modern)
	{
		body["resultType"] = "complete";
		body["_meta"] = QJsonObject{ { "io.modelcontextprotocol/serverInfo", serverInfo() } };
		if (cacheable)
		{
			body["ttlMs"] = 300000;
			body["cacheScope"] = "public";
		}
	}
	send({ { "jsonrpc", "2.0" }, { "id", request.id }, { "result", body } });
}

void Server::receive(const QByteArray& line)
{
	if (closing)
		return;
	QJsonParseError parse;
	const auto message = QJsonValue::fromJson(line, &parse).toObject();
	if (parse.error != QJsonParseError::NoError || !strictStrings(line))
		return error(QJsonValue::Null, -32700, "Parse error");
	const auto id = message.value("id");
	const auto method = message.value("method");
	if (message.value("jsonrpc") != "2.0" || !method.isString() || (!id.isUndefined() && !identifier(id)))
		return error(identifier(id) ? id : QJsonValue::Null, -32600, "Invalid request");
	const auto params = message.value("params").toObject();
	if (id.isUndefined())
	{
		if (method == "notifications/initialized" && phase == Phase::Initializing)
			phase = Phase::Ready;
		else if (method == "notifications/cancelled" && identifier(params.value("requestId"))
			&& (!params.contains("reason") || params.value("reason").isString()))
			cancel(params.value("requestId"));
		return;
	}
	if ((message.contains("params") && !message.value("params").isObject())
		|| (params.contains("_meta") && !params.value("_meta").isObject()))
		return error(id, -32602, "Expected params and _meta to be objects");
	const auto meta = params.value("_meta").toObject();
	const auto version = meta.value("io.modelcontextprotocol/protocolVersion");
	const auto clientCaps = meta.value("io.modelcontextprotocol/clientCapabilities");
	const Request request{ id, !version.isUndefined() || !clientCaps.isUndefined() };
	if (request.modern)
	{
		if (!version.isString() || !clientCaps.isObject())
			return error(id, -32602, "Provide protocolVersion and clientCapabilities in request metadata");
		if (version != currentVersion)
			return error(id, -32022, "Unsupported protocol version", { { "supported", versions }, { "requested", version } });
		if (method == "server/discover")
			return result(request, { { "supportedVersions", versions }, { "capabilities", capabilities },
				{ "instructions", instructions } }, true);
	}
	else if (method == "ping")
		return result(request, {});
	else if (method == "initialize")
	{
		const auto wanted = params.value("protocolVersion");
		const auto client = params.value("clientInfo").toObject();
		if (phase != Phase::Initial || !wanted.isString() || !params.value("capabilities").isObject()
			|| !client.value("name").isString() || !client.value("version").isString())
			return error(id, -32602, "Initialize once with protocolVersion, capabilities and clientInfo (name and version)");
		phase = Phase::Initializing;
		return result(request, { { "protocolVersion", wanted == previousVersion ? previousVersion : handshakeVersion },
			{ "capabilities", capabilities }, { "serverInfo", serverInfo() }, { "instructions", instructions } });
	}
	else if (phase != Phase::Ready || method == "server/discover")
		return error(id, -32602, "Supply MCP request metadata or complete initialize and notifications/initialized first");

	if (method == "tools/list")
	{
		if (params.contains("cursor"))
			return error(id, -32602, "Invalid cursor: all tools are returned in one page");
		return result(request, { { "tools", toolDefinitions() } }, true);
	}
	if (method != "tools/call")
		return error(id, -32601, "Method not found");
	const auto name = params.value("name");
	const auto token = meta.value("progressToken");
	if (!name.isString() || (params.contains("arguments") && !params.value("arguments").isObject())
		|| (!token.isUndefined() && !identifier(token)))
		return error(id, -32602, "Expected a tool name, optional arguments object and optional string or integer progressToken");
	const QJsonObject* tool = findTool(name.toString());
	if (tool == nullptr)
		return error(id, -32602, "Unknown tool: " + name.toString());
	// From here on the call is a tool's to answer: what is wrong with its
	// arguments, or that too much is waiting, is a result the model can act
	// on, sent at once under this call's id whatever else is running.
	const auto args = params.value("arguments").toObject();
	const QString problem = checkArguments(name.toString(), *tool, args);
	if (!problem.isEmpty())
		return failure(request, problem);
	if (pending.size() >= maxPendingCalls)
		return failure(request, QStringLiteral("busy: %1 measurements are already queued. Wait for their results, then call again.")
			.arg(pending.size()));
	pending.enqueue({ request, name.toString(), args, token, ++lastSerial });
	startNext();
}

void Server::cancel(const QJsonValue& id)
{
	if (runner.busy() && sameIdentifier(active.request.id, id))
	{
		cancelled = true;
		timer.stop();
		runner.stop();
		// Progress that has not left yet would be a message after the cancellation.
		writer.drop(active.serial);
	}
	else
		pending.removeIf([&id](const Call& call) { return sameIdentifier(call.request.id, id); });
}

// stdin reached its end: that is the client's shutdown. Replies still owed
// are dropped, as the transport says of a closed stream; only what is already
// queued for writing may still leave (see Writer::close).
void Server::finish()
{
	if (closing)
		return;
	closing = true;
	pending.clear();
	timer.stop();
	runner.stop();
	QCoreApplication::quit();
}

void Server::success(const Request& request, const QJsonObject& document, const QString& original)
{
	const QString text = original.isEmpty() ? QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Compact)) : original;
	result(request, { { "content", QJsonArray{ QJsonObject{ { "type", "text" }, { "text", text } } } },
		{ "structuredContent", document }, { "isError", false } });
}

void Server::failure(const Request& request, const QString& reason)
{
	result(request, { { "content", QJsonArray{ QJsonObject{ { "type", "text" }, { "text", reason } } } },
		{ "isError", true } });
}

void Server::startNext()
{
	while (!closing && !runner.busy() && !pending.isEmpty())
	{
		active = pending.dequeue();
		cancelled = false;
		lastProgress = -1;
		if (active.name == "list_devices")
		{
			success(active.request, listDevices());
			continue;
		}
		target = resolveTarget(active.args);
		if (!target.deviceFound)
		{
			failure(active.request, "Device not found. Call list_devices and check the GUID and capture direction, or use format.");
			continue;
		}
		if (target.configPath.isEmpty())
		{
			failure(active.request, "No installed config.txt was found. Set config to a readable configuration file.");
			continue;
		}
		frames = active.args.contains("bufferFrames") ? unsigned(active.args.value("bufferFrames").toInt()) : target.defaultBufferFrames();
		if (active.name == "measure")
		{
			total = active.args.value("seconds").toDouble(10);
			const double frameCount = total * target.setup.sampleRate;
			if (frameCount < frames)
			{
				failure(active.request, "No whole audio buffer fits. Increase seconds or reduce bufferFrames.");
				continue;
			}
			// The sweep and the output each hold the entire run, and the
			// measuring loop indexes interleaved samples with unsigned offsets.
			const double samples = frameCount * target.setup.inputChannelCount;
			MEMORYSTATUSEX memory{};
			memory.dwLength = sizeof(memory);
			if (samples > std::numeric_limits<unsigned>::max() || (GlobalMemoryStatusEx(&memory)
				&& samples * 2 * sizeof(float) > static_cast<double>(memory.ullAvailPhys)))
			{
				failure(active.request, "The audio buffers are too large for this machine. Reduce seconds, sampleRate or channels.");
				continue;
			}
			runner.startSession(target.sessionRequest(frames, total));
		}
		else
		{
			total = 100;
			runner.startResponse(target.impulseRequest(frames, active.args.value("maxSeconds").toDouble(10)),
				active.args.value("wavPath").toString(), BenchRunner::SaveMode::NewFiles);
		}
		if (!active.token.isUndefined())
		{
			timer.start(250);
			progress();
		}
	}
}

void Server::progress()
{
	if (closing || cancelled || active.token.isUndefined())
		return;
	const double done = active.name == "measure"
		? double(runner.live().buffersDone) * frames / target.setup.sampleRate : runner.responseProgress() * 100;
	const double value = qBound(0.0, done, total);
	if (value <= lastProgress)
		return;
	lastProgress = value;
	send({ { "jsonrpc", "2.0" }, { "method", "notifications/progress" },
		{ "params", QJsonObject{ { "progressToken", active.token }, { "progress", value }, { "total", total } } } }, active.serial);
}

void Server::sessionFinished()
{
	timer.stop();
	// Modern stdio forbids all further messages after cancellation. Legacy
	// clients can still collect the window's partial measurement record.
	if (!closing && !(cancelled && active.request.modern))
	{
		const auto& measured = runner.session();
		if (!measured.loaded && !measured.stopped)
		{
			const auto reason = measured.loadFailure.line > 0 ? eapo::bench::describeLine(measured.loadFailure) : measured.loadError;
			failure(active.request, "Check the configuration file and retry: " + QString::fromStdWString(reason));
		}
		else
		{
			progress();
			const auto subject = target.recordSubject(frames, total, QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
			const auto json = QByteArray::fromStdString(eapo::bench::recordJson(subject, measured));
			success(active.request, QJsonDocument::fromJson(json).object(), QString::fromUtf8(json));
		}
	}
	startNext();
}

void Server::responseFinished()
{
	timer.stop();
	if (!closing && !(cancelled && active.request.modern))
	{
		const auto& response = runner.response();
		if (response.saved)
		{
			progress();
			QJsonArray skipped;
			for (const auto& note : response.skippedLines)
				skipped.append(QString::fromStdWString(eapo::bench::describeLine(note)));
			success(active.request, { { "saved", true }, { "wavPath", response.wavPath }, { "includeFile", response.includeName },
				{ "includePath", response.includePath },
				{ "includeLine", "Include: " + response.includeName }, { "reachedLimit", response.reachedLimit }, { "skippedLines", skipped } });
		}
		else if (response.stopped)
			failure(active.request, "Saving was cancelled. Retry to generate the impulse response.");
		else if (response.tooLong)
			failure(active.request, "The impulse response is too long to play. Lower maxSeconds.");
		else if (response.diskFull && response.requiredBytes != 0)
			failure(active.request, QStringLiteral("Saving needs %1 bytes free. Free space or use a different drive.").arg(response.requiredBytes));
		else if (response.diskFull)
			failure(active.request, "Not enough disk space. Free space or use a different drive.");
		else
			failure(active.request, "Check the configuration and WAV destination, then retry: " + response.error);
	}
	startNext();
}

// Lines the reader has handed to the Qt thread and that thread has not yet
// dealt with.
struct Inbox
{
	std::mutex mutex;
	std::condition_variable_any room;
	size_t bytes = 0;
};

// Win32 handles work even if the GUI subsystem has no CRT stdin. ReadFile
// returns available pipe bytes without waiting to fill the whole buffer.
// Each byte is looked at once; a line past maxLineBytes is not kept, and is
// refused when its end arrives.
void readLines(std::stop_token stop, Server& server, Inbox& inbox)
{
	const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	// Waits while too much is outstanding: the pipe then fills and the client
	// waits in turn, so nothing grows here whatever is sent.
	const auto post = [&](const QByteArray& line, bool oversized) {
		const size_t charge = size_t(line.size()) + 64;
		{
			std::unique_lock<std::mutex> lock(inbox.mutex);
			if (!inbox.room.wait(lock, stop, [&inbox] { return inbox.bytes <= maxInboxBytes; }))
				return;
			inbox.bytes += charge;
		}
		QMetaObject::invokeMethod(&server, [&server, &inbox, line, oversized, charge]() {
			if (oversized)
				server.refuseLine();
			else
				server.receive(line);
			{
				std::lock_guard<std::mutex> lock(inbox.mutex);
				inbox.bytes -= charge;
			}
			inbox.room.notify_one();
		}, Qt::QueuedConnection);
	};

	QByteArray line;
	bool oversized = false;
	char bytes[8192];
	DWORD count = 0;
	while (!stop.stop_requested() && ReadFile(input, bytes, sizeof(bytes), &count, nullptr) && count != 0)
	{
		for (DWORD position = 0; position < count; )
		{
			const void* newline = std::memchr(bytes + position, '\n', count - position);
			const DWORD end = newline != nullptr ? static_cast<DWORD>(static_cast<const char*>(newline) - bytes) : count;
			if (!oversized && line.size() + qsizetype(end - position) > maxLineBytes)
			{
				oversized = true;
				line = QByteArray();
			}
			if (!oversized)
				line.append(bytes + position, qsizetype(end - position));
			if (newline == nullptr)
				break;
			post(line, oversized);
			line = QByteArray();
			oversized = false;
			position = end + 1;
		}
	}
	server.inputClosed();
}
}

BenchMcp::~BenchMcp()
{
	if (output != nullptr)
		CloseHandle(output);
}

bool BenchMcp::reserveOutput()
{
	const HANDLE process = GetCurrentProcess();
	if (!DuplicateHandle(process, GetStdHandle(STD_OUTPUT_HANDLE), process, &output, 0, FALSE, DUPLICATE_SAME_ACCESS))
		return false;
	FILE* sink = nullptr;
	if (freopen_s(&sink, "NUL", "wb", stdout) != 0 || _fileno(sink) != 1)
		return false;
	return SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(1))) != FALSE;
}

int BenchMcp::run(QApplication& app) const
{
	app.setQuitOnLastWindowClosed(false);
	Inbox inbox;
	Server server(output);
	std::jthread reader([&](std::stop_token stop) { readLines(stop, server, inbox); });
	const int status = app.exec();
	// Normally the reader has already seen EOF. If the server ended first,
	// interrupt a pending read as well, including one just about to start.
	// The reader is gone before the server it posts to.
	reader.request_stop();
	while (WaitForSingleObject(reader.native_handle(), 10) == WAIT_TIMEOUT)
		CancelSynchronousIo(reader.native_handle());
	reader.join();
	return status;
}
