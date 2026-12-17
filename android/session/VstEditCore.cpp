// SPDX-License-Identifier: GPL-2.0-or-later
#include "VstEditCore.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "text/WideString.h"
#ifdef EAPO_VST_WINE_HOST
#include "vst/winehost/HostEditClient.h"
#endif

namespace eapo::session
{
namespace
{
using eapo::vst::editwire::ReplyStatus;

void appendU32(std::vector<uint8_t>& bytes, uint32_t value)
{
	for (unsigned shift = 0; shift < 32; shift += 8)
		bytes.push_back(static_cast<uint8_t>(value >> shift));
}

void appendU64(std::vector<uint8_t>& bytes, uint64_t value)
{
	for (unsigned shift = 0; shift < 64; shift += 8)
		bytes.push_back(static_cast<uint8_t>(value >> shift));
}

uint32_t readU32(std::span<const uint8_t> bytes)
{
	uint32_t value = 0;
	for (unsigned index = 0; index < 4; ++index)
		value |= static_cast<uint32_t>(bytes[index]) << (index * 8);
	return value;
}

uint64_t readU64(std::span<const uint8_t> bytes)
{
	uint64_t value = 0;
	for (unsigned index = 0; index < 8; ++index)
		value |= static_cast<uint64_t>(bytes[index]) << (index * 8);
	return value;
}

std::u16string toWireText(std::wstring_view value)
{
	std::u16string result;
	result.reserve(value.size());
	for (wchar_t wide : value)
	{
		char32_t codePoint = static_cast<char32_t>(wide);
		if constexpr (sizeof(wchar_t) == 2)
		{
			result.push_back(static_cast<char16_t>(wide));
			continue;
		}
		if (codePoint > 0x10ffff || (codePoint >= 0xd800 && codePoint <= 0xdfff))
			codePoint = 0xfffd;
		if (codePoint <= 0xffff)
			result.push_back(static_cast<char16_t>(codePoint));
		else
		{
			codePoint -= 0x10000;
			result.push_back(static_cast<char16_t>(0xd800 + (codePoint >> 10)));
			result.push_back(static_cast<char16_t>(0xdc00 + (codePoint & 0x3ff)));
		}
	}
	return result;
}

std::string fromWireText(std::u16string_view value)
{
	std::string bytes;
	bytes.reserve(value.size() * 2);
	for (char16_t unit : value)
	{
		bytes.push_back(static_cast<char>(unit));
		bytes.push_back(static_cast<char>(unit >> 8));
	}
	return text::toUtf8(text::fromUtf16Le(bytes));
}

std::u16string errorText(const char* message)
{
	return toWireText(text::fromUtf8(message != nullptr ? message : "Plug-in edit failed"));
}

std::vector<uint8_t> reply(ReplyStatus status, std::span<const uint8_t> payload)
{
	std::vector<uint8_t> result;
	result.reserve(4 + payload.size());
	appendU32(result, static_cast<uint32_t>(status));
	result.insert(result.end(), payload.begin(), payload.end());
	return result;
}

std::vector<uint8_t> failure(ReplyStatus status, const char* message)
{
	auto payload = eapo::vst::editwire::encodeFailure(errorText(message));
	if (!payload)
	{
		status = ReplyStatus::PluginFailed;
		payload = eapo::vst::editwire::encodeFailure(u"The edit failure message is too large");
	}
	return reply(status, *payload);
}

std::vector<uint8_t> encodingFailure()
{
	return failure(ReplyStatus::PluginFailed, "The plug-in returned too much edit data");
}

std::optional<ReplyStatus> statusOf(std::span<const uint8_t> bytes)
{
	if (bytes.size() < 4)
		return std::nullopt;
	const uint32_t status = readU32(bytes.first(4));
	if (status > static_cast<uint32_t>(ReplyStatus::Unsupported))
		return std::nullopt;
	return static_cast<ReplyStatus>(status);
}

std::string failureMessage(std::span<const uint8_t> bytes)
{
	if (bytes.size() < 4)
		return "The edit self-test returned a malformed reply";
	const auto message = eapo::vst::editwire::decodeFailure(bytes.subspan(4));
	return message ? fromWireText(*message) : "The edit self-test returned a malformed failure";
}

void writeJsonString(std::ostream& output, std::string_view value)
{
	output << '"';
	for (unsigned char character : value)
	{
		switch (character)
		{
		case '"': output << "\\\""; break;
		case '\\': output << "\\\\"; break;
		case '\b': output << "\\b"; break;
		case '\f': output << "\\f"; break;
		case '\n': output << "\\n"; break;
		case '\r': output << "\\r"; break;
		case '\t': output << "\\t"; break;
		default:
			if (character < 0x20)
				output << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
					<< static_cast<unsigned>(character) << std::dec;
			else
				output << static_cast<char>(character);
		}
	}
	output << '"';
}
}

class VstEditCore::Impl
{
public:
	Impl(VstEditClientFactory factory, std::function<int64_t()> nowMs, Limits limits)
		: factory(std::move(factory)), nowMs(std::move(nowMs)), limits(limits)
	{
		if (!this->nowMs)
			throw std::invalid_argument("The edit session clock is missing");
	}

