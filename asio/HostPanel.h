/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	A plug-in's own editor, shown in a window of the engine host for a client
	that sees its pixels and sends it input over the edit pipe. The client is
	the Android app: under Wine the window is drawn into memory only.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "platform/windows/Win32Resource.h"
#include "vst/winehost/EditWire.h"

class VSTPluginInstance;

namespace eapo::asio
{
	// What differs between the host under Wine, which owns its whole desktop,
	// and a test on somebody's PC. Called on the UI thread.
	struct PanelEnvironment
	{
		struct Placement
		{
			int x = 0;
			int y = 0;
			DWORD extendedStyle = 0;
		};

		virtual ~PanelEnvironment() = default;
		virtual Placement placement() const = 0;
		virtual void show(HWND panel) = 0;
		virtual void deliver(HWND panel, const vst::editwire::PanelInput& input, POINT screen) = 0;
	};

	// Created, used and destroyed on the HostUiThread. The members that enter
	// the plug-in (open, deliver and close) are called under the plug-in call
	// guard; after a fault in one of them the caller calls abandon().
	class HostPanel
	{
	public:
		enum class Opening { Opened, NoEditor, AnotherPanelOpen, NoWindow, TooLarge };
		// Reports a fault that no caller sees: one raised by the idle call or by
		// a window message. The panel is abandoned already.
		using FaultSink = std::function<void(const wchar_t* step, unsigned long code)>;

		HostPanel(PanelEnvironment& environment, VSTPluginInstance& instance, FaultSink faultSink);
		~HostPanel();
		HostPanel(const HostPanel&) = delete;
		HostPanel& operator=(const HostPanel&) = delete;

		Opening open(double scale, vst::editwire::PanelSize& size);
		bool isOpen() const noexcept { return static_cast<bool>(window_); }
		void deliver(std::span<const vst::editwire::PanelInput> inputs);
		// Enters no plug-in code. The reply carries no pixels when the canvas is
		// the one sent as knownFrame.
		void capture(uint64_t knownFrame, vst::editwire::PanelExchangeReply& reply);
		void close();
		// Takes the windows down without entering the plug-in. The fault sink is
		// not called after this.
		void abandon() noexcept;

		// Input and painting the UI thread has not got to yet.
		static bool workPending() noexcept;
		// Asks menus and message boxes of the UI thread to end.
		void endModalLoops() noexcept;

	private:
		// A top-down 32-bit bitmap that grows and is reused between captures.
		class Surface
		{
		public:
			Surface() = default;
			~Surface();
			Surface(const Surface&) = delete;
			Surface& operator=(const Surface&) = delete;

			void ensure(int width, int height);
			HDC dc() const noexcept { return dc_.get(); }
			uint32_t* row(int y) const noexcept { return pixels_ + static_cast<size_t>(y) * width_; }

		private:
			winutil::UniqueMemoryDc dc_;
			winutil::UniqueBitmap bitmap_;
			HGDIOBJ originalBitmap_ = nullptr;
			uint32_t* pixels_ = nullptr;
			int width_ = 0;
			int height_ = 0;
		};

		static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		void idle();
		void fail(const wchar_t* step, unsigned long code);
		void detachFromPlugin() noexcept;
		void takeDown() noexcept;
		bool setEditorSize(int logicalWidth, int logicalHeight);
		SIZE physicalSize(int logicalWidth, int logicalHeight) const noexcept;
		void drawWindow(HWND window, const RECT& source, POINT target);

		PanelEnvironment& environment_;
		VSTPluginInstance& instance_;
		FaultSink faultSink_;
		winutil::UniqueWindowHandle window_;
		double scale_ = 1.0;
		bool idling_ = false;
		bool holdsClaim_ = false;
		// Shared with the automate callback, which a plug-in may raise on a
		// thread of its own.
		std::shared_ptr<std::atomic<uint32_t>> edits_ = std::make_shared<std::atomic<uint32_t>>(0);

		Surface canvas_;
		Surface layer_;
		std::vector<uint32_t> sent_;
		int sentWidth_ = 0;
		int sentHeight_ = 0;
		uint64_t sentFrame_ = 0;
	};
}
