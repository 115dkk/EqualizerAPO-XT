/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../../vst/winehost/Wire.h"

typedef struct
{
	double gain;
	int32_t latencyFrames;
	uint32_t periods;
	unsigned costUs;
	long exitBlock;
	long stallBlock;
	unsigned stallUs;
	int32_t status;
	int badMagic;
	uint32_t version;
	long replyLatencyBlock;
	int32_t replyLatency;
} Control;

static volatile sig_atomic_t stopping;
static char cleanupPath[1200];

static void stopHost(int signalNumber)
{
	(void)signalNumber;
	stopping = 1;
}

static int transfer(int descriptor, int writeData, void* data, size_t bytes)
{
	size_t total = 0;
	while (total < bytes)
	{
		ssize_t count = writeData ? write(descriptor, (char*)data + total, bytes - total)
			: read(descriptor, (char*)data + total, bytes - total);
		if (count > 0)
		{
			total += (size_t)count;
			continue;
		}
		if (count < 0 && errno == EINTR)
			continue;
		if (count == 0 && !writeData && total == 0)
			return 0;
		return -1;
	}
	return 1;
}

static void sleepUs(unsigned microseconds)
{
	struct timespec remaining;
	remaining.tv_sec = (time_t)(microseconds / 1000000);
	remaining.tv_nsec = (long)(microseconds % 1000000) * 1000;
	while (nanosleep(&remaining, &remaining) != 0 && errno == EINTR)
	{
	}
}

static int mapWindowsPath(const char* payload, const char* windowsPath, char* output, size_t capacity)
{
	if (windowsPath[0] != 'C' || windowsPath[1] != ':' || windowsPath[2] != '\\')
		return 0;
	int count = snprintf(output, capacity, "%s/wine-prefix/drive_c/%s", payload, windowsPath + 3);
	if (count < 0 || (size_t)count >= capacity)
		return 0;
	for (char* cursor = output; *cursor != '\0'; ++cursor)
		if (*cursor == '\\')
			*cursor = '/';
	return 1;
}

static int readPid(const char* path, pid_t* pid)
{
	FILE* file = fopen(path, "r");
	long value = -1;
	if (file == NULL)
		return 0;
	int matched = fscanf(file, "%ld", &value);
	fclose(file);
	if (matched != 1 || value <= 0)
		return 0;
	*pid = (pid_t)value;
	return 1;
}

static int processAlive(pid_t pid)
{
	if (kill(pid, 0) != 0 && errno != EPERM)
		return 0;
	/* kill(pid, 0) still succeeds for an unreaped child. A killed host remains a
	 * zombie until Runtime observes it, but its relay must stop immediately. */
	char path[64];
	if (snprintf(path, sizeof(path), "/proc/%ld/stat", (long)pid) >= (int)sizeof(path))
		return 0;
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return 0;
	char status[512];
	const char* readStatus = fgets(status, sizeof(status), file);
	fclose(file);
	if (readStatus == NULL)
		return 0;
	const char* endName = strrchr(status, ')');
	return endName != NULL && endName[1] == ' ' && endName[2] != 'Z';
}

static Control readControl(const char* payload)
{
	Control control = {1.0, 0, 1, 0, -1, -1, 0, 0, 0, EAPO_WINE_HOST_VERSION, -1, 0};
	char path[1200];
	if (snprintf(path, sizeof(path), "%s/tmp/winehost-control", payload) >= (int)sizeof(path))
		return control;
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return control;
	char line[256];
	while (fgets(line, sizeof(line), file) != NULL)
	{
		if (sscanf(line, "gain=%lf", &control.gain) == 1)
			continue;
		if (sscanf(line, "latency=%" SCNd32, &control.latencyFrames) == 1)
			continue;
		if (sscanf(line, "periods=%" SCNu32, &control.periods) == 1)
			continue;
		if (sscanf(line, "cost_us=%u", &control.costUs) == 1)
			continue;
		if (sscanf(line, "exit_block=%ld", &control.exitBlock) == 1)
			continue;
		if (sscanf(line, "stall_block=%ld", &control.stallBlock) == 1)
			continue;
		if (sscanf(line, "stall_us=%u", &control.stallUs) == 1)
			continue;
		if (sscanf(line, "status=%" SCNd32, &control.status) == 1)
			continue;
		if (sscanf(line, "bad_magic=%d", &control.badMagic) == 1)
			continue;
		if (sscanf(line, "version=%" SCNu32, &control.version) == 1)
			continue;
		if (sscanf(line, "reply_latency_block=%ld", &control.replyLatencyBlock) == 1)
			continue;
		(void)sscanf(line, "reply_latency=%" SCNd32, &control.replyLatency);
	}
	fclose(file);
	return control;
}

