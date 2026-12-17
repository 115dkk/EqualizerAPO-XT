/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Streaming producer for asio/{HostProtocol,StreamRing,StreamProcessor}.h.
	The pipe structs are C-only; no engine or plug-in code is linked here.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../../vst/winehost/Wire.h"

typedef struct
{
	double rate;
	uint32_t frames, channels[2], mode, budget;
	WCHAR device[64], guid[40];
} Format;

typedef struct
{
	volatile LONG seq, done;
	uint32_t offset[2], size;
} Lane;

typedef struct
{
	uint32_t magic, version, bytes;
	/* Reserved wire padding belongs to StreamRing's fixed layout. */
	// cppcheck-suppress unusedStructMember
	uint32_t reserved;
	Format format;
	DWORD producer, consumer;
	volatile LONG state, fault;
	Lane lanes[2];
	LONGLONG publish[2], acquire[2], complete[2];
	LONG cpu, latency[2];
} Header;

typedef struct
{
	uint32_t version, pid, bytes, linger;
	WCHAR name[128], config[260];
} Open;

_Static_assert(sizeof(Lane) == 20, "ring lane size");
_Static_assert(offsetof(Header, format) == 16, "ring format offset");
_Static_assert(sizeof(Format) == 240 && offsetof(Header, lanes) == 272
	&& offsetof(Header, latency) == 364 && sizeof(Open) == 792, "ring wire layout");
_Static_assert(sizeof(WineHostHello) == 28 && sizeof(WineHostBlock) == 8
	&& sizeof(WineHostReply) == 16, "pipe wire layout");

/* 1 means complete, 0 means EOF at the start, and -1 means failure or truncation. */
static int transfer(HANDLE handle, int write, void* data, DWORD bytes)
{
	DWORD total = 0;
	while (total < bytes)
	{
		DWORD count = 0;
		BOOL ok = write ? WriteFile(handle, (char*)data + total, bytes - total, &count, NULL)
			: ReadFile(handle, (char*)data + total, bytes - total, &count, NULL);
		if (!ok || count == 0)
			return !write && total == 0 && (!ok ? GetLastError() == ERROR_BROKEN_PIPE : 1) ? 0 : -1;
		total += count;
	}
	return 1;
}

/* Kept in sync with vst/winehost/EditWire.h. */
enum { editFrameHeaderBytes = 8, editChunkBytes = 64 * 1024 };
static const uint32_t maxEditPayload = 64u << 20;
static const uint32_t closeEditRequest = 6;

static uint32_t editU32(const unsigned char* bytes)
{
	return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8
		| (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static int editFailure(const char* where, HANDLE pipe)
{
	const DWORD error = GetLastError();
	fprintf(stderr, "relay2 edit: %s (Win32 %lu)\n", where, error);
	if (pipe != INVALID_HANDLE_VALUE)
		CloseHandle(pipe);
	return 2;
}

static int edit(const char* endpointText)
{
	WCHAR endpoint[80], pipeName[100];
	if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, endpointText, -1, endpoint, 80))
		return editFailure("invalid endpoint", INVALID_HANDLE_VALUE);
	swprintf(pipeName, 100, L"\\\\.\\pipe\\%ls.edit", endpoint);

	HANDLE pipe = INVALID_HANDLE_VALUE;
	const ULONGLONG deadline = GetTickCount64() + 10000;
	for (;;)
	{
		pipe = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (pipe != INVALID_HANDLE_VALUE)
			break;
		if (GetTickCount64() >= deadline)
			return editFailure("connect to host", pipe);
		Sleep(10);
	}

	HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
	unsigned char header[editFrameHeaderBytes];
	unsigned char chunk[editChunkBytes];
	for (;;)
	{
		const int headerRead = transfer(input, 0, header, sizeof(header));
		if (headerRead == 0)
		{
			CloseHandle(pipe);
			return 0;
		}
		if (headerRead != 1)
			return editFailure("read request header", pipe);
		const uint32_t kind = editU32(header);
		uint32_t remaining = editU32(header + 4);
		if (remaining > maxEditPayload)
		{
			SetLastError(ERROR_INVALID_DATA);
			return editFailure("request payload is too large", pipe);
		}
		if (transfer(pipe, 1, header, sizeof(header)) != 1)
			return editFailure("write request header", pipe);
		while (remaining != 0)
		{
			const DWORD count = remaining > editChunkBytes ? editChunkBytes : remaining;
			if (transfer(input, 0, chunk, count) != 1)
				return editFailure("read request payload", pipe);
			if (transfer(pipe, 1, chunk, count) != 1)
				return editFailure("write request payload", pipe);
			remaining -= count;
		}

		if (transfer(pipe, 0, header, sizeof(header)) != 1)
			return editFailure("read reply header", pipe);
		remaining = editU32(header + 4);
		if (remaining > maxEditPayload)
		{
			SetLastError(ERROR_INVALID_DATA);
			return editFailure("reply payload is too large", pipe);
		}
		if (transfer(output, 1, header, sizeof(header)) != 1)
			return editFailure("write reply header", pipe);
		while (remaining != 0)
		{
			const DWORD count = remaining > editChunkBytes ? editChunkBytes : remaining;
			if (transfer(pipe, 0, chunk, count) != 1)
				return editFailure("read reply payload", pipe);
			if (transfer(output, 1, chunk, count) != 1)
				return editFailure("write reply payload", pipe);
			remaining -= count;
		}
		if (kind == closeEditRequest)
		{
			CloseHandle(pipe);
			return 0;
		}
	}
}

