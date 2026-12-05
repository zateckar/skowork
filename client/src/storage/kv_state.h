// A key/value state table of a service in app.db (agenda_state, meeting_state, msg_state, triage_state, teams_state):
// "key TEXT PRIMARY KEY, value TEXT NOT NULL". Every call takes the database lock (it is recursive, so callers that
// already hold it may call too); bump reads and writes under one lock.
#pragma once

#include "base/result.h"

#include <optional>
#include <string>

namespace wb {

class Database;

class KvState {
public:
    // `table` is a fixed table name from the schema, never user input.
    KvState(Database& db, std::string table);

    [[nodiscard]] std::optional<std::string> find(const std::string& key) const;
    [[nodiscard]] std::string get(const std::string& key, const std::string& fallback = {}) const;
    // The value as an integer; fallback when the key is missing, empty or not wholly a number (or out of range).
    [[nodiscard]] long long get_int(const std::string& key, long long fallback = 0) const;
    Status put(const std::string& key, const std::string& value);
    Status put_int(const std::string& key, long long value);
    // Adds `by` to the integer value (missing: 0).
    Status bump(const std::string& key, long long by = 1);
    Status erase(const std::string& key);

private:
    Database& db_;
    std::string select_, upsert_, erase_;
};

}  // namespace wb
