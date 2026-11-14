#pragma once

#pragma region "Includes"

	#include <string>															// std::string

#pragma endregion

#pragma region "Crypto"

	namespace Crypto {

		std::string	sha1(const std::string& data);								// 20 raw bytes
		std::string	sha1_hex(const std::string& data);							// 40 hex characters
		std::string	to_hex(const std::string& data);
		std::string	base64_encode(const std::string& data);
		bool		base64_decode(const std::string& data, std::string& out);
		std::string	random_bytes(size_t count);									// From /dev/urandom
		bool		safe_equal(const std::string& a, const std::string& b);		// Constant time comparison

	}

#pragma endregion
