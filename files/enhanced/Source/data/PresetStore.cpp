#include "PresetStore.h"
#include "../Parameters.h"
#include <sqlite3.h>
#include <cmath>

namespace {
constexpr const char* schemaSql = R"sql(
CREATE TABLE presets(
    id         INTEGER PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE CHECK(length(name) BETWEEN 1 AND 80),
    created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE preset_values(
    preset_id    INTEGER NOT NULL REFERENCES presets(id) ON DELETE CASCADE,
    parameter_id TEXT NOT NULL,
    value        REAL NOT NULL CHECK(typeof(value) = 'real'),
    PRIMARY KEY(preset_id, parameter_id)
) WITHOUT ROWID;
CREATE TABLE analyses(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    captured_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    preset_id   INTEGER REFERENCES presets(id) ON DELETE SET NULL,
    input_db REAL NOT NULL, output_db REAL NOT NULL,
    low_db   REAL NOT NULL, mid_db    REAL NOT NULL, high_db REAL NOT NULL
);
CREATE INDEX analyses_by_preset ON analyses(preset_id);
CREATE TABLE analysis_conflicts(
    analysis_id INTEGER NOT NULL REFERENCES analyses(id) ON DELETE CASCADE,
    centre_hz   REAL NOT NULL CHECK(centre_hz > 0),
    severity    REAL NOT NULL CHECK(severity BETWEEN 0 AND 1),
    PRIMARY KEY(analysis_id, centre_hz)
) WITHOUT ROWID;
PRAGMA user_version = 2;
)sql";

void validateName(const std::string& name) {
    if (name.empty() || name.size() > 80) throw std::invalid_argument("Preset name must be 1 to 80 bytes long");
    for (const unsigned char c : name)
        if (c < 0x20 || c == 0x7f) throw std::invalid_argument("Preset name contains a control character");
}

// Applied on write AND on read: the file is user-writable, so stored rows are untrusted input.
void validateValues(const ParameterValues& values) {
    if (values.size() != parameterSpecs.size()) throw std::invalid_argument("Preset is incomplete");
    for (const auto& [id, value] : values) {
        const auto* spec = findParameter(id);
        if (spec == nullptr) throw std::invalid_argument("Preset contains an unknown parameter");
        if (!std::isfinite(value) || value < spec->minimum || value > spec->maximum)
            throw std::invalid_argument("Preset value is out of range: " + id);
    }
}

std::string text(sqlite3_stmt* s, int column) {
    const auto* p = sqlite3_column_text(s, column);
    return p == nullptr ? std::string{} : std::string(reinterpret_cast<const char*>(p), static_cast<size_t>(sqlite3_column_bytes(s, column)));
}
} // namespace

// Rolls back unless commit() is reached, so an exception cannot leave half a preset behind.
class PresetStore::Transaction {
public:
    explicit Transaction(PresetStore& s) : store(s) { store.execute("BEGIN IMMEDIATE"); }
    ~Transaction() { if (!committed) sqlite3_exec(store.db.get(), "ROLLBACK", nullptr, nullptr, nullptr); }
    void commit() { store.execute("COMMIT"); committed = true; }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
private:
    PresetStore& store;
    bool committed = false;
};

PresetStore::PresetStore(const std::string& path, const LegacyDecoder& decoder) : db(nullptr, sqlite3_close) {
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    db.reset(raw); // SQLite can return a handle even on failure; it must still be closed
    if (rc != SQLITE_OK) fail();
    sqlite3_busy_timeout(raw, 250);
    sqlite3_db_config(raw, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr);
    execute("PRAGMA trusted_schema = OFF");
    execute("PRAGMA foreign_keys = ON"); // off by default, and set per connection
    migrate(decoder);
}

PresetStore::~PresetStore() = default;

void PresetStore::fail() const { throw std::runtime_error(std::string("Database error: ") + sqlite3_errmsg(db.get())); }
void PresetStore::execute(const char* sql) { if (sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) != SQLITE_OK) fail(); }

