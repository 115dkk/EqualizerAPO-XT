/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;

static void stopServer(int signalNumber)
{
	(void)signalNumber;
	stopping = 1;
}

static int installSignals(void)
{
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = stopServer;
	sigemptyset(&action.sa_mask);
	return sigaction(SIGTERM, &action, NULL) == 0 && sigaction(SIGINT, &action, NULL) == 0;
}

int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;
	const char* prefix = getenv("WINEPREFIX");
	if (prefix == NULL || *prefix == '\0')
	{
		fprintf(stderr, "stand-in wineserver: WINEPREFIX is missing\n");
		return 2;
	}
	struct stat prefixStatus;
	if (stat(prefix, &prefixStatus) != 0)
	{
		perror("stand-in wineserver: stat prefix");
		return 2;
	}
	char wineserverDirectory[1024];
	char serverDirectory[1024];
	if (snprintf(wineserverDirectory, sizeof(wineserverDirectory), "%s/.wineserver", prefix)
		>= (int)sizeof(wineserverDirectory)
		|| snprintf(serverDirectory, sizeof(serverDirectory), "%s/server-%llx-%llx", wineserverDirectory,
			(unsigned long long)prefixStatus.st_dev, (unsigned long long)prefixStatus.st_ino)
		>= (int)sizeof(serverDirectory))
	{
		fprintf(stderr, "stand-in wineserver: prefix path is too long\n");
		return 2;
	}
	if ((mkdir(wineserverDirectory, 0700) != 0 && errno != EEXIST)
		|| (mkdir(serverDirectory, 0700) != 0 && errno != EEXIST))
	{
		perror("stand-in wineserver: mkdir");
		return 2;
	}
	char lockPath[1100];
	if (snprintf(lockPath, sizeof(lockPath), "%s/lock", serverDirectory) >= (int)sizeof(lockPath))
		return 2;
	int lockDescriptor = open(lockPath, O_RDWR | O_CREAT, 0600);
	if (lockDescriptor < 0)
	{
		perror("stand-in wineserver: open lock");
		return 2;
	}
	struct flock lock;
	memset(&lock, 0, sizeof(lock));
	lock.l_type = F_WRLCK;
	lock.l_whence = SEEK_SET;
	lock.l_len = 1;
	if (fcntl(lockDescriptor, F_SETLK, &lock) != 0)
	{
		perror("stand-in wineserver: lock");
		close(lockDescriptor);
		return 2;
	}
	if (chdir(serverDirectory) != 0)
	{
		perror("stand-in wineserver: chdir");
		close(lockDescriptor);
		return 2;
	}
	int socketDescriptor = socket(AF_UNIX, SOCK_STREAM, 0);
	if (socketDescriptor < 0)
	{
		perror("stand-in wineserver: socket");
		close(lockDescriptor);
		return 2;
	}
	struct sockaddr_un address;
	memset(&address, 0, sizeof(address));
	address.sun_family = AF_UNIX;
	strcpy(address.sun_path, "socket");
	unlink("socket");
	if (bind(socketDescriptor, (struct sockaddr*)&address,
		offsetof(struct sockaddr_un, sun_path) + strlen(address.sun_path) + 1) != 0
		|| listen(socketDescriptor, 1) != 0)
	{
		perror("stand-in wineserver: bind/listen");
		close(socketDescriptor);
		close(lockDescriptor);
		return 2;
	}
	if (!installSignals())
	{
		perror("stand-in wineserver: sigaction");
		unlink("socket");
		close(socketDescriptor);
		close(lockDescriptor);
		return 2;
	}
	while (!stopping)
		pause();
	unlink("socket");
	close(socketDescriptor);
	close(lockDescriptor);
	return 0;
}
