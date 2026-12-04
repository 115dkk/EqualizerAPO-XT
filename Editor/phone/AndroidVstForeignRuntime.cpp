/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "widgets/cards/VstForeignRuntime.h"

#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QPointer>
#include <QtCore/qcoreapplication_platform.h>
#include <mutex>

namespace
{
constexpr const char* bridgeClass = "dev/eqapoxt/app/VstRuntimeBridge";
class AndroidVstForeignRuntime;
std::mutex runtimeMutex;
AndroidVstForeignRuntime* activeRuntime = nullptr;
void nativeChanged(JNIEnv*, jclass);

QString bridgeString(const char* method)
{
	QJniEnvironment env;
	const QJniObject value = QJniObject::callStaticObjectMethod(bridgeClass, method, "()Ljava/lang/String;");
	env.checkAndClearExceptions();
	const QString text = value.toString();
	env.checkAndClearExceptions();
	return text;
}

qint64 bridgeLong(const char* method)
{
	QJniEnvironment env;
	const jlong value = QJniObject::callStaticMethod<jlong>(bridgeClass, method, "()J");
	env.checkAndClearExceptions();
	return value;
}

class AndroidVstForeignRuntime final : public VstForeignRuntime
{
public:
	explicit AndroidVstForeignRuntime(QObject* parent) : VstForeignRuntime(parent)
	{
		{
			const std::lock_guard<std::mutex> lock(runtimeMutex);
			activeRuntime = this;
		}
		QJniEnvironment env;
		const JNINativeMethod methods[] = {
			{ "nativeChanged", "()V", reinterpret_cast<void*>(&nativeChanged) }
		};
		const bool registered = env.registerNativeMethods(bridgeClass, methods, 1);
		const bool exception = env.checkAndClearExceptions();
		if (!registered || exception)
			return;
		const auto context = QNativeInterface::QAndroidApplication::context();
		env.checkAndClearExceptions();
		attached = QJniObject::callStaticMethod<jboolean>(bridgeClass, "attach", "(Landroid/content/Context;)Z", context.object());
		if (env.checkAndClearExceptions())
			attached = false;
		if (attached)
			refresh();
	}

	~AndroidVstForeignRuntime() override
	{
		{
			const std::lock_guard<std::mutex> lock(runtimeMutex);
			activeRuntime = nullptr;
		}
		if (attached)
		{
			QJniEnvironment env;
			QJniObject::callStaticMethod<void>(bridgeClass, "detach", "()V");
			env.checkAndClearExceptions();
		}
	}

	bool available() const { return attached; }
	Status status() const override { return current; }

	void unpack() override
	{
		QJniEnvironment env;
		const auto context = QNativeInterface::QAndroidApplication::context();
		env.checkAndClearExceptions();
		QJniObject::callStaticMethod<void>(bridgeClass, "unpack", "(Landroid/content/Context;)V", context.object());
		env.checkAndClearExceptions();
	}

	QString windowsPluginFolder() const override
	{
		QJniEnvironment env;
		const auto context = QNativeInterface::QAndroidApplication::context();
		env.checkAndClearExceptions();
		const QJniObject value = QJniObject::callStaticObjectMethod(bridgeClass, "windowsPluginFolder",
			"(Landroid/content/Context;)Ljava/lang/String;", context.object());
		env.checkAndClearExceptions();
		const QString folder = value.toString();
		env.checkAndClearExceptions();
		return folder;
	}

	void refresh()
	{
		Status next;
		const QString state = bridgeString("state");
		if (state == QStringLiteral("ready"))
			next.state = State::Ready;
		else if (state == QStringLiteral("unpacking"))
			next.state = State::Unpacking;
		else if (state == QStringLiteral("failed"))
		{
			next.state = State::Failed;
			const QString failure = bridgeString("failure");
			next.failure = failure == QStringLiteral("storage") ? Failure::Storage :
				failure == QStringLiteral("damaged") ? Failure::Damaged : Failure::Other;
		}
		next.done = next.state == State::Unpacking ? bridgeLong("done") : 0;
		next.total = bridgeLong("total");
		if (current.state == next.state && current.done == next.done && current.total == next.total && current.failure == next.failure)
			return;
		current = next;
		emit changed();
	}

private:
	bool attached = false;
	Status current;
};

void nativeChanged(JNIEnv*, jclass)
{
	const std::lock_guard<std::mutex> lock(runtimeMutex);
	if (activeRuntime != nullptr)
		QMetaObject::invokeMethod(activeRuntime, &AndroidVstForeignRuntime::refresh, Qt::QueuedConnection);
}
}

VstForeignRuntime* vstForeignRuntime()
{
	static QPointer<AndroidVstForeignRuntime> runtime;
	// A package without the runtime stays without it; ask the bridge once.
	static bool unavailable = false;
	if (unavailable)
		return nullptr;
	if (runtime.isNull())
	{
		auto* candidate = new AndroidVstForeignRuntime(QCoreApplication::instance());
		if (!candidate->available())
		{
			delete candidate;
			unavailable = true;
			return nullptr;
		}
		runtime = candidate;
	}
	return runtime.data();
}
