// SPDX-License-Identifier: GPL-2.0-or-later
#include "android/session/SharedRing.h"

#include <cstdio>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char** argv)
{
	if (argc != 2)
		return 2;
	const int fd = open(argv[1], O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return 2;
	struct stat info{};
	if (fstat(fd, &info) != 0 || info.st_size != static_cast<off_t>(eapo::session::SharedRing::mappingBytes(8)))
	{
		close(fd);
		return 2;
	}
	const size_t size = static_cast<size_t>(info.st_size);
	void* mapping = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mapping == MAP_FAILED)
	{
		close(fd);
		return 2;
	}
	eapo::session::SharedRing ring;
	bool valid = ring.attach(mapping, size) && ring.capacity() == 8 && ring.writeFrames() == 14
		&& ring.readFrames() == 6 && ring.droppedFrames() == 4 && ring.lastWriteMonotonicNs() == 123456789;
	float left[8]{}, right[8]{};
	float* channels[] = {left, right};
	uint64_t timestamp = 0;
	bool invalid = false;
	uint32_t consumed = 0;
	for (const uint32_t limit : {3u, 5u})
	{
		if (!valid)
			break;
		const uint32_t count = ring.consume(channels, limit, timestamp, invalid);
		valid = !invalid && count == limit && timestamp == 123456789;
		for (uint32_t i = 0; i < count; ++i)
		{
			const auto frame = static_cast<int>(consumed + i);
			valid = valid && left[i] == (1000 + frame * 17) / 32768.0f
				&& right[i] == (-1000 - frame * 11) / 32768.0f;
		}
		consumed += count;
	}
	valid = valid && consumed == 8 && ring.readFrames() == 14 && ring.fill() == 0;
	munmap(mapping, size);
	close(fd);
	std::puts(valid ? "C++ SharedRing: header, wrap, stereo PCM, timestamp, drops and read publication PASS" : "C++ SharedRing: FAIL");
	return valid ? 0 : 1;
}