PresetStore::Statement PresetStore::prepare(const char* sql) {
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(db.get(), sql, -1, &raw, nullptr) != SQLITE_OK) fail();
    return {raw, sqlite3_finalize};
}
bool PresetStore::step(sqlite3_stmt* s) {
    const int rc = sqlite3_step(s);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) fail();
    return rc == SQLITE_ROW;
}
void PresetStore::bind(sqlite3_stmt* s, int i, const std::string& v) {
    if (sqlite3_bind_text(s, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT) != SQLITE_OK) fail();
}
void PresetStore::bind(sqlite3_stmt* s, int i, double v) { if (sqlite3_bind_double(s, i, v) != SQLITE_OK) fail(); }
void PresetStore::bind(sqlite3_stmt* s, int i, std::int64_t v) { if (sqlite3_bind_int64(s, i, v) != SQLITE_OK) fail(); }

int PresetStore::userVersion() {
    auto s = prepare("PRAGMA user_version");
    step(s.get());
    return sqlite3_column_int(s.get(), 0);
}
bool PresetStore::hasTable(const char* name) {
    auto s = prepare("SELECT 1 FROM sqlite_schema WHERE type='table' AND name=?");
    bind(s.get(), 1, std::string(name));
    return step(s.get());
}

void PresetStore::migrate(const LegacyDecoder& decoder) {
    if (userVersion() == schemaVersion) return;
    Transaction transaction(*this);
    const int version = userVersion(); // re-read under the write lock: another instance may have migrated
    if (version == schemaVersion) return;
    if (version != 0) throw std::runtime_error("Preset database was created by a different AetherMix version");

    const bool legacy = hasTable("presets"); // Milestone Four stored one XML blob per preset
    if (legacy) execute("ALTER TABLE presets RENAME TO presets_v1");
    execute(schemaSql);
    if (legacy) {
        bool allConverted = true;
        {
            auto s = prepare("SELECT name, state FROM presets_v1");
            while (step(s.get())) {
                const auto values = decoder ? decoder(text(s.get(), 1)) : std::nullopt;
                try {
                    if (!values) throw std::invalid_argument("unreadable");
                    writePreset(text(s.get(), 0), *values);
                } catch (const std::invalid_argument&) { allConverted = false; }
            }
        }
        if (allConverted) execute("DROP TABLE presets_v1"); // otherwise keep the originals for recovery
    }
    transaction.commit();
}

void PresetStore::writePreset(const std::string& name, const ParameterValues& values) {
    validateName(name);
    validateValues(values);
    auto upsert = prepare("INSERT INTO presets(name) VALUES(?) "
                          "ON CONFLICT(name) DO UPDATE SET updated_at = CURRENT_TIMESTAMP RETURNING id");
    bind(upsert.get(), 1, name);
    step(upsert.get());
    const auto id = static_cast<std::int64_t>(sqlite3_column_int64(upsert.get(), 0));
    while (step(upsert.get())) {}

    auto clear = prepare("DELETE FROM preset_values WHERE preset_id = ?");
    bind(clear.get(), 1, id);
    step(clear.get());

    auto insert = prepare("INSERT INTO preset_values(preset_id, parameter_id, value) VALUES(?,?,?)");
    for (const auto& [parameter, value] : values) {
        bind(insert.get(), 1, id);
        bind(insert.get(), 2, parameter);
        bind(insert.get(), 3, static_cast<double>(value));
        step(insert.get());
        sqlite3_reset(insert.get());
    }
}

void PresetStore::savePreset(const std::string& name, const ParameterValues& values) {
    Transaction transaction(*this);
    writePreset(name, values);
    transaction.commit();
}

