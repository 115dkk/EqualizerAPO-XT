/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

class QApplication;

// Reserve the protocol pipe before Qt or any plug-in can print to stdout.
class BenchMcp
{
public:
	BenchMcp() = default;
	~BenchMcp();
	BenchMcp(const BenchMcp&) = delete;
	BenchMcp& operator=(const BenchMcp&) = delete;

	bool reserveOutput();
	int run(QApplication& app) const;

private:
	void* output = nullptr;
};
