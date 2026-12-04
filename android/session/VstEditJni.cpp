// SPDX-License-Identifier: GPL-2.0-or-later
#include "VstEditCore.h"

#include <jni.h>

#include <chrono>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "text/WideString.h"
#ifdef EAPO_VST_WINE_HOST
#include "vst/winehost/HostEditClient.h"
#include "vst/winehost/Runtime.h"
#endif

namespace
{
using eapo::session::VstEditClient;
using eapo::session::VstEditClientFactory;
using eapo::session::VstEditCore;

std::wstring javaString(JNIEnv* env, jstring value)
{
	if (value == nullptr)
		throw std::invalid_argument("An edit string is missing");
	const jsize length = env->GetStringLength(value);
	const jchar* characters = env->GetStringChars(value, nullptr);
	if (characters == nullptr)
		throw std::runtime_error("Could not read an edit string");
	std::string bytes;
	try
	{
		bytes.reserve(static_cast<size_t>(length) * 2);
		for (jsize index = 0; index < length; ++index)
		{
			const uint16_t unit = characters[index];
			bytes.push_back(static_cast<char>(unit));
			bytes.push_back(static_cast<char>(unit >> 8));
		}
	}
	catch (...)
	{
		env->ReleaseStringChars(value, characters);
		throw;
	}
	env->ReleaseStringChars(value, characters);
	return text::fromUtf16Le(bytes);
}

std::u16string toUtf16(std::wstring_view value)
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

jstring javaStringUtf8(JNIEnv* env, const std::string& value)
{
	const std::u16string utf16 = toUtf16(text::fromUtf8(value));
	if (utf16.size() > static_cast<size_t>((std::numeric_limits<jsize>::max)()))
		throw std::length_error("The edit self-test result is too large");
	return env->NewString(reinterpret_cast<const jchar*>(utf16.data()), static_cast<jsize>(utf16.size()));
}

jbyteArray byteArray(JNIEnv* env, const std::vector<uint8_t>& value)
{
	if (value.size() > static_cast<size_t>((std::numeric_limits<jsize>::max)()))
		throw std::length_error("The edit reply is too large for Java");
	jbyteArray result = env->NewByteArray(static_cast<jsize>(value.size()));
	if (result == nullptr)
		throw std::runtime_error("Could not allocate the edit reply");
	if (!value.empty())
		env->SetByteArrayRegion(result, 0, static_cast<jsize>(value.size()),
			reinterpret_cast<const jbyte*>(value.data()));
	return env->ExceptionCheck() ? nullptr : result;
}

void throwJava(JNIEnv* env, const char* message) noexcept
{
	if (env->ExceptionCheck())
		return;
	jclass type = env->FindClass("java/lang/RuntimeException");
	if (type != nullptr)
		env->ThrowNew(type, message != nullptr ? message : "Native plug-in edit failure");
}

#ifdef EAPO_VST_WINE_HOST
// The core reads a HostEditError as the host's answer and any other exception as a lost
// session (it drops the handle, so the Editor opens a new one). A transport failure is a
// HostEditError subclass in the client's own interface; hand it on as the latter.
template<typename Call>
auto sessionCall(Call&& call) -> decltype(call())
{
	try
	{
		return call();
	}
	catch (const eapo::vst::winehost::HostEditTransportError& error)
	{
		throw std::runtime_error(error.what());
	}
}

class HostClient final : public VstEditClient
{
public:
	HostClient() : client(eapo::vst::winehost::Locations::read()) {}

	std::u16string open(const std::wstring& library, const std::wstring& body,
		double sampleRate, uint32_t channels) override
	{
		return sessionCall([&] { return client.open(library, body, sampleRate, channels); });
	}
	std::vector<eapo::vst::editwire::Parameter> list() override
	{
		return sessionCall([&] { return client.list(); });
	}
	eapo::vst::editwire::SetReply set(uint32_t id, double normalized) override
	{
		return sessionCall([&] { return client.set(id, normalized); });
	}
	std::u16string read() override
	{
		return sessionCall([&] { return client.read(); });
	}
	void close() noexcept override { client.close(); }

private:
	eapo::vst::winehost::HostEditClient client;
};
#endif

VstEditClientFactory clientFactory()
{
#ifdef EAPO_VST_WINE_HOST
	return [] { return std::make_unique<HostClient>(); };
#else
	return {};
#endif
}

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

VstEditCore& editCore()
{
	static VstEditCore core(clientFactory(), nowMs);
	return core;
}

template<typename Action>
jbyteArray editReply(JNIEnv* env, Action&& action) noexcept
{
	try
	{
		return byteArray(env, action());
	}
	catch (const std::exception& error)
	{
		throwJava(env, error.what());
	}
	catch (...)
	{
		throwJava(env, "Unexpected native plug-in edit failure");
	}
	return nullptr;
}
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeOpen(JNIEnv* env, jobject, jstring library, jstring body,
	jdouble sampleRate, jint channels)
{
	return editReply(env, [&] {
		return editCore().open(javaString(env, library), javaString(env, body), sampleRate,
			static_cast<uint32_t>(channels));
	});
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeList(JNIEnv* env, jobject, jlong handle)
{
	return editReply(env, [&] { return editCore().list(static_cast<uint64_t>(handle)); });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeSet(JNIEnv* env, jobject, jlong handle, jint id, jdouble value)
{
	return editReply(env, [&] {
		return editCore().set(static_cast<uint64_t>(handle), static_cast<uint32_t>(id), value);
	});
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeRead(JNIEnv* env, jobject, jlong handle)
{
	return editReply(env, [&] { return editCore().read(static_cast<uint64_t>(handle)); });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeClose(JNIEnv* env, jobject, jlong handle)
{
	return editReply(env, [&] { return editCore().close(static_cast<uint64_t>(handle)); });
}

extern "C" JNIEXPORT jint JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeSweep(JNIEnv* env, jobject)
{
	try
	{
		const size_t count = editCore().sweep();
		return count > static_cast<size_t>((std::numeric_limits<jint>::max)())
			? (std::numeric_limits<jint>::max)() : static_cast<jint>(count);
	}
	catch (const std::exception& error)
	{
		throwJava(env, error.what());
	}
	catch (...)
	{
		throwJava(env, "Unexpected native plug-in edit failure");
	}
	return 0;
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_eqapoxt_app_NativeVstEdit_nativeSelfTest(JNIEnv* env, jobject, jstring library)
{
	try
	{
		return javaStringUtf8(env, editCore().selfTest(javaString(env, library)));
	}
	catch (const std::exception& error)
	{
		throwJava(env, error.what());
	}
	catch (...)
	{
		throwJava(env, "Unexpected native plug-in edit failure");
	}
	return nullptr;
}
