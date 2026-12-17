// SPDX-License-Identifier: GPL-2.0-or-later
#include "AAudioOutput.h"
#include "JniString.h"
#include "SessionStatsJson.h"
#include "VstSelfTest.h"

#include <android/log.h>
#include <android/sharedmem.h>
#include <android/sharedmem_jni.h>
#include <jni.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <locale>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

#include "text/WideString.h"

namespace
{
using eapo::session::AAudioOutput;
using eapo::session::SharedRing;

struct Session
{
	int fd = -1;
	void* mapping = MAP_FAILED;
	size_t bytes = 0;
	std::unique_ptr<AAudioOutput> output;
	~Session()
	{
		output.reset(); // Joins control/audio/config threads before munmap.
		if (mapping != MAP_FAILED) munmap(mapping, bytes);
		if (fd >= 0) ::close(fd);
	}
};
// Handles are generation tokens, not raw pointers. Control calls serialize here;
// stale handles cannot access a freed session, even when stop races stats/bypass.
// One live session: ConfigPath and FFTW wisdom are process-global engine settings.
std::mutex sessionsMutex;
std::unique_ptr<Session> session;
jlong currentHandle = 0;
jlong nextHandle = 1;
std::string lastError;

void failure(const char* message)
{
	lastError = message;
	__android_log_print(ANDROID_LOG_ERROR, "EapoXtSession", "%s", message);
}

std::string pathUtf8(JNIEnv* env, jstring value)
{
	if (value == nullptr)
		throw std::invalid_argument("A directory path is missing");
	const char* chars = env->GetStringUTFChars(value, nullptr);
	if (chars == nullptr)
		throw std::runtime_error("Could not read a directory path");
	std::string modified;
	try { modified = chars; }
	catch (...) { env->ReleaseStringUTFChars(value, chars); throw; }
	env->ReleaseStringUTFChars(value, chars);
	// JNI UTF chars use Modified UTF-8. Normalize surrogate pairs to real UTF-8
	// before text::fromUtf8; otherwise non-BMP directory names are corrupted.
	std::string result;
	for (size_t i = 0; i < modified.size();)
	{
		const auto byte = [&](size_t n) { return static_cast<unsigned char>(modified[n]); };
		if (i + 1 < modified.size() && byte(i) == 0xc0 && byte(i + 1) == 0x80)
			throw std::invalid_argument("Directory paths cannot contain NUL");
		if (i + 5 < modified.size() && byte(i) == 0xed && (byte(i + 1) & 0xf0) == 0xa0
			&& byte(i + 3) == 0xed && (byte(i + 4) & 0xf0) == 0xb0)
		{
			const uint32_t high = ((byte(i + 1) & 0x0f) << 6) | (byte(i + 2) & 0x3f);
			const uint32_t low = ((byte(i + 4) & 0x0f) << 6) | (byte(i + 5) & 0x3f);
			const uint32_t code = 0x10000 + (high << 10) + low;
			result += static_cast<char>(0xf0 | (code >> 18));
			result += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
			result += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
			result += static_cast<char>(0x80 | (code & 0x3f));
			i += 6;
		}
		else
			result += modified[i++];
	}
	return result;
}

std::string statsJson(const eapo::session::OutputStats& output)
{
	std::ostringstream json;
	json.imbue(std::locale::classic());
	json << std::boolalpha << '{';
	eapo::session::writeSessionStatsJson(json, output.core);
	json << ",\"outputLatencyMs\":";
	if (output.outputLatencyMs < 0) json << "null";
	else json << output.outputLatencyMs;
	json << ",\"outputBufferFrames\":" << output.bufferFrames
		<< ",\"outputBurstFrames\":" << output.burstFrames
		<< ",\"outputXruns\":" << output.xruns
		<< ",\"outputErrorCode\":" << output.lastError
		<< ",\"reconnects\":" << output.reconnects
		<< ",\"running\":" << output.running << '}';
	return json.str();
}
}

extern "C" JNIEXPORT jint JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeDupRingFd(JNIEnv* env, jobject, jobject memory)
{
	std::lock_guard lock(sessionsMutex);
	const int fd = memory != nullptr ? ASharedMemory_dupFromJava(env, memory) : -1;
	if (fd < 0) failure("Could not duplicate SharedMemory descriptor");
	return fd;
}

