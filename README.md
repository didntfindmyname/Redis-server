# tinyredis

A small Redis-compatible server written from scratch in C++17. It speaks RESP over TCP, stores data in memory, supports concurrent clients, handles key expirations, and periodically persists a simple dump file.

The implementation follows the shape of a learning Redis clone: a RESP parser, a thread-per-client socket server, a mutex-protected database, and command handlers for strings, lists, and hashes.

## Build

```sh
cmake -S . -B build
cmake --build build
```

On Unix-like systems you can also run:

```sh
make
make test
```

On Windows with CMake, the executable is usually under `build\Debug\tinyredis.exe` or `build\Release\tinyredis.exe` depending on the generator.

If you are using MSYS2/MinGW on Windows and do not have CMake installed, run:

```powershell
.\build.ps1
```

## Run

```sh
./build/tinyredis
./build/tinyredis 6380
```

Then connect with `redis-cli`:

```sh
redis-cli -p 6379
```

## Supported Commands

Common:

- `PING [message]`
- `ECHO <message>`
- `FLUSHALL`
- `QUIT`

Keys and strings:

- `SET <key> <value>`
- `GET <key>`
- `DEL <key> [key ...]`
- `UNLINK <key> [key ...]`
- `KEYS *`
- `TYPE <key>`
- `EXPIRE <key> <seconds>`
- `TTL <key>`
- `RENAME <old> <new>`

Lists:

- `LPUSH <key> <value> [value ...]`
- `RPUSH <key> <value> [value ...]`
- `LPOP <key>`
- `RPOP <key>`
- `LLEN <key>`
- `LINDEX <key> <index>`
- `LSET <key> <index> <value>`
- `LREM <key> <count> <value>`
- `LRANGE <key> <start> <stop>`
- `LGET <key>`

Hashes:

- `HSET <key> <field> <value> [field value ...]`
- `HMSET <key> <field> <value> [field value ...]`
- `HGET <key> <field>`
- `HEXISTS <key> <field>`
- `HDEL <key> <field> [field ...]`
- `HLEN <key>`
- `HKEYS <key>`
- `HVALS <key>`
- `HGETALL <key>`

## Persistence

The server loads `dump.my_rdb` on startup if present, saves it every five minutes, and saves again when the server exits cleanly. The dump format is intentionally simple and text based, not Redis RDB-compatible.

## Notes

- RESP arrays and inline commands are both accepted.
- Data is protected by a single mutex, which keeps the implementation simple and correct for a learning server.
- The project was guided by the architecture described in the provided references, but the code here is independent and self-contained.