static int failure(const char* where, WineHostHello* hello, int sent)
{
	fprintf(stderr, "relay2: %s (Win32 %lu)\n", where, GetLastError());
	if (!sent)
	{
		hello->status = 1;
		transfer(GetStdHandle(STD_OUTPUT_HANDLE), 1, hello, sizeof(*hello));
	}
	return 2;
}

static uint32_t pipelinePeriods = 1;

static int stream(int argc, char** argv, int measure)
{
	WineHostHello hello = {EAPO_WINE_HOST_MAGIC, EAPO_WINE_HOST_VERSION, 0, 0, 0, 1, 1};
	if (argc != 6)
		return failure("expected endpoint config rate frames channels", &hello, 0);
	char* end = NULL;
	double rate = strtod(argv[3], &end);
	if (*end != '\0' || !isfinite(rate) || rate < 1000 || rate > 1000000)
		return failure("invalid rate", &hello, 0);
	unsigned long frames = strtoul(argv[4], &end, 10);
	if (*end != '\0' || frames == 0 || frames > 65536)
		return failure("invalid frames", &hello, 0);
	unsigned long channels = strtoul(argv[5], &end, 10);
	if (*end != '\0' || channels < 1 || channels > 8)
		return failure("invalid channels", &hello, 0);
	hello.frames = (uint32_t)frames;
	hello.channels = (uint32_t)channels;

	WCHAR endpoint[80], pipeName[100];
	if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[1], -1, endpoint, 80))
		return failure("invalid endpoint", &hello, 0);
	DWORD pid = GetCurrentProcessId();
	DWORD slotbytes = (DWORD)(frames * channels * sizeof(double));
	DWORD bytes = 512 + 2 * slotbytes;
	Open request = {.version = 1, .pid = pid, .bytes = bytes, .linger = 1000};
	swprintf(request.name, 128, L"Local\\%ls.ring.%lu%ls", endpoint, pid, measure ? L"p" : L"");
	swprintf(pipeName, 100, L"\\\\.\\pipe\\%ls", endpoint);
	if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[2], -1, request.config, 260))
		return failure("invalid config path", &hello, 0);

	HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, bytes, request.name);
	if (!mapping || GetLastError() == ERROR_ALREADY_EXISTS)
		return failure("new mapping", &hello, 0);
	Header* header = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
	if (!header)
		return failure("map", &hello, 0);
	HANDLE events[5];
	const WCHAR* suffix[] = {L"work0", L"work1", L"done0", L"done1", L"ready"};
	for (int index = 0; index < 5; ++index)
	{
		WCHAR name[180];
		swprintf(name, 180, L"%ls.%ls", request.name, suffix[index]);
		events[index] = CreateEventW(NULL, index == 4, 0, name);
		if (!events[index])
			return failure("event", &hello, 0);
	}
	header->magic = 0x52504145;
	header->version = 2;
	header->bytes = bytes;
	header->format.rate = rate;
	header->format.frames = (uint32_t)frames;
	header->format.channels[0] = (uint32_t)channels;
	wcscpy(header->format.device, L"WineHost");
	header->producer = pid;
	/* The host must schedule without a producer CPU hint from this bridge. */
	header->cpu = -1;
	header->lanes[0].size = slotbytes;
	header->lanes[0].offset[0] = 512;
	header->lanes[0].offset[1] = 512 + slotbytes;
	header->lanes[1].offset[0] = bytes;
	header->lanes[1].offset[1] = bytes;
	InterlockedExchange(&header->state, 1);

	HANDLE pipe;
	ULONGLONG deadline = GetTickCount64() + 10000;
	for (;;)
	{
		pipe = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (pipe != INVALID_HANDLE_VALUE)
			break;
		if (GetTickCount64() >= deadline)
			return failure("connect to host", &hello, 0);
		Sleep(10);
	}
	DWORD hostReply[2];
	if (transfer(pipe, 1, &request, sizeof(request)) != 1
		|| transfer(pipe, 0, hostReply, sizeof(hostReply)) != 1)
		return failure("open request", &hello, 0);
	CloseHandle(pipe);
	if (hostReply[0] != 0 || WaitForSingleObject(events[4], 10000) != WAIT_OBJECT_0
		|| header->state != 2 || header->consumer != hostReply[1])
		return failure("host rejected stream", &hello, 0);

	if (measure)
	{
		/* Time a disposable stream. The live stream starts from sample zero with
		 * the requested state and never receives calibration audio. */
		double* signal = malloc(slotbytes);
		if (!signal)
			return failure("calibration samples", &hello, 0);
		for (unsigned index = 0; index < frames * channels; ++index)
			signal[index] = 0.125 * sin(index * 0.071) + 0.0625 * sin(index * 0.39);
		LARGE_INTEGER frequency;
		QueryPerformanceFrequency(&frequency);
		/* Pacing matters: a burst can make a plug-in that misses real deadlines
		 * appear cheap. Use the paced 90th percentile of the service cost. */
		enum { Warm = 4, Most = 48 };
		LONGLONG cost[Most];
		unsigned measured = 0;
		const LONGLONG period = (LONGLONG)(frequency.QuadPart * (frames / rate));
		ULONGLONG until = GetTickCount64() + 2500;
		LARGE_INTEGER first;
		QueryPerformanceCounter(&first);
		for (unsigned sequence = 1; sequence <= Warm + Most; ++sequence)
		{
			LARGE_INTEGER start, finish;
			const LONGLONG due = first.QuadPart + (LONGLONG)(sequence - 1) * period;
			for (QueryPerformanceCounter(&start); start.QuadPart < due; QueryPerformanceCounter(&start))
				Sleep(1);
			memcpy((char*)header + header->lanes[0].offset[sequence & 1], signal, slotbytes);
			QueryPerformanceCounter(&start);
			header->publish[0] = start.QuadPart;
			InterlockedExchange(&header->lanes[0].seq, (LONG)sequence);
			SetEvent(events[0]);
			if (WaitForSingleObject(events[2], 2000) != WAIT_OBJECT_0
				|| header->lanes[0].done != (LONG)sequence || header->state != 2)
				return failure("calibration timeout", &hello, 0);
			QueryPerformanceCounter(&finish);
			if (sequence > Warm)
			{
				unsigned at = measured++;
				const LONGLONG value = finish.QuadPart - start.QuadPart;
				for (; at != 0 && cost[at - 1] > value; --at)
					cost[at] = cost[at - 1];
				cost[at] = value;
				if (measured == 12 && cost[measured - 1] * 5 < period)
					break;
			}
			if (GetTickCount64() >= until)
				break;
		}
		pipelinePeriods = measured != 0
			&& cost[(measured * 9 + 9) / 10 - 1] * 100 > period * 45 ? 3 : 1;
		free(signal);
		goto finish;
	}

	{
		HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
		HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
		/* EngineHostCore publishes getStartingLatency before signalling Ready. */
		hello.latencyFrames = InterlockedCompareExchange(&header->latency[0], 0, 0);
		hello.status = 0;
		hello.periods = pipelinePeriods;
		if (transfer(output, 1, &hello, sizeof(hello)) != 1)
			return failure("hello", &hello, 1);
		uint32_t sequence = 0;
		void* message = malloc(sizeof(WineHostReply) + slotbytes);
		if (!message)
			return failure("reply storage", &hello, 1);
		for (;;)
		{
			WineHostBlock block;
			int result = transfer(input, 0, &block, sizeof(block));
			if (result == 0)
				break;
			if (result != 1 || block.frames != frames)
				return failure("input header", &hello, 1);
			++sequence;
			char* slot = (char*)header + header->lanes[0].offset[sequence & 1];
			if (transfer(input, 0, slot, slotbytes) != 1)
				return failure("input data", &hello, 1);
			LARGE_INTEGER now;
			QueryPerformanceCounter(&now);
			header->publish[0] = now.QuadPart;
			InterlockedExchange(&header->lanes[0].seq, (LONG)sequence);
			SetEvent(events[0]);
			if (WaitForSingleObject(events[2], 2000) != WAIT_OBJECT_0
				|| header->lanes[0].done != (LONG)sequence)
				return failure("host block wait", &hello, 1);
			if (header->state != 2)
				return failure("ring fault", &hello, 1);
			WineHostReply reply = {block.seq, 0, header->latency[0], 0};
			memcpy(message, &reply, sizeof(reply));
			memcpy((char*)message + sizeof(reply), slot, slotbytes);
			if (transfer(output, 1, message, sizeof(reply) + slotbytes) != 1)
				return failure("output", &hello, 1);
		}
		free(message);
	}

finish:
	InterlockedExchange(&header->state, 3);
	SetEvent(events[0]);
	SetEvent(events[1]);
	for (int index = 0; index < 5; ++index)
		CloseHandle(events[index]);
	UnmapViewOfFile(header);
	CloseHandle(mapping);
	return 0;
}

int main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "--edit") == 0)
		return edit(argv[2]);
	int result = stream(argc, argv, 1);
	return result != 0 ? result : stream(argc, argv, 0);
}
