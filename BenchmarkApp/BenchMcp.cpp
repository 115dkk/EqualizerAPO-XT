/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchMcp.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <semaphore>
#include <thread>

#include <QApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QTimer>

#include <io.h>
#include <windows.h>

#include "BenchRunner.h"
#include "BenchTarget.h"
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
const QString instructions = QStringLiteral(
	"Measures whether an Equalizer APO XT configuration plays on an audio device without dropouts. "
	"Nothing is played: a test signal is processed at real-time pace and each buffer's processing time is recorded. "
	"Call list_devices to choose a device, then measure. In the record, verdict.dropouts true means at least one "
	"buffer took longer than limitMs; verdict.tight means the slowest buffer used more than 80% of it; "
	"verdict.clipping means the output went over full scale. skippedLines lists configuration lines the engine "
	"could not use; they are left out of the measurement and of real playback. A measurement takes as long as "
	"the seconds asked for and loads this machine's CPU, so do not run two at once.");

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
	const auto record = objectSchema({ { "schema", QJsonObject{ { "const", 1 } } }, { "product", text },
		{ "measuredAt", text }, { "configuration", text },
		{ "device", objectSchema({ { "guid", text }, { "name", text }, { "connection", text }, { "kind", text },
			{ "sampleRate", integer }, { "channels", integer }, { "bufferFrames", integer } }) },
		{ "seconds", number }, { "limitMs", number }, { "stopped", flag },
		{ "verdict", objectSchema({ { "dropouts", flag }, { "tight", flag }, { "clipping", flag } }) },
		{ "buffers", objectSchema({ { "count", integer }, { "overLimit", integer }, { "meanMs", number },
			{ "medianMs", number }, { "p95Ms", number }, { "p99Ms", number }, { "slowestMs", number }, { "fastestMs", number } }) },
		{ "coreLoadPercent", number }, { "peakMemoryBytes", integer }, { "latencyFrames", integer },
		{ "latencyFramesByChannel", arrayOf(integer) },
		{ "output", objectSchema({ { "peakDb", number }, { "samplesAboveFullScale", integer } }) },
		{ "skippedLines", arrayOf(text) }, { "loadMs", number }, { "bufferMs", arrayOf(number) } });
	const auto response = objectSchema({ { "saved", flag }, { "wavPath", text }, { "includeFile", text },
		{ "includeLine", text }, { "reachedLimit", flag }, { "skippedLines", arrayOf(text) } });

	const auto frames = integerRange(16, 65536);
	auto format = objectSchema({ { "sampleRate", integerRange(8000, 768000) }, { "channels", integerRange(1, 32) },
		{ "bufferFrames", frames } });
	format["description"] = "Use this audio format instead of a device. Sample rate is in Hz.";
	QJsonObject common{
		{ "config", QJsonObject{ { "type", "string" }, { "description", "Configuration file path. Defaults to the installed config.txt." } } },
		{ "device", QJsonObject{ { "type", "string" }, { "description", "GUID from list_devices. Defaults to the default playback device." } } },
		{ "capture", QJsonObject{ { "type", "boolean" }, { "default", false }, { "description", "Select the recording entry for this GUID." } } },
		{ "format", format } };
	QJsonObject measure = common;
	measure["seconds"] = QJsonObject{ { "type", "number" }, { "minimum", 1 }, { "maximum", 300 }, { "default", 10 } };
	measure["bufferFrames"] = frames;
	QJsonObject save = common;
	save["wavPath"] = QJsonObject{ { "type", "string" }, { "description", "Absolute output path ending in .wav. Replaces an existing WAV." } };
	save["maxSeconds"] = QJsonObject{ { "type", "number" }, { "minimum", 1 }, { "maximum", 60 }, { "default", 10 } };
	const QJsonObject exclusive{ { "required", QJsonArray{ "device", "format" } } };
	return {
		QJsonObject{ { "name", "list_devices" },
			{ "description", "List playback and recording devices. installed means Equalizer APO XT processes the device." },
			{ "inputSchema", QJsonObject{ { "type", "object" }, { "additionalProperties", false } } },
			{ "outputSchema", objectSchema({ { "devices", arrayOf(device) } }) } },
		QJsonObject{ { "name", "measure" },
			{ "description", "Time a test signal through the configuration without playing sound. Returns the benchmark record. bufferFrames overrides the buffer size." },
			{ "inputSchema", QJsonObject{ { "type", "object" }, { "properties", measure }, { "additionalProperties", false }, { "not", exclusive } } },
			{ "outputSchema", record } },
		QJsonObject{ { "name", "save_impulse_response" },
			{ "description", "Save the configuration's impulse response as a WAV and a companion text file. Use includeLine to load that file from the same folder." },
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

QString checkArguments(const QString& name, const QJsonObject& args)
{
	static const auto tools = toolDefinitions();
	for (const auto& entry : tools)
	{
		const auto tool = entry.toObject();
		if (tool.value("name") != name)
			continue;
		const auto problem = checkFields(args, tool.value("inputSchema").toObject());
		if (!problem.isEmpty())
			return problem;
		if (args.contains("device") && args.contains("format"))
			return "Choose either device or format, not both";
		if (name == "save_impulse_response")
		{
			// QDir also accepts drive-relative paths like C:out.wav.
			const QString path = args.value("wavPath").toString();
			const std::filesystem::path file(path.toStdWString());
			if (!file.is_absolute() || !path.endsWith(".wav", Qt::CaseInsensitive)
				|| file.relative_path().native().find_first_of(L":\r\n") != std::wstring::npos)
				return "Use an absolute wavPath ending in .wav";
		}
		return {};
	}
	return "Unknown tool: " + name;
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

bool identifier(const QJsonValue& value)
{
	return value.isString() || (value.isDouble() && std::trunc(value.toDouble()) == value.toDouble());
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
};

class Server : public QObject
{
public:
	explicit Server(HANDLE pipe) : output(pipe)
	{
		connect(&runner, &BenchRunner::sessionFinished, this, &Server::sessionFinished);
		connect(&runner, &BenchRunner::responseFinished, this, &Server::responseFinished);
		connect(&timer, &QTimer::timeout, this, &Server::progress);
	}

	void receive(const QByteArray& line);
	void finish();

private:
	void send(const QJsonObject& message);
	void error(const QJsonValue& id, int code, const QString& message, const QJsonObject& data = {});
	void result(const Request& request, QJsonObject body, bool cacheable = false);
	void cancel(const QJsonValue& id);
	void startNext();
	void progress();
	void sessionFinished();
	void responseFinished();
	void success(const QJsonObject& document, const QString& original = {});
	void failure(const QString& reason);

	HANDLE output;
	enum class Phase { Initial, Initializing, Ready } phase = Phase::Initial;
	QQueue<Call> pending;
	Call active;
	BenchTarget target;
	unsigned frames = 0;
	double total = 0;
	double lastProgress = -1;
	bool cancelled = false;
	bool closing = false;
	BenchRunner runner;
	QTimer timer;
};

void Server::send(const QJsonObject& message)
{
	const QByteArray bytes = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
	qsizetype offset = 0;
	while (offset < bytes.size())
	{
		DWORD written = 0;
		const DWORD size = static_cast<DWORD>(qMin<qsizetype>(bytes.size() - offset, 65536));
		if (!WriteFile(output, bytes.constData() + offset, size, &written, nullptr) || written == 0)
		{
			finish();
			return;
		}
		offset += written;
	}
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
	if (parse.error != QJsonParseError::NoError)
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
	const auto args = params.value("arguments").toObject();
	const QString problem = checkArguments(name.toString(), args);
	if (!problem.isEmpty())
		return error(id, -32602, problem);
	pending.enqueue({ request, name.toString(), args, token });
	startNext();
}

void Server::cancel(const QJsonValue& id)
{
	if (runner.busy() && active.request.id == id)
	{
		cancelled = true;
		timer.stop();
		runner.stop();
	}
	else
		pending.removeIf([&id](const Call& call) { return call.request.id == id; });
}

void Server::finish()
{
	closing = true;
	pending.clear();
	timer.stop();
	runner.stop();
	QCoreApplication::quit();
}

void Server::success(const QJsonObject& document, const QString& original)
{
	const QString text = original.isEmpty() ? QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Compact)) : original;
	result(active.request, { { "content", QJsonArray{ QJsonObject{ { "type", "text" }, { "text", text } } } },
		{ "structuredContent", document }, { "isError", false } });
}

void Server::failure(const QString& reason)
{
	result(active.request, { { "content", QJsonArray{ QJsonObject{ { "type", "text" }, { "text", reason } } } },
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
			success(listDevices());
			continue;
		}
		target = resolveTarget(active.args);
		if (!target.deviceFound)
		{
			failure("Device not found. Call list_devices and check the GUID and capture direction, or use format.");
			continue;
		}
		if (target.configPath.isEmpty())
		{
			failure("No installed config.txt was found. Set config to a readable configuration file.");
			continue;
		}
		frames = active.args.contains("bufferFrames") ? unsigned(active.args.value("bufferFrames").toInt()) : target.bufferFrames();
		if (active.name == "measure")
		{
			total = active.args.value("seconds").toDouble(10);
			const double frameCount = total * target.setup.sampleRate;
			if (frameCount < frames)
			{
				failure("No whole audio buffer fits. Increase seconds or reduce bufferFrames.");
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
				failure("The audio buffers are too large for this machine. Reduce seconds, sampleRate or channels.");
				continue;
			}
			runner.startSession(target.sessionRequest(frames, total));
		}
		else
		{
			total = 100;
			runner.startResponse(target.impulseRequest(frames, active.args.value("maxSeconds").toDouble(10)),
				active.args.value("wavPath").toString());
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
		{ "params", QJsonObject{ { "progressToken", active.token }, { "progress", value }, { "total", total } } } });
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
			failure("Check the configuration file and retry: " + QString::fromStdWString(reason));
		}
		else
		{
			progress();
			const auto subject = target.recordSubject(frames, total, QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
			const auto json = QByteArray::fromStdString(eapo::bench::recordJson(subject, measured));
			success(QJsonDocument::fromJson(json).object(), QString::fromUtf8(json));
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
			success({ { "saved", true }, { "wavPath", active.args.value("wavPath") }, { "includeFile", response.includeName },
				{ "includeLine", "Include: " + response.includeName }, { "reachedLimit", response.reachedLimit }, { "skippedLines", skipped } });
		}
		else if (response.stopped)
			failure("Saving was cancelled. Retry to generate the impulse response.");
		else if (response.tooLong)
			failure("The impulse response is too long to play. Lower maxSeconds.");
		else if (response.diskFull && response.requiredBytes != 0)
			failure(QStringLiteral("Saving needs %1 bytes free. Free space or use a different drive.").arg(response.requiredBytes));
		else if (response.diskFull)
			failure("Not enough disk space. Free space or use a different drive.");
		else
			failure("Check the configuration and WAV destination, then retry: " + response.error);
	}
	startNext();
}

