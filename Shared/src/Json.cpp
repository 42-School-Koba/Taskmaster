#pragma region "Includes"

	#include "Json.hpp"

	#include <cmath>															// std::isfinite()
	#include <cstdio>															// snprintf()
	#include <cstdlib>															// strtod()
	#include <cctype>															// isdigit()

#pragma endregion

#pragma region "Constructors"

	Json::Json()							: _type(Type::NUL), _bool(false), _integer(false), _int(0), _double(0) {}
	Json::Json(std::nullptr_t)				: Json() {}
	Json::Json(bool value)					: Json() { _type = Type::BOOL; _bool = value; }
	Json::Json(int value)					: Json() { _type = Type::NUMBER; _integer = true; _int = value; _double = value; }
	Json::Json(unsigned int value)			: Json() { _type = Type::NUMBER; _integer = true; _int = value; _double = value; }
	Json::Json(long value)					: Json() { _type = Type::NUMBER; _integer = true; _int = value; _double = static_cast<double>(value); }
	Json::Json(unsigned long value)			: Json() { _type = Type::NUMBER; _integer = true; _int = static_cast<int64_t>(value); _double = static_cast<double>(value); }
	Json::Json(long long value)				: Json() { _type = Type::NUMBER; _integer = true; _int = value; _double = static_cast<double>(value); }
	Json::Json(unsigned long long value)	: Json() { _type = Type::NUMBER; _integer = true; _int = static_cast<int64_t>(value); _double = static_cast<double>(value); }
	Json::Json(double value)				: Json() { _type = Type::NUMBER; _double = value; _int = static_cast<int64_t>(value); }
	Json::Json(const char *value)			: Json() { _type = Type::STRING; _string = (value) ? value : ""; }
	Json::Json(const std::string& value)	: Json() { _type = Type::STRING; _string = value; }

#pragma endregion

#pragma region "Factories"

	Json Json::array()	{ Json json; json._type = Type::ARRAY;	return (json); }
	Json Json::object()	{ Json json; json._type = Type::OBJECT;	return (json); }

#pragma endregion

#pragma region "Type"

	Json::Type	Json::type() const		{ return (_type); }
	bool		Json::is_null() const	{ return (_type == Type::NUL); }
	bool		Json::is_bool() const	{ return (_type == Type::BOOL); }
	bool		Json::is_number() const	{ return (_type == Type::NUMBER); }
	bool		Json::is_string() const	{ return (_type == Type::STRING); }
	bool		Json::is_array() const	{ return (_type == Type::ARRAY); }
	bool		Json::is_object() const	{ return (_type == Type::OBJECT); }

#pragma endregion

#pragma region "Values"

	bool Json::as_bool(bool fallback) const {
		if (_type == Type::BOOL)	return (_bool);
		if (_type == Type::NUMBER)	return (_double != 0);
		return (fallback);
	}

	int64_t Json::as_int(int64_t fallback) const {
		if (_type != Type::NUMBER) return (fallback);
		return ((_integer) ? _int : static_cast<int64_t>(_double));
	}

	double Json::as_double(double fallback) const {
		if (_type != Type::NUMBER) return (fallback);
		return ((_integer) ? static_cast<double>(_int) : _double);
	}

	std::string Json::as_string(const std::string& fallback) const {
		if (_type != Type::STRING) return (fallback);
		return (_string);
	}

	const std::vector<Json>& Json::items() const {
		return (_array);
	}

	const std::vector<std::pair<std::string, Json>>& Json::members() const {
		return (_object);
	}

	bool Json::has(const std::string& key) const {
		if (_type != Type::OBJECT) return (false);
		for (const auto& [name, value] : _object) if (name == key) return (true);
		return (false);
	}

	size_t Json::size() const {
		if (_type == Type::ARRAY)	return (_array.size());
		if (_type == Type::OBJECT)	return (_object.size());
		return (0);
	}

#pragma endregion

#pragma region "Access"

	Json& Json::operator[](const std::string& key) {
		if (_type != Type::OBJECT) { *this = object(); }
		for (auto& [name, value] : _object) if (name == key) return (value);
		_object.emplace_back(key, Json());
		return (_object.back().second);
	}

	const Json& Json::operator[](const std::string& key) const {
		static const Json null_value;
		if (_type != Type::OBJECT) return (null_value);
		for (const auto& [name, value] : _object) if (name == key) return (value);
		return (null_value);
	}

	const Json& Json::at(size_t index) const {
		static const Json null_value;
		if (_type != Type::ARRAY || index >= _array.size()) return (null_value);
		return (_array[index]);
	}

