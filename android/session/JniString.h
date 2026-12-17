// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <jni.h>
#include <limits>
#include <stdexcept>
#include <string>

#include "text/WideString.h"
#include "vst/winehost/EditWire.h"

namespace eapo::session
{
inline jstring javaStringUtf8(JNIEnv* env, const std::string& value)
{
	const std::u16string utf16 = eapo::vst::editwire::wideToUtf16(text::fromUtf8(value));
	if (utf16.size() > static_cast<size_t>((std::numeric_limits<jsize>::max)()))
		throw std::length_error("The edit self-test result is too large");
	return env->NewString(reinterpret_cast<const jchar*>(utf16.data()), static_cast<jsize>(utf16.size()));
}
}
