#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace tinyredis {

struct RespValue {
    enum class Type { SimpleString, Error, Integer, BulkString, Array, Null };

    Type type = Type::Null;
    std::string text;
    long long integer = 0;
    std::vector<RespValue> array;

    static RespValue simple(std::string value);
    static RespValue error(std::string value);
    static RespValue integerValue(long long value);
    static RespValue bulk(std::string value);
    static RespValue null();
    static RespValue arrayValue(std::vector<RespValue> values);
};

class RespParser {
public:
    void append(const char* data, std::size_t size);
    std::optional<RespValue> next();

private:
    std::string buffer_;

    std::optional<RespValue> parseAt(std::size_t& pos) const;
    std::optional<std::string> readLine(std::size_t& pos) const;
};

std::string serializeResp(const RespValue& value);
std::vector<std::string> commandParts(const RespValue& value);
std::string toUpper(std::string value);

} // namespace tinyredis
