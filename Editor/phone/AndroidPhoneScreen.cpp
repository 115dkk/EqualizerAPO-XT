/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneScreen.h"

#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>

namespace
{
bool held = false;

// JNI names and signatures are shared with ScreenBridge.kt.
void callBridge(const char* method)
{
	QJniEnvironment env;
	const auto context = QNativeInterface::QAndroidApplication::context();
	env.checkAndClearExceptions();
	QJniObject::callStaticMethod<void>("dev/eqapoxt/app/ScreenBridge", method, "(Landroid/content/Context;)V", context.object());
	env.checkAndClearExceptions();
}
}

namespace PhoneScreen
{
void holdLandscape()
{
	if (held)
		return;
	held = true;
	callBridge("holdLandscape");
}

void releaseLandscape()
{
	if (!held)
		return;
	held = false;
	callBridge("releaseLandscape");
}

bool landscapeHeld()
{
	return held;
}
}
