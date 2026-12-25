/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "AndroidVstHostEdit.h"

#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>

namespace
{
using eapo::vst::editbridge::BridgeReply;
using eapo::vst::editwire::ReplyStatus;
constexpr const char* bridgeClass = "dev/eqapoxt/app/VstEditBridge";

BridgeReply unavailable(ReplyStatus status)
{
	return {static_cast<uint32_t>(status),
		eapo::vst::editwire::encodeFailure(u"The processing service is unavailable").value_or(std::vector<uint8_t>())};
}

template<typename... Args>
BridgeReply callBridge(ReplyStatus failure, const char* method, const char* signature, Args... args)
{
	try
	{
		// QJniEnvironment attaches this native worker thread. findClass searches
		// Qt's application class loaders as well as the default JNI loader.
		QJniEnvironment env;
		const jclass type = env.findClass(bridgeClass);
		if (env.checkAndClearExceptions() || type == nullptr)
			return unavailable(failure);
		const auto context = QNativeInterface::QAndroidApplication::context();
		if (env.checkAndClearExceptions() || !context.isValid())
			return unavailable(failure);
		const QJniObject reply = QJniObject::callStaticObjectMethod(type, method, signature, context.object(), args...);
		if (env.checkAndClearExceptions() || !reply.isValid())
			return unavailable(failure);
		const auto array = reply.object<jbyteArray>();
		const jsize size = env->GetArrayLength(array);
		if (env.checkAndClearExceptions() || size < 4)
			return unavailable(failure);
		std::vector<uint8_t> bytes(static_cast<size_t>(size));
		env->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte*>(bytes.data()));
		if (env.checkAndClearExceptions())
			return unavailable(failure);
		auto decoded = eapo::vst::editbridge::splitBridgeReply(bytes);
		if (decoded)
			return std::move(*decoded);
	}
	catch (...)
	{
	}
	return unavailable(failure);
}

std::span<const uint8_t> panelPicture(quint64 handle)
{
	QJniEnvironment env;
	const jclass type = env.findClass(bridgeClass);
	if (env.checkAndClearExceptions() || type == nullptr)
		return {};
	const QJniObject buffer = QJniObject::callStaticObjectMethod(type, "panelPicture", "(J)Ljava/nio/ByteBuffer;",
		static_cast<jlong>(handle));
	if (env.checkAndClearExceptions() || !buffer.isValid())
		return {};
	const void* data = env->GetDirectBufferAddress(buffer.object());
	const jlong capacity = env->GetDirectBufferCapacity(buffer.object());
	if (data == nullptr || capacity <= 0)
		return {};
	return {static_cast<const uint8_t*>(data), static_cast<size_t>(capacity)};
}
}

namespace androidvsthostedit
{
	BridgeReply open(const QString& library, const QString& body)
	{
		QJniEnvironment env;
		const QJniObject javaLibrary = QJniObject::fromString(library);
		if (env.checkAndClearExceptions() || !javaLibrary.isValid())
			return unavailable(ReplyStatus::PluginFailed);
		const QJniObject javaBody = QJniObject::fromString(body);
		if (env.checkAndClearExceptions() || !javaBody.isValid())
			return unavailable(ReplyStatus::PluginFailed);
		return callBridge(ReplyStatus::PluginFailed, "open",
			"(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)[B", javaLibrary.object(), javaBody.object());
	}

	BridgeReply list(quint64 handle)
	{
		return callBridge(ReplyStatus::NotOpen, "list", "(Landroid/content/Context;J)[B", static_cast<jlong>(handle));
	}

	BridgeReply set(quint64 handle, quint32 id, double value)
	{
		return callBridge(ReplyStatus::NotOpen, "set", "(Landroid/content/Context;JID)[B",
			static_cast<jlong>(handle), static_cast<jint>(id), static_cast<jdouble>(value));
	}

	BridgeReply read(quint64 handle)
	{
		return callBridge(ReplyStatus::NotOpen, "read", "(Landroid/content/Context;J)[B", static_cast<jlong>(handle));
	}

	void close(quint64 handle) noexcept
	{
		try
		{
			callBridge(ReplyStatus::NotOpen, "close", "(Landroid/content/Context;J)[B", static_cast<jlong>(handle));
		}
		catch (...)
		{
		}
	}

	BridgeReply panelOpen(quint64 handle, double scale)
	{
		return callBridge(ReplyStatus::NotOpen, "panelOpen", "(Landroid/content/Context;JD)[B",
			static_cast<jlong>(handle), static_cast<jdouble>(scale));
	}

	PanelExchange panelExchange(quint64 handle, std::span<const uint8_t> request)
	{
		QJniEnvironment env;
		const auto size = static_cast<jsize>(request.size());
		const QJniObject bytes = QJniObject::fromLocalRef(env->NewByteArray(size));
		if (env.checkAndClearExceptions() || !bytes.isValid())
			return {unavailable(ReplyStatus::PluginFailed), {}};
		env->SetByteArrayRegion(bytes.object<jbyteArray>(), 0, size, reinterpret_cast<const jbyte*>(request.data()));
		if (env.checkAndClearExceptions())
			return {unavailable(ReplyStatus::PluginFailed), {}};
		PanelExchange exchanged{callBridge(ReplyStatus::NotOpen, "panelExchange",
			"(Landroid/content/Context;J[B)[B", static_cast<jlong>(handle), bytes.object()), {}};
		if (exchanged.reply.status == static_cast<uint32_t>(ReplyStatus::Ok))
			exchanged.picture = panelPicture(handle);
		return exchanged;
	}

	void panelClose(quint64 handle) noexcept
	{
		try
		{
			callBridge(ReplyStatus::NotOpen, "panelClose", "(Landroid/content/Context;J)[B", static_cast<jlong>(handle));
		}
		catch (...)
		{
		}
	}
}
