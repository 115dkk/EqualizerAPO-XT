/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <string>

namespace eapo::spatial
{
	class ObjectCapture;
	class ObjectFeed;

	// Process-wide. Every APO instance that wants objects holds one reference.
	class SpatialObjectTap
	{
	public:
		enum class State { Off, Active, NotAudioEngine, UnknownBuild, PatchFailed, Unsupported };

		// Only the first reference checks the image and installs the tap.
		// Balance every acquire with release, even when the tap is inactive.
		static State acquire() noexcept;
		static void release() noexcept;
		static State state() noexcept;
		// Null unless Active. Consumer side belongs to one thread at a time.
		static ObjectCapture* capture() noexcept;
		static ObjectFeed* feed() noexcept;
		static bool claimConsumer(const void* owner) noexcept;
		static void releaseConsumer(const void* owner) noexcept;
		static std::wstring describe();
	};
}
