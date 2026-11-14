#pragma region "Includes"

	#include "WebSocket.hpp"
	#include "Crypto.hpp"

#pragma endregion

#pragma region "Accept Key"

	std::string WebSocket::accept_key(const std::string& client_key) {
		return (Crypto::base64_encode(Crypto::sha1(client_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")));
	}

#pragma endregion

#pragma region "Encode"

	std::string WebSocket::encode(uint8_t opcode, const std::string& payload, bool mask) {
		std::string frame;
		uint64_t length = payload.size();

		frame += static_cast<char>(0x80 | (opcode & 0x0F));

		uint8_t mask_bit = (mask) ? 0x80 : 0x00;
		if (length < 126) {
			frame += static_cast<char>(mask_bit | length);
		} else if (length <= 0xFFFF) {
			frame += static_cast<char>(mask_bit | 126);
			frame += static_cast<char>((length >> 8) & 0xFF);
			frame += static_cast<char>(length & 0xFF);
		} else {
			frame += static_cast<char>(mask_bit | 127);
			for (int i = 7; i >= 0; --i) frame += static_cast<char>((length >> (i * 8)) & 0xFF);
		}

		if (!mask) return (frame + payload);

		std::string key = Crypto::random_bytes(4);
		frame += key;
		for (size_t i = 0; i < payload.size(); ++i) frame += static_cast<char>(payload[i] ^ key[i % 4]);

		return (frame);
	}

#pragma endregion

#pragma region "Decode"

	int WebSocket::decode(std::string& buffer, Frame& frame, bool require_mask) {
		if (buffer.size() < 2) return (INCOMPLETE);

		const unsigned char *data = reinterpret_cast<const unsigned char *>(buffer.data());
		bool		fin = data[0] & 0x80;
		uint8_t		opcode = data[0] & 0x0F;
		bool		masked = data[1] & 0x80;
		uint64_t	length = data[1] & 0x7F;
		size_t		pos = 2;

		if (data[0] & 0x70)				return (FAILED);						// Reserved bits (no extensions)
		if (require_mask && !masked)	return (FAILED);

		if (length == 126) {
			if (buffer.size() < 4) return (INCOMPLETE);
			length = (static_cast<uint64_t>(data[2]) << 8) | data[3];
			pos = 4;
		} else if (length == 127) {
			if (buffer.size() < 10) return (INCOMPLETE);
			length = 0;
			for (int i = 0; i < 8; ++i) length = (length << 8) | data[2 + i];
			pos = 10;
		}

		if (length > MAX_PAYLOAD) return (FAILED);
		if (opcode >= 0x8 && (length > 125 || !fin)) return (FAILED);			// Control frames are short and not fragmented

		std::string key;
		if (masked) {
			if (buffer.size() < pos + 4) return (INCOMPLETE);
			key = buffer.substr(pos, 4);
			pos += 4;
		}

		if (buffer.size() < pos + length) return (INCOMPLETE);

		frame.fin = fin;
		frame.opcode = opcode;
		frame.payload = buffer.substr(pos, length);
		if (masked) for (size_t i = 0; i < frame.payload.size(); ++i) frame.payload[i] = static_cast<char>(frame.payload[i] ^ key[i % 4]);

		buffer.erase(0, pos + length);
		return (COMPLETE);
	}

#pragma endregion