static int writePidFile(const char* path, pid_t pid)
{
	FILE* file = fopen(path, "w");
	if (file == NULL)
		return 0;
	int wrote = fprintf(file, "%ld\n", (long)pid) > 0;
	int ok = fclose(file) == 0 && wrote;
	if (!ok)
		unlink(path);
	return ok;
}

static int runHost(int argc, char** argv, const char* payload)
{
	if (argc != 6 || strcmp(argv[2], "--endpoint") != 0 || strcmp(argv[4], "--linger") != 0)
	{
		fprintf(stderr, "stand-in launcher: invalid host arguments\n");
		return 2;
	}
	char executable[1200];
	if (!mapWindowsPath(payload, argv[1], executable, sizeof(executable)) || access(executable, F_OK) != 0)
	{
		fprintf(stderr, "stand-in launcher: host path does not map into the payload\n");
		return 2;
	}
	if (snprintf(cleanupPath, sizeof(cleanupPath), "%s/tmp/host-%s.pid", payload, argv[3])
		>= (int)sizeof(cleanupPath) || !writePidFile(cleanupPath, getpid()))
	{
		fprintf(stderr, "stand-in launcher: cannot record host pid\n");
		return 2;
	}
	char startsPath[1200];
	if (snprintf(startsPath, sizeof(startsPath), "%s/tmp/host-starts", payload) < (int)sizeof(startsPath))
	{
		FILE* starts = fopen(startsPath, "a");
		if (starts != NULL)
		{
			fprintf(starts, "%ld\n", (long)getpid());
			fclose(starts);
		}
	}
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = stopHost;
	sigemptyset(&action.sa_mask);
	if (sigaction(SIGTERM, &action, NULL) != 0 || sigaction(SIGINT, &action, NULL) != 0)
	{
		unlink(cleanupPath);
		return 2;
	}
	while (!stopping)
		pause();
	unlink(cleanupPath);
	return 0;
}

static int hostForEndpoint(const char* payload, const char* endpoint, pid_t* host)
{
	char path[1200];
	if (snprintf(path, sizeof(path), "%s/tmp/host-%s.pid", payload, endpoint) >= (int)sizeof(path))
		return 0;
	for (unsigned attempt = 0; attempt < 200; ++attempt)
	{
		if (readPid(path, host) && processAlive(*host))
			return 1;
		sleepUs(5000);
	}
	return 0;
}

static const char* configIdentity(const char* config)
{
	const char* prefix = "C:\\config\\";
	if (strncmp(config, prefix, strlen(prefix)) != 0)
		return NULL;
	return config + strlen(prefix);
}

