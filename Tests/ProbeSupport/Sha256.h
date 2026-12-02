/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#endif

namespace probesupport
{
#ifdef _WIN32
inline std::string sha256Hex(const void* data, size_t bytes)
{
	BCRYPT_ALG_HANDLE algorithm = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	unsigned char digest[32] = {};
	std::string hex;
	if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return hex;
	if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0)
	{
		if (BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(bytes), 0) == 0
			&& BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0)
		{
			static constexpr char digits[] = "0123456789abcdef";
			for (unsigned char byte : digest) { hex.push_back(digits[byte >> 4]); hex.push_back(digits[byte & 15]); }
		}
		BCryptDestroyHash(hash);
	}
	BCryptCloseAlgorithmProvider(algorithm, 0);
	return hex;
}
#else
inline std::string sha256Hex(const void* data, size_t bytes)
{
	static constexpr uint32_t constants[64] = {
		0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
		0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
		0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
		0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
		0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
		0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
		0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
		0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
	auto rotate = [](uint32_t value, unsigned bits) { return (value >> bits) | (value << (32 - bits)); };
	uint32_t state[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
	const size_t padded = ((bytes + 9 + 63) / 64) * 64;
	std::vector<unsigned char> message(padded, 0);
	if (bytes != 0) std::memcpy(message.data(), data, bytes);
	message[bytes] = 0x80;
	const uint64_t bits = static_cast<uint64_t>(bytes) * 8;
	for (unsigned index = 0; index < 8; ++index) message[padded - 1 - index] = static_cast<unsigned char>(bits >> (8 * index));
	for (size_t block = 0; block < padded; block += 64)
	{
		uint32_t words[64]{};
		for (unsigned index = 0; index < 16; ++index)
			words[index] = uint32_t(message[block + 4*index]) << 24 | uint32_t(message[block + 4*index+1]) << 16
				| uint32_t(message[block + 4*index+2]) << 8 | message[block + 4*index+3];
		for (unsigned index = 16; index < 64; ++index)
		{
			const uint32_t s0 = rotate(words[index-15],7) ^ rotate(words[index-15],18) ^ (words[index-15] >> 3);
			const uint32_t s1 = rotate(words[index-2],17) ^ rotate(words[index-2],19) ^ (words[index-2] >> 10);
			words[index] = words[index-16] + s0 + words[index-7] + s1;
		}
		uint32_t a=state[0],b=state[1],c=state[2],d=state[3],e=state[4],f=state[5],g=state[6],h=state[7];
		for (unsigned index = 0; index < 64; ++index)
		{
			const uint32_t s1=rotate(e,6)^rotate(e,11)^rotate(e,25), choice=(e&f)^((~e)&g);
			const uint32_t temp1=h+s1+choice+constants[index]+words[index];
			const uint32_t s0=rotate(a,2)^rotate(a,13)^rotate(a,22), majority=(a&b)^(a&c)^(b&c);
			const uint32_t temp2=s0+majority;
			h=g;g=f;f=e;e=d+temp1;d=c;c=b;b=a;a=temp1+temp2;
		}
		state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;state[4]+=e;state[5]+=f;state[6]+=g;state[7]+=h;
	}
	static constexpr char digits[] = "0123456789abcdef";
	std::string hex;
	hex.reserve(64);
	for (uint32_t word : state) for (int shift = 28; shift >= 0; shift -= 4) hex.push_back(digits[(word >> shift) & 15]);
	return hex;
}
#endif
inline std::string sha256Hex(const std::vector<unsigned char>& data) { return sha256Hex(data.data(), data.size()); }
}
