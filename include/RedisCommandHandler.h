#pragma once

#include "RedisDatabase.h"
#include "Resp.h"

namespace tinyredis {

class RedisCommandHandler {
public:
    explicit RedisCommandHandler(RedisDatabase& database);

    RespValue execute(const RespValue& request);

private:
    RedisDatabase& db_;
};

} // namespace tinyredis
