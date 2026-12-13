#pragma once
#include <sqlite3.h>
#include <string>
#include <stdexcept>
#include <memory>
#include <optional>
#include <vector>

// Call only from the UI/message thread, never processBlock.
class PresetDatabase {
    sqlite3* db = nullptr;
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
    void check(int rc) { if (rc != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db)); }
    Statement prepare(const char* sql) {
        sqlite3_stmt* s = nullptr;
        int rc = sqlite3_prepare_v2(db, sql, -1, &s, nullptr);
        Statement result(s, sqlite3_finalize); check(rc); return result;
    }
    void bind(sqlite3_stmt* s, int i, const std::string& v) {
        check(sqlite3_bind_text(s, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT));
    }
    void done(sqlite3_stmt* s) { if (sqlite3_step(s) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db)); }
    static void validate(const std::string& name) {
        if (name.empty() || name.size() > 80 || name.find(char(0)) != std::string::npos) throw std::invalid_argument("Preset name must contain 1–80 bytes");
    }
public:
    explicit PresetDatabase(const std::string& path) {
        try {
            check(sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr));
            check(sqlite3_busy_timeout(db, 250));
            check(sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS presets(name TEXT PRIMARY KEY NOT NULL CHECK(length(name) BETWEEN 1 AND 80), state TEXT NOT NULL CHECK(length(state) BETWEEN 1 AND 65536), updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP);", nullptr, nullptr, nullptr));
        } catch (...) { sqlite3_close(db); throw; }
    }
    ~PresetDatabase() { sqlite3_close(db); }
    PresetDatabase(const PresetDatabase&) = delete;
    PresetDatabase& operator=(const PresetDatabase&) = delete;
    void save(const std::string& name, const std::string& state) {
        validate(name); if (state.empty() || state.size()>65536) throw std::invalid_argument("Invalid state size");
        auto s = prepare("INSERT INTO presets(name,state) VALUES(?,?) ON CONFLICT(name) DO UPDATE SET state=excluded.state,updated_at=CURRENT_TIMESTAMP");
        bind(s.get(),1,name); bind(s.get(),2,state); done(s.get());
    }
    std::optional<std::string> load(const std::string& name) {
        validate(name); auto s=prepare("SELECT state FROM presets WHERE name=?"); bind(s.get(),1,name);
        int rc=sqlite3_step(s.get()); if(rc==SQLITE_DONE) return std::nullopt;
        if(rc!=SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db));
        auto p=sqlite3_column_text(s.get(),0); return std::string(reinterpret_cast<const char*>(p),sqlite3_column_bytes(s.get(),0));
    }
    bool remove(const std::string& name) {
        validate(name); auto s=prepare("DELETE FROM presets WHERE name=?"); bind(s.get(),1,name); done(s.get()); return sqlite3_changes(db)>0;
    }
};
