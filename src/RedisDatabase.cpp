#include "RedisDatabase.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace tinyredis {

namespace {

std::string hexEncode(const std::string& input) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (unsigned char c : input) {
        out << std::setw(2) << static_cast<int>(c);
    }
    return out.str();
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::string hexDecode(const std::string& input) {
    if (input.size() % 2 != 0) {
        return {};
    }
    std::string output;
    output.reserve(input.size() / 2);
    for (std::size_t i = 0; i < input.size(); i += 2) {
        int hi = hexValue(input[i]);
        int lo = hexValue(input[i + 1]);
        if (hi < 0 || lo < 0) {
            return {};
        }
        output.push_back(static_cast<char>((hi << 4) | lo));
    }
    return output;
}

std::chrono::system_clock::time_point timeFromEpochMillis(long long millis) {
    return std::chrono::system_clock::time_point(std::chrono::milliseconds(millis));
}

long long epochMillis(std::chrono::system_clock::time_point point) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(point.time_since_epoch()).count();
}

} // namespace

void RedisDatabase::purgeExpiredLocked() {
    const auto now = Clock::now();
    for (auto it = expirations_.begin(); it != expirations_.end();) {
        if (it->second <= now) {
            data_.erase(it->first);
            it = expirations_.erase(it);
        } else {
            ++it;
        }
    }
}

bool RedisDatabase::existsLocked(const std::string& key) {
    purgeExpiredLocked();
    return data_.find(key) != data_.end();
}

RedisDatabase::List* RedisDatabase::listForWriteLocked(const std::string& key) {
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        auto inserted = data_.emplace(key, List{});
        expirations_.erase(key);
        return std::get_if<List>(&inserted.first->second);
    }
    return std::get_if<List>(&it->second);
}

RedisDatabase::Hash* RedisDatabase::hashForWriteLocked(const std::string& key) {
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        auto inserted = data_.emplace(key, Hash{});
        expirations_.erase(key);
        return std::get_if<Hash>(&inserted.first->second);
    }
    return std::get_if<Hash>(&it->second);
}

bool RedisDatabase::setString(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    data_[key] = value;
    expirations_.erase(key);
    return true;
}

std::optional<std::string> RedisDatabase::getString(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }
    if (auto value = std::get_if<std::string>(&it->second)) {
        return *value;
    }
    return std::nullopt;
}

bool RedisDatabase::del(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    const bool removed = data_.erase(key) > 0;
    expirations_.erase(key);
    return removed;
}

int RedisDatabase::delMany(const std::vector<std::string>& keys) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    int removed = 0;
    for (const auto& key : keys) {
        removed += data_.erase(key) > 0 ? 1 : 0;
        expirations_.erase(key);
    }
    return removed;
}

void RedisDatabase::flushAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    data_.clear();
    expirations_.clear();
}

std::vector<std::string> RedisDatabase::keys() {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    std::vector<std::string> result;
    result.reserve(data_.size());
    for (const auto& [key, _] : data_) {
        result.push_back(key);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::string RedisDatabase::type(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return "none";
    }
    if (std::holds_alternative<std::string>(it->second)) {
        return "string";
    }
    if (std::holds_alternative<List>(it->second)) {
        return "list";
    }
    return "hash";
}

bool RedisDatabase::expire(const std::string& key, long long seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!existsLocked(key)) {
        return false;
    }
    expirations_[key] = Clock::now() + std::chrono::seconds(seconds);
    return true;
}

long long RedisDatabase::ttl(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!existsLocked(key)) {
        return -2;
    }
    auto it = expirations_.find(key);
    if (it == expirations_.end()) {
        return -1;
    }
    auto remaining = std::chrono::duration_cast<std::chrono::seconds>(it->second - Clock::now()).count();
    return remaining < 0 ? -2 : remaining;
}

