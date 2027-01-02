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
	uint32_t editOpenStatus;
	uint32_t editStallKind;
	uint32_t editExitKind;
	uint32_t editPanel; /* a PanelMode */
} Control;

/* What the edit stand-in does with the plug-in editor requests. */
enum PanelMode
{
	panelAbsent = 0, /* a host from before these requests */
	panelSmall = 1, /* a 4x3 canvas */
	panelLarge = 2, /* a 1024x640 canvas, 2.5 MiB */
	panelMalformed = 3, /* a dirty rectangle past the canvas */
	panelBusyLegacy = 4,
	panelBusy = 5
};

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
	Control control = {1.0, 0, 1, 0, -1, -1, 0, 0, 0, EAPO_WINE_HOST_VERSION, -1, 0, 0, 0, 0, 0};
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
		if (sscanf(line, "reply_latency=%" SCNd32, &control.replyLatency) == 1)
			continue;
		if (sscanf(line, "edit_open_status=%" SCNu32, &control.editOpenStatus) == 1)
			continue;
		if (sscanf(line, "edit_stall_kind=%" SCNu32, &control.editStallKind) == 1)
			continue;
		if (sscanf(line, "edit_exit_kind=%" SCNu32, &control.editExitKind) == 1)
			continue;
		(void)sscanf(line, "edit_panel=%" SCNu32, &control.editPanel);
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
	if (argc != 7 || strcmp(argv[2], "--endpoint") != 0 || strcmp(argv[4], "--linger") != 0
		|| strcmp(argv[6], "--edit-pipe") != 0)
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

enum { editHeaderBytes = 8, editBufferBytes = 2048 };
static const uint32_t maxEditPayload = 64u << 20;

typedef struct
{
	unsigned char data[editBufferBytes];
	size_t size;
} EditBuffer;

