/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "AndroidProcessingControl.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QtCore/qcoreapplication_platform.h>
#include <mutex>

namespace
{
constexpr const char* bridgeClass = "dev/eqapoxt/app/ProcessingBridge";
std::mutex controlMutex;
AndroidProcessingControl* activeControl = nullptr;

void nativeChanged(JNIEnv*, jclass)
{
	const std::lock_guard<std::mutex> lock(controlMutex);
	if (activeControl != nullptr)
		QMetaObject::invokeMethod(activeControl, &AndroidProcessingControl::refresh, Qt::QueuedConnection);
}

void callBridge(const char* method)
{
	QJniEnvironment env;
	QJniObject::callStaticMethod<void>(bridgeClass, method, "()V");
	env.checkAndClearExceptions();
}

void callBridgeWithContext(const char* method)
{
	QJniEnvironment env;
	const auto context = QNativeInterface::QAndroidApplication::context();
	env.checkAndClearExceptions();
	QJniObject::callStaticMethod<void>(bridgeClass, method, "(Landroid/content/Context;)V", context.object());
	env.checkAndClearExceptions();
}

QString bridgeString(const char* method)
{
	QJniEnvironment env;
	const QJniObject value = QJniObject::callStaticObjectMethod(bridgeClass, method, "()Ljava/lang/String;");
	env.checkAndClearExceptions();
	const QString text = value.toString();
	env.checkAndClearExceptions();
	return text;
}
}

AndroidProcessingControl::AndroidProcessingControl(QObject* parent)
	: ProcessingControl(parent)
{
	{
		const std::lock_guard<std::mutex> lock(controlMutex);
		activeControl = this;
	}
	QJniEnvironment env;
	const JNINativeMethod methods[] = {
		{ "nativeChanged", "()V", reinterpret_cast<void*>(&nativeChanged) }
	};
	registered = env.registerNativeMethods(bridgeClass, methods, 1);
	const bool exception = env.checkAndClearExceptions();
	if (!registered || exception)
	{
		registered = false;
		current = State::Failed;
		failure = QStringLiteral("Processing bridge registration failed");
		qWarning("Processing bridge registration failed");
		return;
	}
	callBridge("attach");
	refresh();
}

AndroidProcessingControl::~AndroidProcessingControl()
{
	callBridge("detach");
	const std::lock_guard<std::mutex> lock(controlMutex);
	activeControl = nullptr;
}

ProcessingControl::State AndroidProcessingControl::state() const
{
	return current;
}

QString AndroidProcessingControl::detail() const
{
	return failure;
}

void AndroidProcessingControl::refresh()
{
	if (!registered)
		return;
	const QString name = bridgeString("state");
	QString detail = bridgeString("detail");
	State state;
	if (name == QStringLiteral("Off"))
		state = State::Off;
	else if (name == QStringLiteral("ShizukuMissing"))
		state = State::ShizukuMissing;
	else if (name == QStringLiteral("ShizukuNotRunning"))
		state = State::ShizukuNotRunning;
	else if (name == QStringLiteral("ShizukuPermissionNeeded"))
		state = State::ShizukuPermissionNeeded;
	else if (name == QStringLiteral("Starting"))
		state = State::Starting;
	else if (name == QStringLiteral("On"))
		state = State::On;
	else if (name == QStringLiteral("Failed"))
		state = State::Failed;
	else
	{
		state = State::Failed;
		detail = QStringLiteral("Unknown processing state: ") + name;
	}
	if (state != State::Failed)
		detail.clear();
	if (current == state && failure == detail)
		return;
	current = state;
	failure = detail;
	emit changed();
}

void AndroidProcessingControl::start()
{
	callBridgeWithContext("start");
}

void AndroidProcessingControl::stop()
{
	callBridgeWithContext("stop");
}

void AndroidProcessingControl::requestPermission()
{
	callBridge("requestPermission");
}

void AndroidProcessingControl::setUpShizuku()
{
	callBridgeWithContext("setUpShizuku");
}

void AndroidProcessingControl::openShizuku()
{
	callBridgeWithContext("openShizuku");
}

bool AndroidProcessingControl::resumeAfterRestart() const
{
	if (!registered)
		return false;
	QJniEnvironment env;
	const auto context = QNativeInterface::QAndroidApplication::context();
	env.checkAndClearExceptions();
	const jboolean on = QJniObject::callStaticMethod<jboolean>(bridgeClass, "resumeAfterRestart",
		"(Landroid/content/Context;)Z", context.object());
	// The setting is on unless the user turned it off; a failed read shows the default.
	return env.checkAndClearExceptions() || on;
}

void AndroidProcessingControl::setResumeAfterRestart(bool on)
{
	if (!registered)
		return;
	QJniEnvironment env;
	const auto context = QNativeInterface::QAndroidApplication::context();
	env.checkAndClearExceptions();
	QJniObject::callStaticMethod<void>(bridgeClass, "setResumeAfterRestart", "(Landroid/content/Context;Z)V",
		context.object(), static_cast<jboolean>(on));
	env.checkAndClearExceptions();
}