	~Impl()
	{
		for (auto& [handle, session] : sessions)
		{
			(void)handle;
			session.client->close();
		}
	}

	std::vector<uint8_t> open(const std::wstring& library, const std::wstring& body,
		double sampleRate, uint32_t channels)
	{
		std::lock_guard opening(openMutex);
		std::unique_lock lock(mutex);
		return openSession(lock, library, body, sampleRate, channels);
	}

	std::vector<uint8_t> list(uint64_t handle)
	{
		std::lock_guard lock(mutex);
		return listLocked(handle);
	}

	std::vector<uint8_t> set(uint64_t handle, uint32_t id, double normalized)
	{
		std::lock_guard lock(mutex);
		return setLocked(handle, id, normalized);
	}

	std::vector<uint8_t> read(uint64_t handle)
	{
		std::lock_guard lock(mutex);
		return readLocked(handle);
	}

	std::vector<uint8_t> close(uint64_t handle)
	{
		std::lock_guard lock(mutex);
		return closeLocked(handle);
	}

	size_t sweep()
	{
		std::lock_guard lock(mutex);
		const int64_t now = nowMs();
		for (auto iterator = sessions.begin(); iterator != sessions.end();)
		{
			const int64_t last = iterator->second.lastUseMs;
			const bool expired = limits.idleMs < 0 || (now > last && now - last > limits.idleMs);
			if (expired)
			{
				iterator->second.client->close();
				iterator = sessions.erase(iterator);
			}
			else
				++iterator;
		}
		return sessions.size();
	}

	std::string selfTest(const std::wstring& library)
	{
		std::lock_guard opening(openMutex);
		std::unique_lock lock(mutex);
		bool opened = false;
		std::string name;
		size_t parameterCount = 0;
		size_t writableCount = 0;
		std::optional<uint32_t> setId;
		std::optional<double> setValue;
		std::string setDisplay;
		size_t readChars = 0;
		std::optional<ReplyStatus> errorStatus;
		std::string errorMessage;
		uint64_t handle = 0;

		auto failMalformed = [&] {
			errorStatus = ReplyStatus::PluginFailed;
			errorMessage = "The edit self-test returned a malformed reply";
		};
		auto acceptFailure = [&](std::span<const uint8_t> response) {
			const auto status = statusOf(response);
			if (!status || *status == ReplyStatus::Ok)
			{
				failMalformed();
				return;
			}
			errorStatus = *status;
			errorMessage = failureMessage(response);
		};

		const auto openedReply = openSession(lock, library, L"", 48000.0, 2);
		const auto openStatus = statusOf(openedReply);
		if (!openStatus)
			failMalformed();
		else if (*openStatus != ReplyStatus::Ok)
			acceptFailure(openedReply);
		else if (openedReply.size() < 12)
			failMalformed();
		else
		{
			handle = readU64(std::span(openedReply).subspan(4, 8));
			const auto decodedName = eapo::vst::editwire::decodeOpenReply(std::span(openedReply).subspan(12));
			if (handle == 0 || !decodedName)
				failMalformed();
			else
			{
				opened = true;
				name = fromWireText(*decodedName);
			}
		}

		std::vector<eapo::vst::editwire::Parameter> parameters;
		if (!errorStatus)
		{
			const auto listedReply = listLocked(handle);
			const auto listedStatus = statusOf(listedReply);
			if (!listedStatus)
				failMalformed();
			else if (*listedStatus != ReplyStatus::Ok)
				acceptFailure(listedReply);
			else
			{
				const auto decoded = eapo::vst::editwire::decodeListReply(std::span(listedReply).subspan(4));
				if (!decoded)
					failMalformed();
				else
					parameters = *decoded;
			}
		}

		const eapo::vst::editwire::Parameter* writable = nullptr;
		if (!errorStatus)
		{
			parameterCount = parameters.size();
			for (const auto& parameter : parameters)
			{
				const bool canWrite = (parameter.flags & eapo::vst::editwire::parameterFlagWritable) != 0
					&& (parameter.flags & (eapo::vst::editwire::parameterFlagReadOnly
						| eapo::vst::editwire::parameterFlagHidden)) == 0;
				if (canWrite)
				{
					++writableCount;
					if (writable == nullptr)
						writable = &parameter;
				}
			}
			if (writable != nullptr)
			{
				setId = writable->id;
				const double wanted = std::abs(writable->value - 0.25) <= 0.01 ? 0.75 : 0.25;
				const auto setReply = setLocked(handle, writable->id, wanted);
				const auto setStatus = statusOf(setReply);
				if (!setStatus)
					failMalformed();
				else if (*setStatus != ReplyStatus::Ok)
					acceptFailure(setReply);
				else
				{
					const auto decoded = eapo::vst::editwire::decodeSetReply(std::span(setReply).subspan(4));
					if (!decoded || !std::isfinite(decoded->value))
						failMalformed();
					else
					{
						setValue = decoded->value;
						setDisplay = fromWireText(decoded->display);
					}
				}
			}
		}

		// failMalformed and acceptFailure set errorStatus by reference inside the block above.
		// cppcheck-suppress duplicateCondition
		if (!errorStatus)
		{
			const auto readReply = readLocked(handle);
			const auto readStatus = statusOf(readReply);
			if (!readStatus)
				failMalformed();
			else if (*readStatus != ReplyStatus::Ok)
				acceptFailure(readReply);
			else
			{
				const auto decoded = eapo::vst::editwire::decodeReadReply(std::span(readReply).subspan(4));
				if (!decoded)
					failMalformed();
				else
					readChars = decoded->size();
			}
		}
		if (handle != 0)
			(void)closeLocked(handle);

		std::ostringstream output;
		output.imbue(std::locale::classic());
		output << std::boolalpha << std::setprecision(17) << "{\"opened\":" << opened << ",\"name\":";
		writeJsonString(output, name);
		output << ",\"parameters\":" << parameterCount << ",\"writable\":" << writableCount
			<< ",\"setId\":";
		if (setId) output << *setId; else output << "null";
		output << ",\"setValue\":";
		if (setValue) output << *setValue; else output << "null";
		output << ",\"setDisplay\":";
		writeJsonString(output, setDisplay);
		output << ",\"readChars\":" << readChars;
		if (errorStatus)
		{
			output << ",\"error\":{\"status\":" << static_cast<uint32_t>(*errorStatus)
				<< ",\"message\":";
			writeJsonString(output, errorMessage);
			output << '}';
		}
		output << '}';
		return output.str();
	}

private:
	struct Session
	{
		std::unique_ptr<VstEditClient> client;
		int64_t lastUseMs = 0;
		uint64_t useOrder = 0;
	};

