/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "AppUpdates.h"

#include <QDebug>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QtCore/qcoreapplication_platform.h>
#include <mutex>

namespace
{
// JNI names and signatures are shared with UpdateBridge.kt.
constexpr const char* bridgeClass = "dev/eqapoxt/app/UpdateBridge";
class AndroidAppUpdates;
std::mutex updatesMutex;
AndroidAppUpdates* activeUpdates = nullptr;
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

void callWithContext(const char* method)
{
	QJniEnvironment env;
	const auto context = QNativeInterface::QAndroidApplication::context();
	env.checkAndClearExceptions();
	QJniObject::callStaticMethod<void>(bridgeClass, method, "(Landroid/content/Context;)V", context.object());
	env.checkAndClearExceptions();
}

AppUpdates::State stateFromName(const QString& name)
{
	using State = AppUpdates::State;
	static const struct { const char* name; State state; } names[] = {
		{ "idle", State::Idle },
		{ "checking", State::Checking }, { "upToDate", State::UpToDate }, { "available", State::Available },
		{ "downloading", State::Downloading }, { "ready", State::Ready }, { "needsPermission", State::NeedsPermission },
		{ "installing", State::Installing }, { "failed", State::Failed }, { "unsupported", State::Unsupported },
	};
	for (const auto& entry : names)
	{
		if (name == QLatin1String(entry.name))
			return entry.state;
	}
	qWarning() << "Unknown UpdateBridge state:" << name;
	return State::Idle;
}

class AndroidAppUpdates final : public AppUpdates
{
public:
	explicit AndroidAppUpdates(QObject* parent) : AppUpdates(parent)
	{
		{
			const std::lock_guard<std::mutex> lock(updatesMutex);
			activeUpdates = this;
		}
		QJniEnvironment env;
		const JNINativeMethod methods[] = {
			{ "nativeChanged", "()V", reinterpret_cast<void*>(&nativeChanged) }
		};
		const bool registered = env.registerNativeMethods(bridgeClass, methods, 1);
		if (!registered || env.checkAndClearExceptions())
			return;
		callWithContext("attach");
		attached = true;
		reload();
		// Android's permission to install updates is granted in the settings,
		// away from the app; look again whenever the app is back in front.
		connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
			if (state == Qt::ApplicationActive)
				refresh();
		});
	}

	~AndroidAppUpdates() override
	{
		{
			const std::lock_guard<std::mutex> lock(updatesMutex);
			activeUpdates = nullptr;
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
	void check() override { callWithContext("check"); }
	void download() override { callWithContext("download"); }
	void refresh() override { callWithContext("refresh"); }

	void cancel() override
	{
		QJniEnvironment env;
		QJniObject::callStaticMethod<void>(bridgeClass, "cancel", "()V");
		env.checkAndClearExceptions();
	}

	// The installer's confirmation is started from the activity.
	void install() override
	{
		QJniEnvironment env;
		const auto context = QNativeInterface::QAndroidApplication::context();
		env.checkAndClearExceptions();
		QJniObject::callStaticMethod<void>(bridgeClass, "install", "(Landroid/app/Activity;)V", context.object());
		env.checkAndClearExceptions();
	}

	void setAutoCheck(bool on) override
	{
		QJniEnvironment env;
		const auto context = QNativeInterface::QAndroidApplication::context();
		env.checkAndClearExceptions();
		QJniObject::callStaticMethod<void>(bridgeClass, "setAutoCheck", "(Landroid/content/Context;Z)V",
			context.object(), jboolean(on));
		env.checkAndClearExceptions();
	}

	void reload()
	{
		Status next;
		next.state = stateFromName(bridgeString("state"));
		next.reason = bridgeString("reason");
		next.installed = bridgeString("installedName");
		next.offer = bridgeString("offerName");
		next.channel = bridgeString("offerChannel");
		next.size = bridgeLong("offerSize");
		next.done = bridgeLong("done");
		const qint64 last = bridgeLong("lastCheck");
		if (last > 0)
			next.lastCheck = QDateTime::fromMSecsSinceEpoch(last);
		QJniEnvironment env;
		next.autoCheck = QJniObject::callStaticMethod<jboolean>(bridgeClass, "autoCheck", "()Z");
		env.checkAndClearExceptions();
		if (next.state == current.state && next.reason == current.reason && next.installed == current.installed
			&& next.offer == current.offer && next.channel == current.channel && next.size == current.size
			&& next.done == current.done && next.lastCheck == current.lastCheck && next.autoCheck == current.autoCheck)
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
	const std::lock_guard<std::mutex> lock(updatesMutex);
	if (activeUpdates != nullptr)
		QMetaObject::invokeMethod(activeUpdates, &AndroidAppUpdates::reload, Qt::QueuedConnection);
}
}

AppUpdates* appUpdates()
{
	static AndroidAppUpdates* updates = [] {
		auto* made = new AndroidAppUpdates(qApp);
		if (made->available())
			return made;
		delete made;
		return static_cast<AndroidAppUpdates*>(nullptr);
	}();
	return updates;
}