static uint32_t editReadU32(const unsigned char* data)
{
	return (uint32_t)data[0] | (uint32_t)data[1] << 8
		| (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static uint64_t editReadU64(const unsigned char* data)
{
	uint64_t value = 0;
	for (unsigned byte = 0; byte < 8; ++byte)
		value |= (uint64_t)data[byte] << (byte * 8);
	return value;
}

static int editPutU16(EditBuffer* buffer, uint16_t value)
{
	if (buffer->size + 2 > sizeof(buffer->data))
		return 0;
	buffer->data[buffer->size++] = (unsigned char)value;
	buffer->data[buffer->size++] = (unsigned char)(value >> 8);
	return 1;
}

static int editPutU32(EditBuffer* buffer, uint32_t value)
{
	if (buffer->size + 4 > sizeof(buffer->data))
		return 0;
	for (unsigned byte = 0; byte < 4; ++byte)
		buffer->data[buffer->size++] = (unsigned char)(value >> (byte * 8));
	return 1;
}

static int editPutU64(EditBuffer* buffer, uint64_t value)
{
	if (buffer->size + 8 > sizeof(buffer->data))
		return 0;
	for (unsigned byte = 0; byte < 8; ++byte)
		buffer->data[buffer->size++] = (unsigned char)(value >> (byte * 8));
	return 1;
}

static int editPutDouble(EditBuffer* buffer, double value)
{
	uint64_t bits = 0;
	memcpy(&bits, &value, sizeof(bits));
	return editPutU64(buffer, bits);
}

static int editPutRawText(EditBuffer* buffer, const char* text)
{
	for (const unsigned char* cursor = (const unsigned char*)text; *cursor != '\0'; ++cursor)
		if (!editPutU16(buffer, *cursor))
			return 0;
	return 1;
}

static int editPutString(EditBuffer* buffer, const char* text)
{
	const size_t length = strlen(text);
	return length <= UINT16_MAX && editPutU16(buffer, (uint16_t)length)
		&& editPutRawText(buffer, text);
}

static int sendEditReply(uint32_t status, const EditBuffer* payload)
{
	unsigned char header[editHeaderBytes];
	for (unsigned byte = 0; byte < 4; ++byte)
	{
		header[byte] = (unsigned char)(status >> (byte * 8));
		header[4 + byte] = (unsigned char)((uint32_t)payload->size >> (byte * 8));
	}
	return transfer(STDOUT_FILENO, 1, header, sizeof(header)) == 1
		&& (payload->size == 0 || transfer(STDOUT_FILENO, 1,
			(void*)payload->data, payload->size) == 1);
}

typedef struct
{
	uint32_t width;
	uint32_t height;
	uint64_t frame;
	uint32_t edits;
	uint32_t left;
	uint32_t top;
	uint32_t dirtyWidth;
	uint32_t dirtyHeight;
} PanelPicture;

/* A picture is larger than EditBuffer. It goes out in pieces of uneven size with
 * pauses between them, as a pipe delivers it. */
static int sendPanelPicture(const PanelPicture* picture)
{
	const size_t pixelBytes = (size_t)picture->dirtyWidth * picture->dirtyHeight * 4;
	unsigned char* pixels = malloc(pixelBytes == 0 ? 1 : pixelBytes);
	if (pixels == NULL)
		return 0;
	for (size_t pixel = 0; pixel < pixelBytes / 4; ++pixel)
	{
		pixels[pixel * 4] = (unsigned char)pixel;
		pixels[pixel * 4 + 1] = (unsigned char)(pixel >> 8);
		pixels[pixel * 4 + 2] = (unsigned char)(pixel >> 16);
		pixels[pixel * 4 + 3] = 255;
	}
	EditBuffer fields = {{0}, 0};
	int ok = editPutU32(&fields, 0) && editPutU32(&fields, (uint32_t)(36 + pixelBytes))
		&& editPutU32(&fields, picture->width) && editPutU32(&fields, picture->height)
		&& editPutU64(&fields, picture->frame) && editPutU32(&fields, picture->edits)
		&& editPutU32(&fields, picture->left) && editPutU32(&fields, picture->top)
		&& editPutU32(&fields, picture->dirtyWidth) && editPutU32(&fields, picture->dirtyHeight)
		&& transfer(STDOUT_FILENO, 1, fields.data, fields.size) == 1;
	for (size_t sent = 0; ok && sent < pixelBytes;)
	{
		const size_t rest = pixelBytes - sent;
		const size_t piece = rest < 300001 ? rest : 300001;
		sleepUs(1000);
		ok = transfer(STDOUT_FILENO, 1, pixels + sent, piece) == 1;
		sent += piece;
	}
	free(pixels);
	return ok;
}

static int captureEditOpen(const char* payloadRoot, const unsigned char* payload, uint32_t bytes)
{
	char path[1200];
	if (bytes < 16 || (bytes & 1u) != 0
		|| snprintf(path, sizeof(path), "%s/tmp/edit-open-payload.bin", payloadRoot) >= (int)sizeof(path))
		return 0;
	FILE* file = fopen(path, "wb");
	if (file == NULL)
		return 0;
	const size_t textBytes = bytes - 16;
	const int wrote = fwrite(payload + 16, 1, textBytes, file) == textBytes;
	return fclose(file) == 0 && wrote;
}

static int runEdit(int argc, char** argv, const char* payloadRoot)
{
	if (argc != 4 || strcmp(argv[2], "--edit") != 0)
	{
		fprintf(stderr, "stand-in launcher: invalid edit relay arguments\n");
		return 2;
	}
	pid_t host = -1;
	if (!hostForEndpoint(payloadRoot, argv[3], &host))
		return 2;
	(void)host;
	const Control control = readControl(payloadRoot);
	signal(SIGPIPE, SIG_IGN);
	int hello = 0;
	int extended = 0;
	int opened = 0;
	double gain = 0.25; /* parameter 10, the one writable parameter */
	int panelOpen = 0;
	uint64_t panelFrame = 0;
	uint32_t panelEdits = 0;
	for (;;)
	{
		unsigned char header[editHeaderBytes];
		const int headerRead = transfer(STDIN_FILENO, 0, header, sizeof(header));
		if (headerRead == 0)
			return 0;
		if (headerRead != 1)
			return 2;
		const uint32_t kind = editReadU32(header);
		const uint32_t bytes = editReadU32(header + 4);
		if (bytes > maxEditPayload)
			return 2;
		unsigned char* payload = malloc(bytes == 0 ? 1 : bytes);
		if (payload == NULL || (bytes != 0 && transfer(STDIN_FILENO, 0, payload, bytes) != 1))
		{
			free(payload);
			return 2;
		}
		if (control.editExitKind == kind)
		{
			free(payload);
			return 0;
		}
		if (control.editStallKind == kind)
		{
			free(payload);
			for (;;)
				pause();
		}

		EditBuffer reply = {{0}, 0};
		uint32_t status = 0;
		int valid = 1;
		int replied = 0;
		switch (kind)
		{
		case 1:
			valid = !hello && bytes == 4 && editReadU32(payload) == 1
				&& editPutU32(&reply, 1);
			if (valid)
				hello = 1;
			break;
		case 2:
			valid = hello && !opened && bytes >= 16 && (bytes & 1u) == 0
				&& captureEditOpen(payloadRoot, payload, bytes);
			if (valid && control.editOpenStatus != 0)
			{
				status = control.editOpenStatus;
				valid = editPutRawText(&reply, "stand-in Open failed");
			}
			else if (valid)
			{
				valid = editPutRawText(&reply, "Stand-in plug-in");
				opened = valid;
			}
			break;
		case 3:
			valid = hello && opened && bytes == 0
				&& editPutU32(&reply, 2)
				&& editPutU32(&reply, 10) && editPutU32(&reply, 1)
				&& editPutDouble(&reply, gain) && editPutString(&reply, "Gain")
				&& editPutString(&reply, "dB") && editPutString(&reply, "-12 dB")
				&& editPutU32(&reply, 11) && editPutU32(&reply, 2)
				&& editPutDouble(&reply, 0.75) && editPutString(&reply, "Meter")
				&& editPutString(&reply, "") && editPutString(&reply, "0.75");
			break;
		case 4:
			/* Only parameter 10 is writable; the real host refuses the others. */
			if (hello && opened && bytes == 12 && editReadU32(payload) == 10)
			{
				const uint64_t bits = editReadU64(payload + 4);
				memcpy(&gain, &bits, sizeof(gain));
				valid = editPutDouble(&reply, gain) && editPutString(&reply, "updated");
			}
			else
				valid = 0;
			break;
		case 5:
			if (hello && opened && bytes == 0)
			{
				/* The body VSTPluginCommand::serialize() writes for a parameter map. */
				char body[64];
				valid = snprintf(body, sizeof(body), " Gain %.17g", gain) < (int)sizeof(body)
					&& editPutRawText(&reply, body);
			}
			else
				valid = 0;
			break;
		case 6:
			valid = hello && bytes == 0;
			break;
		case 7:
			if (control.editPanel == panelBusyLegacy || control.editPanel == panelBusy)
			{
				status = extended ? 5 : 4;
				valid = editPutRawText(&reply, extended ? "Busy" : "Another plug-in editor is open.");
				break;
			}
			valid = control.editPanel != panelAbsent && opened && !panelOpen && bytes == 8
				&& editPutU32(&reply, control.editPanel == panelLarge ? 1024 : 4)
				&& editPutU32(&reply, control.editPanel == panelLarge ? 640 : 3);
			panelOpen = panelOpen || valid;
			break;
		case 8:
			valid = control.editPanel != panelAbsent && panelOpen && bytes >= 16;
			if (valid)
			{
				/* Each input counts as an edit; a canvas the client knows is not sent again. */
				PanelPicture picture = {4, 3, 0, 0, 0, 0, 0, 0};
				if (control.editPanel == panelLarge)
				{
					picture.width = 1024;
					picture.height = 640;
				}
				const uint32_t inputs = editReadU32(payload + 12);
				panelEdits += inputs;
				if (editReadU64(payload + 4) != panelFrame || panelFrame == 0 || inputs != 0)
				{
					++panelFrame;
					picture.dirtyWidth = picture.width;
					picture.dirtyHeight = picture.height;
				}
				if (control.editPanel == panelMalformed)
					picture.left = 1;
				picture.frame = panelFrame;
				picture.edits = panelEdits;
				replied = sendPanelPicture(&picture);
				if (!replied)
				{
					free(payload);
					return 2;
				}
			}
			break;
		case 9:
			valid = control.editPanel != panelAbsent && panelOpen && bytes == 0;
			panelOpen = panelOpen && !valid;
			break;
		case 10:
			valid = hello && bytes == 0 && control.editPanel == panelBusy;
			extended = valid;
			break;
		default:
			valid = 0;
			break;
		}
		free(payload);
		if (replied)
			continue;
		if (!valid)
		{
			status = 1;
			reply.size = 0;
			if (!editPutRawText(&reply, "stand-in rejected edit request"))
				return 2;
		}
		if (!sendEditReply(status, &reply))
			return 2;
		if (kind == 6)
			return 0;
	}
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
	if (strcmp(argv[1], "C:\\relay2.exe") == 0 && argc >= 3 && strcmp(argv[2], "--edit") == 0)
		return runEdit(argc, argv, payload);
	if (strcmp(argv[1], "C:\\relay2.exe") == 0)
		return runRelay(argc, argv, payload);
	fprintf(stderr, "stand-in launcher: unmapped Windows executable\n");
	return 2;
}