	using SessionIterator = std::map<uint64_t, Session>::iterator;

	std::vector<uint8_t> openSession(std::unique_lock<std::mutex>& lock, const std::wstring& library,
		const std::wstring& body, double sampleRate, uint32_t channels)
	{
		if (!factory)
			return unsupportedReply();
		if (limits.maxSessions == 0)
			return failure(ReplyStatus::Unsupported, "Windows plug-in edit sessions are disabled");
		if (sessions.size() >= limits.maxSessions)
		{
			auto oldest = (std::min_element)(sessions.begin(), sessions.end(), [](const auto& left, const auto& right) {
				return left.second.useOrder < right.second.useOrder;
			});
			remove(oldest);
		}

		// audit #669 TD-138: openMutex serializes admission, including the LRU
		// eviction above. Only completed opens get a handle. The other sessions
		// need the map mutex while the factory and Open wait for Wine.
		lock.unlock();
		std::unique_ptr<VstEditClient> client;
		try
		{
			client = factory();
			if (!client)
				return unsupportedReply();
			const std::u16string name = client->open(library, body, sampleRate, channels);
			const auto namePayload = eapo::vst::editwire::encodeOpenReply(name);
			if (!namePayload)
			{
				client->close();
				return encodingFailure();
			}
			lock.lock();
			if (nextHandle == 0)
			{
				client->close();
				return failure(ReplyStatus::PluginFailed, "The edit session handle space is exhausted");
			}
			const uint64_t handle = nextHandle;
			nextHandle = handle == (std::numeric_limits<uint64_t>::max)() ? 0 : handle + 1;
			std::vector<uint8_t> payload;
			payload.reserve(8 + namePayload->size());
			appendU64(payload, handle);
			payload.insert(payload.end(), namePayload->begin(), namePayload->end());
			Session session{std::move(client), nowMs(), ++useCounter};
			sessions.emplace(handle, std::move(session));
			return reply(ReplyStatus::Ok, payload);
		}
#ifdef EAPO_VST_WINE_HOST
		catch (const eapo::vst::winehost::HostEditError& error)
		{
			if (client) client->close();
			return failure(error.status, error.what());
		}
#endif
		catch (const std::exception& error)
		{
			if (client) client->close();
			return failure(ReplyStatus::PluginFailed, error.what());
		}
		catch (...)
		{
			if (client) client->close();
			return failure(ReplyStatus::PluginFailed, "Unexpected plug-in edit failure");
		}
	}

