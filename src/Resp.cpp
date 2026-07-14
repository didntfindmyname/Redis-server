#include "Resp.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>

namespace tinyredis {

RespValue RespValue::simple(std::string value) {
    RespValue result;
    result.type = Type::SimpleString;
    result.text = std::move(value);
    return result;
}

RespValue RespValue::error(std::string value) {
    RespValue result;
    result.type = Type::Error;
    result.text = std::move(value);
    return result;
}

RespValue RespValue::integerValue(long long value) {
    RespValue result;
    result.type = Type::Integer;
    result.integer = value;
    return result;
}

RespValue RespValue::bulk(std::string value) {
    RespValue result;
    result.type = Type::BulkString;
    result.text = std::move(value);
    return result;
}

RespValue RespValue::null() {
    return {};
}

RespValue RespValue::arrayValue(std::vector<RespValue> values) {
    RespValue result;
    result.type = Type::Array;
    result.array = std::move(values);
    return result;
}

void RespParser::append(const char* data, std::size_t size) {
    buffer_.append(data, size);
}

std::optional<RespValue> RespParser::next() {
    if (buffer_.empty()) {
        return std::nullopt;
    }

    std::size_t pos = 0;
    auto parsed = parseAt(pos);
    if (!parsed) {
        return std::nullopt;
    }

    buffer_.erase(0, pos);
    return parsed;
}

std::optional<std::string> RespParser::readLine(std::size_t& pos) const {
    auto end = buffer_.find("\r\n", pos);
    if (end == std::string::npos) {
        return std::nullopt;
    }

    std::string line = buffer_.substr(pos, end - pos);
    pos = end + 2;
    return line;
}

static long long parseIntegerStrict(const std::string& text) {
    long long value = 0;
    const char* first = text.data();
    const char* last = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(first, last, value);
    if (ec != std::errc() || ptr != last) {
        throw std::runtime_error("invalid integer in RESP frame");
    }
    return value;
}

std::optional<RespValue> RespParser::parseAt(std::size_t& pos) const {
    if (pos >= buffer_.size()) {
        return std::nullopt;
    }

    char prefix = buffer_[pos++];
    if (prefix == '*') {
        auto line = readLine(pos);
        if (!line) {
            return std::nullopt;
        }
        long long count = parseIntegerStrict(*line);
        if (count < 0) {
            return RespValue::null();
        }
        std::vector<RespValue> values;
        values.reserve(static_cast<std::size_t>(count));
        for (long long i = 0; i < count; ++i) {
            auto item = parseAt(pos);
            if (!item) {
                return std::nullopt;
            }
            values.push_back(std::move(*item));
        }
        return RespValue::arrayValue(std::move(values));
    }

    if (prefix == '$') {
        auto line = readLine(pos);
        if (!line) {
            return std::nullopt;
        }
        long long length = parseIntegerStrict(*line);
        if (length < 0) {
            return RespValue::null();
        }
        auto needed = static_cast<std::size_t>(length) + 2;
        if (buffer_.size() - pos < needed) {
            return std::nullopt;
        }
        if (buffer_[pos + static_cast<std::size_t>(length)] != '\r' ||
            buffer_[pos + static_cast<std::size_t>(length) + 1] != '\n') {
            throw std::runtime_error("bulk string missing CRLF terminator");
        }
        std::string value = buffer_.substr(pos, static_cast<std::size_t>(length));
        pos += needed;
        return RespValue::bulk(std::move(value));
    }

    if (prefix == '+' || prefix == '-' || prefix == ':') {
        auto line = readLine(pos);
        if (!line) {
            return std::nullopt;
        }
        if (prefix == '+') {
            return RespValue::simple(*line);
        }
        if (prefix == '-') {
            return RespValue::error(*line);
        }
        return RespValue::integerValue(parseIntegerStrict(*line));
    }

    // redis-cli can send inline commands when not using raw RESP arrays.
    --pos;
    auto line = readLine(pos);
    if (!line) {
        return std::nullopt;
    }
    std::istringstream stream(*line);
    std::vector<RespValue> parts;
    std::string word;
    while (stream >> word) {
        parts.push_back(RespValue::bulk(word));
    }
    return RespValue::arrayValue(std::move(parts));
}

std::string serializeResp(const RespValue& value) {
    switch (value.type) {
    case RespValue::Type::SimpleString:
        return "+" + value.text + "\r\n";
    case RespValue::Type::Error:
        return "-" + value.text + "\r\n";
    case RespValue::Type::Integer:
        return ":" + std::to_string(value.integer) + "\r\n";
    case RespValue::Type::BulkString:
        return "$" + std::to_string(value.text.size()) + "\r\n" + value.text + "\r\n";
    case RespValue::Type::Array: {
        std::string out = "*" + std::to_string(value.array.size()) + "\r\n";
        for (const auto& item : value.array) {
            out += serializeResp(item);
        }
        return out;
    }
    case RespValue::Type::Null:
        return "$-1\r\n";
    }
    return "-ERR unknown response type\r\n";
}

std::vector<std::string> commandParts(const RespValue& value) {
    if (value.type != RespValue::Type::Array) {
        throw std::runtime_error("expected RESP array command");
    }

    std::vector<std::string> parts;
    parts.reserve(value.array.size());
    for (const auto& item : value.array) {
        if (item.type == RespValue::Type::BulkString || item.type == RespValue::Type::SimpleString) {
            parts.push_back(item.text);
        } else {
            throw std::runtime_error("command arguments must be strings");
        }
    }
    return parts;
}

std::string toUpper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

} // namespace tinyredis
