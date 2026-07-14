#pragma once

#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace tinyredis {

class RedisDatabase {
public:
    using Hash = std::unordered_map<std::string, std::string>;
    using List = std::vector<std::string>;
    using Value = std::variant<std::string, List, Hash>;

    bool setString(const std::string& key, const std::string& value);
    std::optional<std::string> getString(const std::string& key);

    bool del(const std::string& key);
    int delMany(const std::vector<std::string>& keys);
    void flushAll();
    std::vector<std::string> keys();
    std::string type(const std::string& key);
    bool expire(const std::string& key, long long seconds);
    long long ttl(const std::string& key);
    bool renameKey(const std::string& oldKey, const std::string& newKey);

    long long push(const std::string& key, const std::vector<std::string>& values, bool left);
    std::optional<std::string> pop(const std::string& key, bool left);
    long long listLength(const std::string& key);
    std::optional<std::string> listIndex(const std::string& key, long long index);
    bool listSet(const std::string& key, long long index, const std::string& value);
    long long listRemove(const std::string& key, long long count, const std::string& value);
    std::optional<List> listValues(const std::string& key);

    long long hashSet(const std::string& key, const std::vector<std::pair<std::string, std::string>>& fields);
    std::optional<std::string> hashGet(const std::string& key, const std::string& field);
    bool hashExists(const std::string& key, const std::string& field);
    long long hashDel(const std::string& key, const std::vector<std::string>& fields);
    long long hashLength(const std::string& key);
    std::optional<Hash> hashValues(const std::string& key);

    bool save(const std::string& path);
    bool load(const std::string& path);

private:
    using Clock = std::chrono::system_clock;

    std::mutex mutex_;
    std::unordered_map<std::string, Value> data_;
    std::unordered_map<std::string, Clock::time_point> expirations_;

    void purgeExpiredLocked();
    bool existsLocked(const std::string& key);
    List* listForWriteLocked(const std::string& key);
    Hash* hashForWriteLocked(const std::string& key);
};

} // namespace tinyredis