bool RedisDatabase::renameKey(const std::string& oldKey, const std::string& newKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!existsLocked(oldKey)) {
        return false;
    }
    data_[newKey] = std::move(data_[oldKey]);
    data_.erase(oldKey);
    auto exp = expirations_.find(oldKey);
    if (exp != expirations_.end()) {
        expirations_[newKey] = exp->second;
        expirations_.erase(exp);
    } else {
        expirations_.erase(newKey);
    }
    return true;
}

long long RedisDatabase::push(const std::string& key, const std::vector<std::string>& values, bool left) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* list = listForWriteLocked(key);
    if (!list) {
        return -1;
    }
    if (left) {
        list->insert(list->begin(), values.rbegin(), values.rend());
    } else {
        list->insert(list->end(), values.begin(), values.end());
    }
    return static_cast<long long>(list->size());
}

std::optional<std::string> RedisDatabase::pop(const std::string& key, bool left) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }
    auto* list = std::get_if<List>(&it->second);
    if (!list || list->empty()) {
        return std::nullopt;
    }
    std::string value;
    if (left) {
        value = list->front();
        list->erase(list->begin());
    } else {
        value = list->back();
        list->pop_back();
    }
    return value;
}

long long RedisDatabase::listLength(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return 0;
    }
    auto* list = std::get_if<List>(&it->second);
    return list ? static_cast<long long>(list->size()) : -1;
}

std::optional<std::string> RedisDatabase::listIndex(const std::string& key, long long index) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }
    auto* list = std::get_if<List>(&it->second);
    if (!list) {
        return std::nullopt;
    }
    if (index < 0) {
        index = static_cast<long long>(list->size()) + index;
    }
    if (index < 0 || static_cast<std::size_t>(index) >= list->size()) {
        return std::nullopt;
    }
    return (*list)[static_cast<std::size_t>(index)];
}

bool RedisDatabase::listSet(const std::string& key, long long index, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return false;
    }
    auto* list = std::get_if<List>(&it->second);
    if (!list) {
        return false;
    }
    if (index < 0) {
        index = static_cast<long long>(list->size()) + index;
    }
    if (index < 0 || static_cast<std::size_t>(index) >= list->size()) {
        return false;
    }
    (*list)[static_cast<std::size_t>(index)] = value;
    return true;
}

long long RedisDatabase::listRemove(const std::string& key, long long count, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return 0;
    }
    auto* list = std::get_if<List>(&it->second);
    if (!list) {
        return -1;
    }

    long long removed = 0;
    if (count >= 0) {
        for (auto iter = list->begin(); iter != list->end();) {
            if (*iter == value && (count == 0 || removed < count)) {
                iter = list->erase(iter);
                ++removed;
            } else {
                ++iter;
            }
            if (count > 0 && removed >= count) {
                break;
            }
        }
    } else {
        for (auto iter = list->end(); iter != list->begin();) {
            --iter;
            if (*iter == value && removed < -count) {
                iter = list->erase(iter);
                ++removed;
            }
            if (removed >= -count) {
                break;
            }
        }
    }
    return removed;
}

std::optional<RedisDatabase::List> RedisDatabase::listValues(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return List{};
    }
    auto* list = std::get_if<List>(&it->second);
    if (!list) {
        return std::nullopt;
    }
    return *list;
}

long long RedisDatabase::hashSet(const std::string& key, const std::vector<std::pair<std::string, std::string>>& fields) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* hash = hashForWriteLocked(key);
    if (!hash) {
        return -1;
    }
    long long created = 0;
    for (const auto& [field, value] : fields) {
        if (hash->find(field) == hash->end()) {
            ++created;
        }
        (*hash)[field] = value;
    }
    return created;
}

std::optional<std::string> RedisDatabase::hashGet(const std::string& key, const std::string& field) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }
    auto* hash = std::get_if<Hash>(&it->second);
    if (!hash) {
        return std::nullopt;
    }
    auto fieldIt = hash->find(field);
    if (fieldIt == hash->end()) {
        return std::nullopt;
    }
    return fieldIt->second;
}

