// SPDX-License-Identifier: GPL-2.0-or-later
#include "android/session/SessionStatsJson.h"

#include <cstdio>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

namespace
{
std::string encode(const eapo::session::SessionStats& stats)
{
	std::ostringstream json;
	json.imbue(std::locale::classic());
	json << std::boolalpha << '{';
	eapo::session::writeSessionStatsJson(json, stats);
	json << '}';
	return json.str();
}
}

int main()
{
	eapo::session::SessionStats stats;
	const std::string zero = encode(stats);
	bool valid = zero.find("\"resyncs\":0,\"staleFramesDropped\":0}") != std::string::npos;
	stats.resyncs = 17;
	stats.staleFramesDropped = 4096;
	stats.producerDroppedFrames = 23;
	const std::string active = encode(stats);
	valid = valid && active.find("\"resyncs\":17,\"staleFramesDropped\":4096}") != std::string::npos
		&& active.find("\"producerDroppedFrames\":23,") != std::string::npos;
	stats.resyncs = std::numeric_limits<uint64_t>::max();
	stats.staleFramesDropped = uint64_t{1} << 63;
	const std::string large = encode(stats);
	valid = valid && large.find("\"resyncs\":18446744073709551615,\"staleFramesDropped\":9223372036854775808}") != std::string::npos;
	std::puts(valid ? "Session stats JSON: zero, distinct counters and unsigned 64-bit values PASS" : "Session stats JSON: FAIL");
	return valid ? 0 : 1;
}
