#include "RedisCommandHandler.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace tinyredis {

namespace {

RespValue wrongArity(const std::string& command) {
    return RespValue::error("ERR wrong number of arguments for '" + command + "' command");
}

RespValue wrongType() {
    return RespValue::error("WRONGTYPE Operation against a key holding the wrong kind of value");
}

bool parseLongLong(const std::string& text, long long& value) {
    const char* first = text.data();
    const char* last = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(first, last, value);
    return ec == std::errc() && ptr == last;
}

RespValue bulkArray(const std::vector<std::string>& values) {
    std::vector<RespValue> result;
    result.reserve(values.size());
    for (const auto& value : values) {
        result.push_back(RespValue::bulk(value));
    }
    return RespValue::arrayValue(std::move(result));
}

} // namespace

RedisCommandHandler::RedisCommandHandler(RedisDatabase& database) : db_(database) {}

RespValue RedisCommandHandler::execute(const RespValue& request) {
    std::vector<std::string> parts;
    try {
        parts = commandParts(request);
    } catch (const std::exception& ex) {
        return RespValue::error(std::string("ERR ") + ex.what());
    }

    if (parts.empty()) {
        return RespValue::error("ERR empty command");
    }

    const std::string command = toUpper(parts[0]);

    if (command == "PING") {
        if (parts.size() == 1) {
            return RespValue::simple("PONG");
        }
        if (parts.size() == 2) {
            return RespValue::bulk(parts[1]);
        }
        return wrongArity("ping");
    }

    if (command == "ECHO") {
        if (parts.size() != 2) {
            return wrongArity("echo");
        }
        return RespValue::bulk(parts[1]);
    }

    if (command == "SET") {
        if (parts.size() != 3) {
            return wrongArity("set");
        }
        db_.setString(parts[1], parts[2]);
        return RespValue::simple("OK");
    }

    if (command == "GET") {
        if (parts.size() != 2) {
            return wrongArity("get");
        }
        auto value = db_.getString(parts[1]);
        return value ? RespValue::bulk(*value) : RespValue::null();
    }

    if (command == "DEL" || command == "UNLINK") {
        if (parts.size() < 2) {
            return wrongArity("del");
        }
        return RespValue::integerValue(db_.delMany(std::vector<std::string>(parts.begin() + 1, parts.end())));
    }

    if (command == "FLUSHALL") {
        if (parts.size() != 1) {
            return wrongArity("flushall");
        }
        db_.flushAll();
        return RespValue::simple("OK");
    }

    if (command == "KEYS") {
        if (parts.size() != 2 || parts[1] != "*") {
            return RespValue::error("ERR only KEYS * is supported");
        }
        return bulkArray(db_.keys());
    }

    if (command == "TYPE") {
        if (parts.size() != 2) {
            return wrongArity("type");
        }
        return RespValue::simple(db_.type(parts[1]));
    }

    if (command == "EXPIRE") {
        if (parts.size() != 3) {
            return wrongArity("expire");
        }
        long long seconds = 0;
        if (!parseLongLong(parts[2], seconds) || seconds < 0) {
            return RespValue::error("ERR invalid expire time");
        }
        return RespValue::integerValue(db_.expire(parts[1], seconds) ? 1 : 0);
    }

    if (command == "TTL") {
        if (parts.size() != 2) {
            return wrongArity("ttl");
        }
        return RespValue::integerValue(db_.ttl(parts[1]));
    }

    if (command == "RENAME") {
        if (parts.size() != 3) {
            return wrongArity("rename");
        }
        if (!db_.renameKey(parts[1], parts[2])) {
            return RespValue::error("ERR no such key");
        }
        return RespValue::simple("OK");
    }

    if (command == "LPUSH" || command == "RPUSH") {
        if (parts.size() < 3) {
            return wrongArity(command == "LPUSH" ? "lpush" : "rpush");
        }
        std::vector<std::string> values(parts.begin() + 2, parts.end());
        long long result = db_.push(parts[1], values, command == "LPUSH");
        return result < 0 ? wrongType() : RespValue::integerValue(result);
    }

    if (command == "LPOP" || command == "RPOP") {
        if (parts.size() != 2) {
            return wrongArity(command == "LPOP" ? "lpop" : "rpop");
        }
        auto value = db_.pop(parts[1], command == "LPOP");
        return value ? RespValue::bulk(*value) : RespValue::null();
    }

    if (command == "LLEN") {
        if (parts.size() != 2) {
            return wrongArity("llen");
        }
        long long len = db_.listLength(parts[1]);
        return len < 0 ? wrongType() : RespValue::integerValue(len);
    }

    if (command == "LINDEX") {
        if (parts.size() != 3) {
            return wrongArity("lindex");
        }
        long long index = 0;
        if (!parseLongLong(parts[2], index)) {
            return RespValue::error("ERR value is not an integer or out of range");
        }
        auto value = db_.listIndex(parts[1], index);
        return value ? RespValue::bulk(*value) : RespValue::null();
    }

    if (command == "LSET") {
        if (parts.size() != 4) {
            return wrongArity("lset");
        }
        long long index = 0;
        if (!parseLongLong(parts[2], index)) {
            return RespValue::error("ERR value is not an integer or out of range");
        }
        if (!db_.listSet(parts[1], index, parts[3])) {
            return RespValue::error("ERR no such key or index out of range");
        }
        return RespValue::simple("OK");
    }

    if (command == "LREM") {
        if (parts.size() != 4) {
            return wrongArity("lrem");
        }
        long long count = 0;
        if (!parseLongLong(parts[2], count)) {
            return RespValue::error("ERR value is not an integer or out of range");
        }
        long long removed = db_.listRemove(parts[1], count, parts[3]);
        return removed < 0 ? wrongType() : RespValue::integerValue(removed);
    }

    if (command == "LRANGE" || command == "LGET") {
        if ((command == "LRANGE" && parts.size() != 4) || (command == "LGET" && parts.size() != 2)) {
            return wrongArity(command == "LRANGE" ? "lrange" : "lget");
        }
        auto list = db_.listValues(parts[1]);
        if (!list) {
            return wrongType();
        }
        long long start = 0;
        long long stop = static_cast<long long>(list->size()) - 1;
        if (command == "LRANGE") {
            if (!parseLongLong(parts[2], start) || !parseLongLong(parts[3], stop)) {
                return RespValue::error("ERR value is not an integer or out of range");
            }
        }
        const long long size = static_cast<long long>(list->size());
        if (start < 0) {
            start = size + start;
        }
        if (stop < 0) {
            stop = size + stop;
        }
        start = std::max<long long>(0, start);
        stop = std::min<long long>(size - 1, stop);
        std::vector<std::string> values;
        if (size > 0 && start <= stop) {
            for (long long i = start; i <= stop; ++i) {
                values.push_back((*list)[static_cast<std::size_t>(i)]);
            }
        }
        return bulkArray(values);
    }

    if (command == "HSET" || command == "HMSET") {
        if (parts.size() < 4 || (parts.size() - 2) % 2 != 0) {
            return wrongArity(command == "HSET" ? "hset" : "hmset");
        }
        std::vector<std::pair<std::string, std::string>> fields;
        for (std::size_t i = 2; i < parts.size(); i += 2) {
            fields.emplace_back(parts[i], parts[i + 1]);
        }
        long long created = db_.hashSet(parts[1], fields);
        if (created < 0) {
            return wrongType();
        }
        return command == "HMSET" ? RespValue::simple("OK") : RespValue::integerValue(created);
    }

    if (command == "HGET") {
        if (parts.size() != 3) {
            return wrongArity("hget");
        }
        auto value = db_.hashGet(parts[1], parts[2]);
        return value ? RespValue::bulk(*value) : RespValue::null();
    }

    if (command == "HEXISTS") {
        if (parts.size() != 3) {
            return wrongArity("hexists");
        }
        return RespValue::integerValue(db_.hashExists(parts[1], parts[2]) ? 1 : 0);
    }

    if (command == "HDEL") {
        if (parts.size() < 3) {
            return wrongArity("hdel");
        }
        long long removed = db_.hashDel(parts[1], std::vector<std::string>(parts.begin() + 2, parts.end()));
        return removed < 0 ? wrongType() : RespValue::integerValue(removed);
    }

    if (command == "HLEN") {
        if (parts.size() != 2) {
            return wrongArity("hlen");
        }
        long long len = db_.hashLength(parts[1]);
        return len < 0 ? wrongType() : RespValue::integerValue(len);
    }

    if (command == "HKEYS" || command == "HVALS" || command == "HGETALL") {
        if (parts.size() != 2) {
            return wrongArity(command == "HKEYS" ? "hkeys" : command == "HVALS" ? "hvals" : "hgetall");
        }
        auto hash = db_.hashValues(parts[1]);
        if (!hash) {
            return wrongType();
        }
        std::vector<std::string> values;
        for (const auto& [field, value] : *hash) {
            if (command == "HKEYS" || command == "HGETALL") {
                values.push_back(field);
            }
            if (command == "HVALS" || command == "HGETALL") {
                values.push_back(value);
            }
        }
        return bulkArray(values);
    }

    if (command == "SAVE") {
        if (parts.size() != 1) {
            return wrongArity("save");
        }
        return RespValue::error("ERR SAVE is handled by the server process");
    }

    if (command == "QUIT") {
        return RespValue::simple("OK");
    }

    return RespValue::error("ERR unknown command '" + parts[0] + "'");
}

} // namespace tinyredis
