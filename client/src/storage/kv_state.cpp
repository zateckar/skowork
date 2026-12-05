#include "storage/kv_state.h"

#include "storage/database.h"

#include <charconv>
#include <mutex>

namespace wb {

KvState::KvState(Database& db, std::string table)
    : db_(db),
      select_("SELECT value FROM " + table + " WHERE key=?1"),
      upsert_("INSERT OR REPLACE INTO " + table + "(key, value) VALUES(?1, ?2)"),
      erase_("DELETE FROM " + table + " WHERE key=?1") {}

std::optional<std::string> KvState::find(const std::string& key) const {
    const std::lock_guard lock(db_.mutex());
    auto s = db_.prepare(select_);
    s.bind(1, key);
    if (!s.step()) return std::nullopt;
    return s.col_text(0);
}

std::string KvState::get(const std::string& key, const std::string& fallback) const { return find(key).value_or(fallback); }

long long KvState::get_int(const std::string& key, long long fallback) const {
    const auto v = find(key);
    if (!v || v->empty()) return fallback;
    long long n = 0;
    const char* end = v->data() + v->size();
    const auto [ptr, ec] = std::from_chars(v->data(), end, n);
    return ec == std::errc() && ptr == end ? n : fallback;  // the whole value: "12abc" is not a number
}

Status KvState::put(const std::string& key, const std::string& value) {
    const std::lock_guard lock(db_.mutex());
    auto s = db_.prepare(upsert_);
    s.bind(1, key).bind(2, value);
    return s.run();
}

Status KvState::put_int(const std::string& key, long long value) { return put(key, std::to_string(value)); }

Status KvState::bump(const std::string& key, long long by) {
    const std::lock_guard lock(db_.mutex());
    return put_int(key, get_int(key) + by);
}

Status KvState::erase(const std::string& key) {
    const std::lock_guard lock(db_.mutex());
    auto s = db_.prepare(erase_);
    s.bind(1, key);
    return s.run();
}

}  // namespace wb