	std::vector<uint8_t> listLocked(uint64_t handle)
	{
		auto found = sessions.find(handle);
		if (found == sessions.end()) return closedReply();
		try
		{
			const auto payload = eapo::vst::editwire::encodeListReply(found->second.client->list());
			touch(found->second);
			return payload ? reply(ReplyStatus::Ok, *payload) : encodingFailure();
		}
#ifdef EAPO_VST_WINE_HOST
		catch (const eapo::vst::winehost::HostEditError& error)
		{
			touch(found->second);
			const auto result = failure(error.status, error.what());
			if (error.status == ReplyStatus::NotOpen) remove(found);
			return result;
		}
#endif
		catch (const std::exception& error)
		{
			touch(found->second);
			const auto result = failure(ReplyStatus::PluginFailed, error.what());
			remove(found);
			return result;
		}
	}

	std::vector<uint8_t> setLocked(uint64_t handle, uint32_t id, double normalized)
	{
		auto found = sessions.find(handle);
		if (found == sessions.end()) return closedReply();
		try
		{
			const auto payload = eapo::vst::editwire::encodeSetReply(found->second.client->set(id, normalized));
			touch(found->second);
			return payload ? reply(ReplyStatus::Ok, *payload) : encodingFailure();
		}
#ifdef EAPO_VST_WINE_HOST
		catch (const eapo::vst::winehost::HostEditError& error)
		{
			touch(found->second);
			const auto result = failure(error.status, error.what());
			if (error.status == ReplyStatus::NotOpen) remove(found);
			return result;
		}
#endif
		catch (const std::exception& error)
		{
			touch(found->second);
			const auto result = failure(ReplyStatus::PluginFailed, error.what());
			remove(found);
			return result;
		}
	}

	std::vector<uint8_t> readLocked(uint64_t handle)
	{
		auto found = sessions.find(handle);
		if (found == sessions.end()) return closedReply();
		try
		{
			const auto payload = eapo::vst::editwire::encodeReadReply(found->second.client->read());
			touch(found->second);
			return payload ? reply(ReplyStatus::Ok, *payload) : encodingFailure();
		}
#ifdef EAPO_VST_WINE_HOST
		catch (const eapo::vst::winehost::HostEditError& error)
		{
			touch(found->second);
			const auto result = failure(error.status, error.what());
			if (error.status == ReplyStatus::NotOpen) remove(found);
			return result;
		}
#endif
		catch (const std::exception& error)
		{
			touch(found->second);
			const auto result = failure(ReplyStatus::PluginFailed, error.what());
			remove(found);
			return result;
		}
	}

	std::vector<uint8_t> closeLocked(uint64_t handle)
	{
		auto found = sessions.find(handle);
		if (found != sessions.end())
			remove(found);
		const auto payload = eapo::vst::editwire::encodeEmptyPayload();
		return reply(ReplyStatus::Ok, *payload);
	}

	void touch(Session& session)
	{
		session.lastUseMs = nowMs();
		session.useOrder = ++useCounter;
	}

	void remove(SessionIterator iterator)
	{
		iterator->second.client->close();
		sessions.erase(iterator);
	}

	static std::vector<uint8_t> closedReply()
	{
		return failure(ReplyStatus::NotOpen, "The edit session has closed");
	}

	static std::vector<uint8_t> unsupportedReply()
	{
		return failure(ReplyStatus::Unsupported, "Windows plug-ins are not part of this build");
	}

	VstEditClientFactory factory;
	std::function<int64_t()> nowMs;
	Limits limits;
	std::mutex openMutex;
	std::mutex mutex;
	std::map<uint64_t, Session> sessions;
	uint64_t nextHandle = 1;
	uint64_t useCounter = 0;
};

VstEditCore::VstEditCore(VstEditClientFactory factory, std::function<int64_t()> nowMs, Limits limits)
	: impl(std::make_unique<Impl>(std::move(factory), std::move(nowMs), limits))
{
}

VstEditCore::~VstEditCore() = default;

std::vector<uint8_t> VstEditCore::open(const std::wstring& library, const std::wstring& body,
	double sampleRate, uint32_t channels)
{
	return impl->open(library, body, sampleRate, channels);
}

std::vector<uint8_t> VstEditCore::list(uint64_t handle) { return impl->list(handle); }
std::vector<uint8_t> VstEditCore::set(uint64_t handle, uint32_t id, double normalized)
{
	return impl->set(handle, id, normalized);
}
std::vector<uint8_t> VstEditCore::read(uint64_t handle) { return impl->read(handle); }
std::vector<uint8_t> VstEditCore::close(uint64_t handle) { return impl->close(handle); }
size_t VstEditCore::sweep() { return impl->sweep(); }
std::string VstEditCore::selfTest(const std::wstring& library) { return impl->selfTest(library); }
}
