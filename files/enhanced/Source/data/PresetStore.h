#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

using ParameterValues = std::map<std::string, float>;

struct PresetInfo { std::string name, updatedAt; };

struct AnalysisConflict { double centreHz = 0, severity = 0; };

struct AnalysisRecord {
    std::int64_t id = 0;
    std::string capturedAt;
    std::optional<std::string> presetName; // empty if the settings were unsaved or the preset was deleted
    double inputDb = 0, outputDb = 0, lowDb = 0, midDb = 0, highDb = 0;
    std::vector<AnalysisConflict> conflicts;
};

// SQLite storage for presets and analysis history. Message thread only: never call from
// processBlock. Every method either completes or throws with the database unchanged.
class PresetStore {
public:
    // Converts a Milestone Four XML preset to values, or nullopt if it is not readable.
    using LegacyDecoder = std::function<std::optional<ParameterValues>(const std::string&)>;

    explicit PresetStore(const std::string& utf8Path, const LegacyDecoder& = {});
    ~PresetStore();

    void savePreset(const std::string& name, const ParameterValues&); // inserts or replaces
    std::optional<ParameterValues> loadPreset(const std::string& name);
    bool removePreset(const std::string& name);
    std::vector<PresetInfo> listPresets();

    std::int64_t saveAnalysis(const AnalysisRecord&); // id and capturedAt are assigned here
    std::vector<AnalysisRecord> recentAnalyses(int limit);

    static constexpr int schemaVersion = 2;
    static constexpr int maximumStoredAnalyses = 500; // oldest rows are pruned

private:
    using Statement = std::unique_ptr<sqlite3_stmt, int (*)(sqlite3_stmt*)>;
    class Transaction;

    [[noreturn]] void fail() const;
    void execute(const char* sql);
    Statement prepare(const char* sql);
    bool step(sqlite3_stmt*); // true while a row is available
    void bind(sqlite3_stmt*, int index, const std::string&);
    void bind(sqlite3_stmt*, int index, double);
    void bind(sqlite3_stmt*, int index, std::int64_t);
    int userVersion();
    bool hasTable(const char* name);
    void migrate(const LegacyDecoder&);
    void writePreset(const std::string& name, const ParameterValues&);

    std::unique_ptr<sqlite3, int (*)(sqlite3*)> db;
};