#pragma endregion

#pragma region "Modify"

	Json& Json::push(const Json& value) {
		if (_type != Type::ARRAY) *this = array();
		_array.push_back(value);
		return (*this);
	}

	Json& Json::set(const std::string& key, const Json& value) {
		(*this)[key] = value;
		return (*this);
	}

#pragma endregion

#pragma region "Serialize"

	#pragma region "Escape"

		void Json::escape_to(std::string& out, const std::string& value) {
			static const char hex[] = "0123456789abcdef";

			out += '"';
			for (unsigned char c : value) {
				switch (c) {
					case '"':	out += "\\\"";	break;
					case '\\':	out += "\\\\";	break;
					case '\b':	out += "\\b";	break;
					case '\f':	out += "\\f";	break;
					case '\n':	out += "\\n";	break;
					case '\r':	out += "\\r";	break;
					case '\t':	out += "\\t";	break;
					default:
						if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 0xF]; }
						else out += static_cast<char>(c);
				}
			}
			out += '"';
		}

	#pragma endregion

	#pragma region "Dump"

		void Json::dump_to(std::string& out) const {
			switch (_type) {
				case Type::NUL:		out += "null"; break;
				case Type::BOOL:	out += (_bool) ? "true" : "false"; break;
				case Type::NUMBER: {
					if (_integer) { out += std::to_string(_int); break; }
					if (!std::isfinite(_double)) { out += "null"; break; }
					char buffer[32];
					snprintf(buffer, sizeof(buffer), "%.17g", _double);
					out += buffer;
					break;
				}
				case Type::STRING:	escape_to(out, _string); break;
				case Type::ARRAY: {
					out += '[';
					for (size_t i = 0; i < _array.size(); ++i) {
						if (i) out += ',';
						_array[i].dump_to(out);
					}
					out += ']';
					break;
				}
				case Type::OBJECT: {
					out += '{';
					for (size_t i = 0; i < _object.size(); ++i) {
						if (i) out += ',';
						escape_to(out, _object[i].first);
						out += ':';
						_object[i].second.dump_to(out);
					}
					out += '}';
					break;
				}
			}
		}

		std::string Json::dump() const {
			std::string out;
			dump_to(out);
			return (out);
		}

	#pragma endregion

#pragma endregion

