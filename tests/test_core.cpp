#include "RedisCommandHandler.h"
#include "Resp.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace tinyredis;

namespace {

RespValue command(std::initializer_list<std::string> parts) {
    std::vector<RespValue> values;
    for (const auto& part : parts) {
        values.push_back(RespValue::bulk(part));
    }
    return RespValue::arrayValue(std::move(values));
}

void testRespParser() {
    RespParser parser;
    const std::string frame = "*2\r\n$4\r\nECHO\r\n$5\r\nhello\r\n";
    parser.append(frame.data(), frame.size());
    auto parsed = parser.next();
    assert(parsed.has_value());
    auto parts = commandParts(*parsed);
    assert(parts.size() == 2);
    assert(parts[0] == "ECHO");
    assert(parts[1] == "hello");
    assert(!parser.next().has_value());
}

void testStringsAndExpiry() {
    RedisDatabase db;
    RedisCommandHandler handler(db);

    assert(handler.execute(command({"SET", "name", "ada"})).text == "OK");
    auto got = handler.execute(command({"GET", "name"}));
    assert(got.type == RespValue::Type::BulkString);
    assert(got.text == "ada");

    auto expire = handler.execute(command({"EXPIRE", "name", "1"}));
    assert(expire.integer == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    assert(handler.execute(command({"GET", "name"})).type == RespValue::Type::Null);
}

void testListsAndHashes() {
    RedisDatabase db;
    RedisCommandHandler handler(db);

    assert(handler.execute(command({"RPUSH", "nums", "one", "two"})).integer == 2);
    assert(handler.execute(command({"LPUSH", "nums", "zero"})).integer == 3);
    auto range = handler.execute(command({"LRANGE", "nums", "0", "-1"}));
    assert(range.type == RespValue::Type::Array);
    assert(range.array.size() == 3);
    assert(range.array[0].text == "zero");
    assert(handler.execute(command({"LPOP", "nums"})).text == "zero");

    assert(handler.execute(command({"HSET", "user:1", "name", "Ada", "lang", "C++"})).integer == 2);
    assert(handler.execute(command({"HGET", "user:1", "lang"})).text == "C++");
    assert(handler.execute(command({"HEXISTS", "user:1", "name"})).integer == 1);
    assert(handler.execute(command({"HLEN", "user:1"})).integer == 2);
}

void testPersistence() {
    const char* path = "tinyredis_test_dump.rdb";
    {
        RedisDatabase db;
        db.setString("k", "v");
        db.push("list", {"a", "b"}, false);
        assert(db.save(path));
    }
    {
        RedisDatabase db;
        assert(db.load(path));
        assert(db.getString("k").value() == "v");
        auto list = db.listValues("list");
        assert(list.has_value());
        assert(list->size() == 2);
        assert((*list)[1] == "b");
    }
    std::remove(path);
}

} // namespace

int main() {
    testRespParser();
    testStringsAndExpiry();
    testListsAndHashes();
    testPersistence();
    return 0;
}
