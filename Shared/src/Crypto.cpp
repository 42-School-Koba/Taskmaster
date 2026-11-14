#pragma region "Includes"

	#include "Crypto.hpp"

	#include <cstdint>															// uint32_t, uint64_t
	#include <cstring>															// memcpy()
	#include <fcntl.h>															// open()
	#include <unistd.h>															// read(), close()
	#include <chrono>															// std::chrono
	#include <random>															// std::random_device

#pragma endregion

#pragma region "SHA-1"

	namespace {

		uint32_t rotate_left(uint32_t value, int bits) {
			return ((value << bits) | (value >> (32 - bits)));
		}

	}

	std::string Crypto::sha1(const std::string& data) {
		uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };

		std::string message = data;
		uint64_t bit_length = static_cast<uint64_t>(data.size()) * 8;
		message += static_cast<char>(0x80);
		while (message.size() % 64 != 56) message += static_cast<char>(0x00);
		for (int i = 7; i >= 0; --i) message += static_cast<char>((bit_length >> (i * 8)) & 0xFF);

		for (size_t chunk = 0; chunk < message.size(); chunk += 64) {
			uint32_t w[80];
			for (int i = 0; i < 16; ++i) {
				const unsigned char *p = reinterpret_cast<const unsigned char *>(message.data() + chunk + i * 4);
				w[i] = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
			}
			for (int i = 16; i < 80; ++i) w[i] = rotate_left(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

			uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
			for (int i = 0; i < 80; ++i) {
				uint32_t f, k;
				if		(i < 20) { f = (b & c) | (~b & d);				k = 0x5A827999; }
				else if	(i < 40) { f = b ^ c ^ d;						k = 0x6ED9EBA1; }
				else if	(i < 60) { f = (b & c) | (b & d) | (c & d);	k = 0x8F1BBCDC; }
				else			 { f = b ^ c ^ d;						k = 0xCA62C1D6; }

				uint32_t temp = rotate_left(a, 5) + f + e + k + w[i];
				e = d; d = c; c = rotate_left(b, 30); b = a; a = temp;
			}

			h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
		}

		std::string digest;
		for (uint32_t value : h)
			for (int i = 3; i >= 0; --i) digest += static_cast<char>((value >> (i * 8)) & 0xFF);

		return (digest);
	}

	std::string Crypto::sha1_hex(const std::string& data) {
		return (to_hex(sha1(data)));
	}

#pragma endregion

#pragma region "Hex"

	std::string Crypto::to_hex(const std::string& data) {
		static const char digits[] = "0123456789abcdef";
		std::string result;

		for (unsigned char c : data) {
			result += digits[c >> 4];
			result += digits[c & 0xF];
		}

		return (result);
	}

#pragma endregion

#pragma region "Base64"

	namespace {

		const char BASE64_CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

		int base64_value(char c) {
			if (c >= 'A' && c <= 'Z') return (c - 'A');
			if (c >= 'a' && c <= 'z') return (c - 'a' + 26);
			if (c >= '0' && c <= '9') return (c - '0' + 52);
			if (c == '+') return (62);
			if (c == '/') return (63);
			return (-1);
		}

	}

	std::string Crypto::base64_encode(const std::string& data) {
		std::string result;
		size_t i = 0;

		for (; i + 2 < data.size(); i += 3) {
			uint32_t n = (static_cast<unsigned char>(data[i]) << 16) | (static_cast<unsigned char>(data[i + 1]) << 8) | static_cast<unsigned char>(data[i + 2]);
			result += BASE64_CHARS[(n >> 18) & 63];
			result += BASE64_CHARS[(n >> 12) & 63];
			result += BASE64_CHARS[(n >> 6) & 63];
			result += BASE64_CHARS[n & 63];
		}

		if (i + 1 == data.size()) {
			uint32_t n = static_cast<unsigned char>(data[i]) << 16;
			result += BASE64_CHARS[(n >> 18) & 63];
			result += BASE64_CHARS[(n >> 12) & 63];
			result += "==";
		} else if (i + 2 == data.size()) {
			uint32_t n = (static_cast<unsigned char>(data[i]) << 16) | (static_cast<unsigned char>(data[i + 1]) << 8);
			result += BASE64_CHARS[(n >> 18) & 63];
			result += BASE64_CHARS[(n >> 12) & 63];
			result += BASE64_CHARS[(n >> 6) & 63];
			result += '=';
		}

		return (result);
	}

	bool Crypto::base64_decode(const std::string& data, std::string& out) {
		out.clear();
		uint32_t	buffer = 0;
		int			bits = 0;
		size_t		padding = 0;

		for (char c : data) {
			if (c == '=') { padding++; continue; }
			if (padding) return (false);

			int value = base64_value(c);
			if (value < 0) return (false);

			buffer = (buffer << 6) | static_cast<uint32_t>(value);
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				out += static_cast<char>((buffer >> bits) & 0xFF);
			}
		}

		return (padding <= 2);
	}

#pragma endregion

#pragma region "Random"

	std::string Crypto::random_bytes(size_t count) {
		std::string result(count, '\0');
		size_t filled = 0;

		int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (fd != -1) {
			while (filled < count) {
				ssize_t n = read(fd, &result[filled], count - filled);
				if (n <= 0) break;
				filled += static_cast<size_t>(n);
			}
			close(fd);
		}

		if (filled < count) {
			std::random_device device;
			for (; filled < count; ++filled) result[filled] = static_cast<char>(device() & 0xFF);
		}

		return (result);
	}

#pragma endregion

#pragma region "Safe Equal"

	bool Crypto::safe_equal(const std::string& a, const std::string& b) {
		unsigned char diff = static_cast<unsigned char>(a.size() != b.size());
		size_t length = (a.size() > b.size()) ? a.size() : b.size();

		for (size_t i = 0; i < length; ++i) {
			unsigned char x = (i < a.size()) ? static_cast<unsigned char>(a[i]) : 0;
			unsigned char y = (i < b.size()) ? static_cast<unsigned char>(b[i]) : 0;
			diff |= static_cast<unsigned char>(x ^ y);
		}

		return (diff == 0);
	}

#pragma endregion