#pragma region "Parse"

	namespace {

		class JsonParser {

			public:

				JsonParser(const std::string& text) : _text(text), _pos(0), _ok(true) {}

				Json parse() {
					Json value = parse_value(0);
					skip_spaces();
					if (_pos != _text.size()) _ok = false;
					return ((_ok) ? value : Json());
				}

				bool ok() const { return (_ok); }

			private:

				static constexpr int MAX_DEPTH = 64;

				const std::string&	_text;
				size_t				_pos;
				bool				_ok;

				void skip_spaces() {
					while (_pos < _text.size() && (_text[_pos] == ' ' || _text[_pos] == '\t' || _text[_pos] == '\n' || _text[_pos] == '\r')) _pos++;
				}

				bool consume(const char *word) {
					size_t len = std::char_traits<char>::length(word);
					if (_text.compare(_pos, len, word) != 0) return (false);
					_pos += len;
					return (true);
				}

				Json fail() { _ok = false; return (Json()); }

				Json parse_value(int depth) {
					if (depth > MAX_DEPTH) return (fail());

					skip_spaces();
					if (_pos >= _text.size()) return (fail());

					char c = _text[_pos];
					if (c == '{')					return (parse_object(depth));
					if (c == '[')					return (parse_array(depth));
					if (c == '"')					{ std::string s; if (!parse_string(s)) return (fail()); return (Json(s)); }
					if (consume("true"))			return (Json(true));
					if (consume("false"))			return (Json(false));
					if (consume("null"))			return (Json());
					if (c == '-' || (c >= '0' && c <= '9')) return (parse_number());

					return (fail());
				}

				Json parse_number() {
					size_t start = _pos;
					bool is_integer = true;

					if (_text[_pos] == '-') _pos++;
					if (_pos >= _text.size() || !isdigit(static_cast<unsigned char>(_text[_pos]))) return (fail());
					while (_pos < _text.size() && isdigit(static_cast<unsigned char>(_text[_pos]))) _pos++;
					if (_pos < _text.size() && _text[_pos] == '.') {
						is_integer = false; _pos++;
						if (_pos >= _text.size() || !isdigit(static_cast<unsigned char>(_text[_pos]))) return (fail());
						while (_pos < _text.size() && isdigit(static_cast<unsigned char>(_text[_pos]))) _pos++;
					}
					if (_pos < _text.size() && (_text[_pos] == 'e' || _text[_pos] == 'E')) {
						is_integer = false; _pos++;
						if (_pos < _text.size() && (_text[_pos] == '+' || _text[_pos] == '-')) _pos++;
						if (_pos >= _text.size() || !isdigit(static_cast<unsigned char>(_text[_pos]))) return (fail());
						while (_pos < _text.size() && isdigit(static_cast<unsigned char>(_text[_pos]))) _pos++;
					}

					std::string number = _text.substr(start, _pos - start);
					if (is_integer && number.size() < 19) return (Json(std::stoll(number)));
					return (Json(std::strtod(number.c_str(), nullptr)));
				}

				static void append_utf8(std::string& out, uint32_t cp) {
					if (cp < 0x80)			out += static_cast<char>(cp);
					else if (cp < 0x800)	{ out += static_cast<char>(0xC0 | (cp >> 6));  out += static_cast<char>(0x80 | (cp & 0x3F)); }
					else if (cp < 0x10000)	{ out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
					else					{ out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
				}

				bool parse_hex4(uint32_t& value) {
					if (_pos + 4 > _text.size()) return (false);
					value = 0;
					for (int i = 0; i < 4; ++i) {
						char h = _text[_pos++];
						value <<= 4;
						if		(h >= '0' && h <= '9')	value |= static_cast<uint32_t>(h - '0');
						else if	(h >= 'a' && h <= 'f')	value |= static_cast<uint32_t>(h - 'a' + 10);
						else if	(h >= 'A' && h <= 'F')	value |= static_cast<uint32_t>(h - 'A' + 10);
						else							return (false);
					}
					return (true);
				}

				bool parse_string(std::string& out) {
					_pos++;																// opening quote
					while (_pos < _text.size()) {
						unsigned char c = static_cast<unsigned char>(_text[_pos++]);
						if (c == '"') return (true);
						if (c < 0x20) return (false);
						if (c != '\\') { out += static_cast<char>(c); continue; }

						if (_pos >= _text.size()) return (false);
						char e = _text[_pos++];
						switch (e) {
							case '"':	out += '"';		break;
							case '\\':	out += '\\';	break;
							case '/':	out += '/';		break;
							case 'b':	out += '\b';	break;
							case 'f':	out += '\f';	break;
							case 'n':	out += '\n';	break;
							case 'r':	out += '\r';	break;
							case 't':	out += '\t';	break;
							case 'u': {
								uint32_t cp;
								if (!parse_hex4(cp)) return (false);
								if (cp >= 0xD800 && cp <= 0xDBFF) {
									uint32_t low;
									if (!consume("\\u") || !parse_hex4(low) || low < 0xDC00 || low > 0xDFFF) return (false);
									cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
								} else if (cp >= 0xDC00 && cp <= 0xDFFF) return (false);
								append_utf8(out, cp);
								break;
							}
							default: return (false);
						}
					}
					return (false);
				}

				Json parse_array(int depth) {
					Json result = Json::array();
					_pos++;
					skip_spaces();
					if (_pos < _text.size() && _text[_pos] == ']') { _pos++; return (result); }

					while (_ok) {
						result.push(parse_value(depth + 1));
						skip_spaces();
						if (_pos >= _text.size()) return (fail());
						if (_text[_pos] == ',') { _pos++; continue; }
						if (_text[_pos] == ']') { _pos++; return (result); }
						return (fail());
					}
					return (fail());
				}

				Json parse_object(int depth) {
					Json result = Json::object();
					_pos++;
					skip_spaces();
					if (_pos < _text.size() && _text[_pos] == '}') { _pos++; return (result); }

					while (_ok) {
						skip_spaces();
						if (_pos >= _text.size() || _text[_pos] != '"') return (fail());
						std::string key;
						if (!parse_string(key)) return (fail());
						skip_spaces();
						if (_pos >= _text.size() || _text[_pos] != ':') return (fail());
						_pos++;
						result.set(key, parse_value(depth + 1));
						skip_spaces();
						if (_pos >= _text.size()) return (fail());
						if (_text[_pos] == ',') { _pos++; continue; }
						if (_text[_pos] == '}') { _pos++; return (result); }
						return (fail());
					}
					return (fail());
				}

		};

	}

	Json Json::parse(const std::string& text, bool *ok) {
		JsonParser parser(text);
		Json result = parser.parse();
		if (ok) *ok = parser.ok();
		return (result);
	}

#pragma endregion