extern "C" JNIEXPORT jlong JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeStart(JNIEnv* env, jobject, jint ringFd,
	jstring configDir, jstring wisdomDir, jint capturePeriodFrames)
{
	std::lock_guard lock(sessionsMutex);
	try
	{
		if (session) throw std::runtime_error("An audio session is already running");
		if (capturePeriodFrames <= 0) throw std::invalid_argument("Capture period must be positive");
		const auto config = text::fromUtf8(pathUtf8(env, configDir));
		const auto wisdom = text::fromUtf8(pathUtf8(env, wisdomDir));
		auto created = std::make_unique<Session>();
		created->fd = fcntl(ringFd, F_DUPFD_CLOEXEC, 0);
		if (created->fd < 0) throw std::runtime_error("Could not duplicate the capture ring descriptor");
		// SharedMemory is an ashmem region on a device: fstat describes the
		// ashmem node and reports a size of zero. ASharedMemory_getSize reads
		// the region's size, and returns zero for a descriptor that is not one.
		const size_t ringBytes = ASharedMemory_getSize(created->fd);
		if (ringBytes < SharedRing::dataOffset || ringBytes > SharedRing::mappingBytes(SharedRing::maximumCapacity))
			throw std::runtime_error("Capture ring descriptor has an invalid mapping size");
		created->bytes = ringBytes;
		created->mapping = mmap(nullptr, created->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, created->fd, 0);
		if (created->mapping == MAP_FAILED) throw std::runtime_error("Could not map the capture ring");
		SharedRing checked;
		if (!checked.attach(created->mapping, created->bytes))
			throw std::runtime_error("Capture ring header is invalid");
		created->output = std::make_unique<AAudioOutput>();
		created->output->start(created->mapping, created->bytes, config, wisdom,
			static_cast<uint32_t>(capturePeriodFrames));
		if (nextHandle == INT64_MAX) throw std::runtime_error("Session handle space exhausted");
		currentHandle = nextHandle++;
		session = std::move(created);
		lastError.clear();
		return currentHandle;
	}
	catch (const std::exception& error) { failure(error.what()); }
	catch (...) { failure("Could not start the audio session"); }
	return 0;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeStop(JNIEnv*, jobject, jlong handle)
{
	std::lock_guard lock(sessionsMutex);
	if (session && handle == currentHandle)
	{
		session.reset();
		currentHandle = 0;
	}
	return;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeSetBypass(JNIEnv*, jobject, jlong handle, jboolean bypass)
{
	std::lock_guard lock(sessionsMutex);
	if (session && handle == currentHandle)
		session->output->setBypass(bypass == JNI_TRUE);
	return;
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeStats(JNIEnv* env, jobject, jlong handle)
{
	std::lock_guard lock(sessionsMutex);
	try
	{
		if (!session || handle != currentHandle)
			return env->NewStringUTF("{}");
		return eapo::session::javaStringUtf8(env, statsJson(session->output->stats()));
	}
	catch (...) { return env->NewStringUTF("{}"); }
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeVstSelfTest(JNIEnv* env, jobject, jstring pluginPath, jstring scratchDir)
{
	// Keep nativeStart out for the entire test, including worker teardown.
	std::lock_guard lock(sessionsMutex);
	try
	{
		if (session)
			return env->NewStringUTF("{\"loaded\":false,\"error\":\"An audio session is already running\"}");
		const auto result = eapo::session::runVstSelfTest(pathUtf8(env, pluginPath), pathUtf8(env, scratchDir));
		return eapo::session::javaStringUtf8(env, result);
	}
	catch (...) { return env->NewStringUTF("{\"loaded\":false,\"error\":\"Cannot run VST self-test\"}"); }
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_eqapoxt_app_NativeSession_nativeLastError(JNIEnv* env, jobject)
{
	std::lock_guard lock(sessionsMutex);
	try
	{
		const std::string outputError = session ? session->output->lastError() : std::string();
		return eapo::session::javaStringUtf8(env, lastError.empty() ? outputError : lastError);
	}
	catch (...) { return env->NewStringUTF("Could not read the session error"); }
}