// Win32 handles work even if the GUI subsystem has no CRT stdin. ReadFile
// returns available pipe bytes without waiting to fill the whole buffer.
void readLines(std::stop_token stop, Server& server)
{
	const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	QByteArray partial;
	char bytes[8192];
	DWORD count = 0;
	while (!stop.stop_requested() && ReadFile(input, bytes, sizeof(bytes), &count, nullptr) && count != 0)
	{
		partial.append(bytes, count);
		qsizetype start = 0;
		for (;;)
		{
			const auto newline = partial.indexOf('\n', start);
			if (newline < 0)
				break;
			QMetaObject::invokeMethod(&server, [&server, line = partial.sliced(start, newline - start)]() {
				server.receive(line);
			}, Qt::QueuedConnection);
			start = newline + 1;
		}
		partial.remove(0, start);
	}
	QMetaObject::invokeMethod(&server, &Server::finish, Qt::QueuedConnection);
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
	Server server(output);
	std::binary_semaphore exited(0);
	std::jthread reader([&](std::stop_token stop) {
		readLines(stop, server);
		// EOF may mean the client stopped draining stdout too. Give the
		// last reply time to leave, then unblock only our private pipe.
		while (!exited.try_acquire_for(std::chrono::milliseconds(250)))
			CancelIoEx(output, nullptr);
	});
	const int status = app.exec();
	exited.release();
	// Normally the reader has already seen EOF. If stdout broke first,
	// interrupt a pending read as well, including one just about to start.
	reader.request_stop();
	while (WaitForSingleObject(reader.native_handle(), 10) == WAIT_TIMEOUT)
		CancelSynchronousIo(reader.native_handle());
	return status;
}
