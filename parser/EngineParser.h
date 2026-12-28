/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace mup
{
class ICallback;
class ParserX;
class Value;
}

// Owns the muparserx lifecycle used by the engine.  Callers can define
// engine-specific facts and evaluate expressions, but cannot partially repeat
// the package/operator bring-up sequence.
class EngineParser
{
public:
	EngineParser();
	~EngineParser();

	EngineParser(const EngineParser&) = delete;
	EngineParser& operator=(const EngineParser&) = delete;

	void reinitialize();
	void beginLoad();
	void defineConst(const std::wstring& name, const mup::Value& value);
	void defineFunction(mup::ICallback* function);
	mup::Value evaluate(const std::wstring& expression);
	// Variables the expressions evaluated since the last call read although
	// nothing had assigned them; each name is given once per load. The parser
	// creates such a variable on the spot, without a value and without an error.
	std::vector<std::wstring> takeUnsetVariables();

private:
	std::unique_ptr<mup::ParserX> parser;
	std::set<std::wstring> reportedUnset;
};