std::optional<ParameterValues> PresetStore::loadPreset(const std::string& name) {
    validateName(name);
    auto s = prepare("SELECT v.parameter_id, v.value FROM presets p LEFT JOIN preset_values v ON v.preset_id = p.id WHERE p.name = ?");
    bind(s.get(), 1, name);
    ParameterValues values;
    bool found = false;
    while (step(s.get())) {
        found = true;
        values[text(s.get(), 0)] = static_cast<float>(sqlite3_column_double(s.get(), 1));
    }
    if (!found) return std::nullopt;
    validateValues(values);
    return values;
}

bool PresetStore::removePreset(const std::string& name) {
    validateName(name);
    auto s = prepare("DELETE FROM presets WHERE name = ?"); // foreign keys clean up the child rows
    bind(s.get(), 1, name);
    step(s.get());
    return sqlite3_changes(db.get()) > 0;
}

std::vector<PresetInfo> PresetStore::listPresets() {
    auto s = prepare("SELECT name, updated_at FROM presets ORDER BY name COLLATE NOCASE, name");
    std::vector<PresetInfo> result;
    while (step(s.get())) result.push_back({text(s.get(), 0), text(s.get(), 1)});
    return result;
}

std::int64_t PresetStore::saveAnalysis(const AnalysisRecord& record) {
    for (const double v : {record.inputDb, record.outputDb, record.lowDb, record.midDb, record.highDb})
        if (!std::isfinite(v)) throw std::invalid_argument("Analysis value is not finite");

    Transaction transaction(*this);
    auto s = prepare("INSERT INTO analyses(preset_id, input_db, output_db, low_db, mid_db, high_db) "
                     "VALUES((SELECT id FROM presets WHERE name = ?),?,?,?,?,?)");
    if (record.presetName) bind(s.get(), 1, *record.presetName); // unbound means NULL
    int i = 2;
    for (const double v : {record.inputDb, record.outputDb, record.lowDb, record.midDb, record.highDb}) bind(s.get(), i++, v);
    step(s.get());
    const auto id = static_cast<std::int64_t>(sqlite3_last_insert_rowid(db.get()));

    auto c = prepare("INSERT INTO analysis_conflicts(analysis_id, centre_hz, severity) VALUES(?,?,?)");
    for (const auto& conflict : record.conflicts) {
        bind(c.get(), 1, id);
        bind(c.get(), 2, conflict.centreHz);
        bind(c.get(), 3, conflict.severity);
        step(c.get());
        sqlite3_reset(c.get());
    }
    auto prune = prepare("DELETE FROM analyses WHERE id <= ?");
    bind(prune.get(), 1, id - maximumStoredAnalyses);
    step(prune.get());
    transaction.commit();
    return id;
}

std::vector<AnalysisRecord> PresetStore::recentAnalyses(int limit) {
    auto s = prepare("SELECT a.id, a.captured_at, p.name, a.input_db, a.output_db, a.low_db, a.mid_db, a.high_db "
                     "FROM analyses a LEFT JOIN presets p ON p.id = a.preset_id ORDER BY a.id DESC LIMIT ?");
    bind(s.get(), 1, static_cast<std::int64_t>(limit < 0 ? 0 : limit));
    auto c = prepare("SELECT centre_hz, severity FROM analysis_conflicts WHERE analysis_id = ? ORDER BY severity DESC");
    std::vector<AnalysisRecord> result;
    while (step(s.get())) {
        AnalysisRecord r;
        r.id = sqlite3_column_int64(s.get(), 0);
        r.capturedAt = text(s.get(), 1);
        if (sqlite3_column_type(s.get(), 2) != SQLITE_NULL) r.presetName = text(s.get(), 2);
        int column = 3;
        for (double* v : {&r.inputDb, &r.outputDb, &r.lowDb, &r.midDb, &r.highDb}) *v = sqlite3_column_double(s.get(), column++);
        bind(c.get(), 1, r.id);
        while (step(c.get())) r.conflicts.push_back({sqlite3_column_double(c.get(), 0), sqlite3_column_double(c.get(), 1)});
        sqlite3_reset(c.get());
        result.push_back(std::move(r));
    }
    return result;
}