bool RedisDatabase::hashExists(const std::string& key, const std::string& field) {
    return hashGet(key, field).has_value();
}

long long RedisDatabase::hashDel(const std::string& key, const std::vector<std::string>& fields) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return 0;
    }
    auto* hash = std::get_if<Hash>(&it->second);
    if (!hash) {
        return -1;
    }
    long long removed = 0;
    for (const auto& field : fields) {
        removed += hash->erase(field) > 0 ? 1 : 0;
    }
    return removed;
}

long long RedisDatabase::hashLength(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return 0;
    }
    auto* hash = std::get_if<Hash>(&it->second);
    return hash ? static_cast<long long>(hash->size()) : -1;
}

std::optional<RedisDatabase::Hash> RedisDatabase::hashValues(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    auto it = data_.find(key);
    if (it == data_.end()) {
        return Hash{};
    }
    auto* hash = std::get_if<Hash>(&it->second);
    if (!hash) {
        return std::nullopt;
    }
    return *hash;
}

bool RedisDatabase::save(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    purgeExpiredLocked();
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "TINYREDIS 1\n";
    for (const auto& [key, value] : data_) {
        long long expires = -1;
        auto exp = expirations_.find(key);
        if (exp != expirations_.end()) {
            expires = epochMillis(exp->second);
        }
        if (auto str = std::get_if<std::string>(&value)) {
            out << "S " << expires << ' ' << hexEncode(key) << ' ' << hexEncode(*str) << '\n';
        } else if (auto list = std::get_if<List>(&value)) {
            out << "L " << expires << ' ' << hexEncode(key) << ' ' << list->size();
            for (const auto& item : *list) {
                out << ' ' << hexEncode(item);
            }
            out << '\n';
        } else if (auto hash = std::get_if<Hash>(&value)) {
            out << "H " << expires << ' ' << hexEncode(key) << ' ' << hash->size();
            for (const auto& [field, fieldValue] : *hash) {
                out << ' ' << hexEncode(field) << ' ' << hexEncode(fieldValue);
            }
            out << '\n';
        }
    }
    return true;
}

bool RedisDatabase::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    std::string header;
    std::getline(in, header);
    if (header != "TINYREDIS 1") {
        return false;
    }

    std::unordered_map<std::string, Value> loadedData;
    std::unordered_map<std::string, Clock::time_point> loadedExpirations;
    const auto now = Clock::now();

    std::string line;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        char kind = 0;
        long long expires = -1;
        std::string encodedKey;
        row >> kind >> expires >> encodedKey;
        std::string key = hexDecode(encodedKey);
        if (key.empty() && !encodedKey.empty()) {
            return false;
        }
        if (expires >= 0 && timeFromEpochMillis(expires) <= now) {
            continue;
        }
        if (kind == 'S') {
            std::string encodedValue;
            row >> encodedValue;
            loadedData[key] = hexDecode(encodedValue);
        } else if (kind == 'L') {
            std::size_t size = 0;
            row >> size;
            List list;
            for (std::size_t i = 0; i < size; ++i) {
                std::string encodedValue;
                row >> encodedValue;
                list.push_back(hexDecode(encodedValue));
            }
            loadedData[key] = std::move(list);
        } else if (kind == 'H') {
            std::size_t size = 0;
            row >> size;
            Hash hash;
            for (std::size_t i = 0; i < size; ++i) {
                std::string encodedField;
                std::string encodedValue;
                row >> encodedField >> encodedValue;
                hash[hexDecode(encodedField)] = hexDecode(encodedValue);
            }
            loadedData[key] = std::move(hash);
        } else {
            return false;
        }
        if (expires >= 0) {
            loadedExpirations[key] = timeFromEpochMillis(expires);
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    data_ = std::move(loadedData);
    expirations_ = std::move(loadedExpirations);
    purgeExpiredLocked();
    return true;
}

} // namespace tinyredis