static int runRelay(int argc, char** argv, const char* payload)
{
	if (argc != 7)
	{
		fprintf(stderr, "stand-in launcher: invalid relay arguments\n");
		return 2;
	}
	char* end = NULL;
	double rate = strtod(argv[4], &end);
	if (*end != '\0' || !isfinite(rate) || rate < 1000 || rate > 1000000)
		return 2;
	unsigned long frameValue = strtoul(argv[5], &end, 10);
	if (*end != '\0' || frameValue == 0 || frameValue > 65536)
		return 2;
	unsigned long channelValue = strtoul(argv[6], &end, 10);
	if (*end != '\0' || channelValue == 0 || channelValue > 8)
		return 2;
	uint32_t frames = (uint32_t)frameValue;
	uint32_t channels = (uint32_t)channelValue;
	Control control = readControl(payload);
	WineHostHello hello = {control.badMagic ? UINT32_C(0x11111111) : EAPO_WINE_HOST_MAGIC,
		control.version, frames, channels, control.latencyFrames, control.status, control.periods};
	pid_t host = -1;
	if (!hostForEndpoint(payload, argv[2], &host))
		hello.status = 1;
	char mappedConfig[1200];
	if (!mapWindowsPath(payload, argv[3], mappedConfig, sizeof(mappedConfig)) || access(mappedConfig, R_OK) != 0)
		hello.status = 1;
	if (transfer(STDOUT_FILENO, 1, &hello, sizeof(hello)) != 1 || hello.status != 0)
		return 2;

	const char* identityStart = configIdentity(argv[3]);
	char identity[256];
	if (identityStart == NULL)
		return 2;
	const char* separator = strchr(identityStart, '\\');
	if (separator == NULL || separator == identityStart || (size_t)(separator - identityStart) >= sizeof(identity))
		return 2;
	memcpy(identity, identityStart, (size_t)(separator - identityStart));
	identity[separator - identityStart] = '\0';
	if (snprintf(cleanupPath, sizeof(cleanupPath), "%s/tmp/relay-%s.pid", payload, identity)
		>= (int)sizeof(cleanupPath) || !writePidFile(cleanupPath, getpid()))
		return 2;

	signal(SIGPIPE, SIG_IGN);
	const size_t sampleCount = (size_t)frames * channels;
	if (sampleCount > SIZE_MAX / sizeof(double)
		|| control.latencyFrames < 0 || control.latencyFrames > 1000000)
		return 2;
	const size_t delayCount = (size_t)channels * (uint32_t)control.latencyFrames;
	if (delayCount > SIZE_MAX / sizeof(double))
		return 2;
	double* samples = calloc(sampleCount, sizeof(double));
	double* delay = delayCount == 0 ? NULL : calloc(delayCount, sizeof(double));
	void* replyStorage = malloc(sizeof(WineHostReply) + sampleCount * sizeof(double));
	if (samples == NULL || (delayCount != 0 && delay == NULL) || replyStorage == NULL)
	{
		free(replyStorage);
		free(delay);
		free(samples);
		unlink(cleanupPath);
		return 2;
	}
	uint32_t delayPosition = 0;
	long blockIndex = 0;
	int exitCode = 0;
	for (;;)
	{
		WineHostBlock block;
		int result = transfer(STDIN_FILENO, 0, &block, sizeof(block));
		if (result == 0)
			break;
		if (result != 1 || block.frames != frames
			|| transfer(STDIN_FILENO, 0, samples, sampleCount * sizeof(double)) != 1)
		{
			exitCode = 2;
			break;
		}
		if (!processAlive(host) || blockIndex == control.exitBlock)
			break;
		if (blockIndex == control.stallBlock)
			sleepUs(control.stallUs);
		if (control.costUs != 0)
			sleepUs(control.costUs);
		if (control.latencyFrames == 0)
		{
			for (size_t index = 0; index < sampleCount; ++index)
				samples[index] *= control.gain;
		}
		else
		{
			const uint32_t delayLength = (uint32_t)control.latencyFrames;
			for (uint32_t frame = 0; frame < frames; ++frame)
			{
				for (uint32_t channel = 0; channel < channels; ++channel)
				{
					size_t sample = (size_t)channel * frames + frame;
					size_t delayed = (size_t)channel * delayLength + delayPosition;
					double output = delay[delayed];
					delay[delayed] = samples[sample];
					samples[sample] = output * control.gain;
				}
				delayPosition = (delayPosition + 1) % delayLength;
			}
		}
		int32_t replyLatency = blockIndex >= control.replyLatencyBlock
			&& control.replyLatencyBlock >= 0 ? control.replyLatency : control.latencyFrames;
		WineHostReply reply = {block.seq, 0, replyLatency, 0};
		memcpy(replyStorage, &reply, sizeof(reply));
		memcpy((char*)replyStorage + sizeof(reply), samples, sampleCount * sizeof(double));
		if (transfer(STDOUT_FILENO, 1, replyStorage,
			sizeof(reply) + sampleCount * sizeof(double)) != 1)
			break;
		++blockIndex;
	}
	free(replyStorage);
	free(delay);
	free(samples);
	unlink(cleanupPath);
	return exitCode;
}

int main(int argc, char** argv)
{
	const char* payload = getenv("VST_FOREIGN_PAYLOAD");
	if (payload == NULL || *payload == '\0' || argc < 2)
		return 2;
	if (strcmp(argv[1], "C:\\app\\H.exe") == 0)
		return runHost(argc, argv, payload);
	if (strcmp(argv[1], "C:\\relay2.exe") == 0)
		return runRelay(argc, argv, payload);
	fprintf(stderr, "stand-in launcher: unmapped Windows executable\n");
	return 2;
}
