/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Execute the adjacent packaged GNU loader, never a writable payload file.
*/
#define _POSIX_C_SOURCE 200809L
#include <asm/hwcap.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <unistd.h>

/* Wine uses this sanitized userspace ID-register ABI for its SMBIOS tables.
 * No undocumented or privileged register is requested. */
static int cpuRegistry(void)
{
	if (!(getauxval(AT_HWCAP) & HWCAP_CPUID))
		return 1;
	unsigned long value;
#define READ_REG(id) do { \
	__asm__ volatile(".inst 0xd5300000 | (" #id " << 5)\n\tmov %0, x0" : "=r"(value) :: "x0"); \
	printf("\"CP %04X\"=hex(b):", id); \
	for (int i = 0; i < 8; ++i) \
		printf("%s%02lx", i ? "," : "", (value >> (i * 8)) & 255); \
	putchar('\n'); \
} while (0)
	READ_REG(0x4020);
	READ_REG(0x4021);
	READ_REG(0x4024);
	READ_REG(0x4030);
	READ_REG(0x4031);
	READ_REG(0x4032);
	READ_REG(0x4038);
	READ_REG(0x4039);
	READ_REG(0x403a);
	READ_REG(0x5801);
#undef READ_REG
	return 0;
}

int main(int argc, char** argv)
{
	if (argc == 2 && !strcmp(argv[1], "--cpu-registry"))
		return cpuRegistry();
	char directory[PATH_MAX], loader[2 * PATH_MAX], libraries[2 * PATH_MAX], image[2 * PATH_MAX];
	ssize_t length = readlink("/proc/self/exe", directory, sizeof(directory) - 1);
	if (length < 1 || (size_t)length >= sizeof(directory) - 1)
		return 125;
	directory[length] = '\0';
	char* name = strrchr(directory, '/');
	if (!name)
		return 125;
	int server = !strcmp(name + 1, "libvst_wineserver.so");
	*name = '\0';
	/* The engine names the unpacked runtime; Wine passes it on to the processes it starts. */
	const char* payload = getenv("VST_FOREIGN_PAYLOAD");
	if (!payload || payload[0] != '/' || strlen(payload) >= PATH_MAX)
	{
		fputs("VST_FOREIGN_PAYLOAD must be an absolute folder\n", stderr);
		return 125;
	}
	snprintf(loader, sizeof(loader), "%s/libvst_rtld.so", directory);
	snprintf(libraries, sizeof(libraries), "%s/runtime/files/lib", payload);
	snprintf(image, sizeof(image), "%s/runtime-win/files/%s", payload,
		server ? "wineserver-image" : "lib/wine/aarch64-unix/wine-image");
	/* Skip the initial preloader attempt using Wine's second-launch marker.
	 * This does not relocate the loader used by nested guest CreateProcess. */
	if (!server && argc > 1 && argv[1][0] != '-' && setenv("WINELOADERNOEXEC", "1", 1))
		return 125;
	char** command = calloc((size_t)argc + 7, sizeof(*command));
	if (!command)
		return 125;
	command[0] = loader;
	command[1] = "--inhibit-cache";
	command[2] = "--library-path";
	command[3] = libraries;
	command[4] = image;
	for (int i = 1; i < argc; ++i)
		command[i + 4] = argv[i];
	execv(loader, command);
	perror("exec GNU loader");
	free(command);
	return 126;
}
