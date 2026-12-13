// Self-contained tests: DSP, analysis, database, state handling and editor layout.
// "UnitTests" runs everything. "UnitTests --preview file.png" renders the editor for documentation.
#include "PluginEditor.h"
#include <sqlite3.h>
#include <cstdio>
#include <limits>
#include <thread>

static int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } } while (false)
template <typename F> static bool throws(F&& f) { try { f(); } catch (const std::exception&) { return true; } return false; }

static float sine(double hz, double rate, int i) { return static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * i / rate)); }
static juce::AudioBuffer<float> tone(double hz, double rate, int n, float level = 0.5f, int channels = 2) {
    juce::AudioBuffer<float> b(channels, n);
    for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) b.setSample(c, i, level * sine(hz, rate, i));
    return b;
}
static ParameterValues defaults() { ParameterValues v; for (const auto& s : parameterSpecs) v[s.id] = s.initial; return v; }

static void bandMeterTests() {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const std::pair<double, size_t> cases[] {{60.0, 0}, {800.0, 1}, {9000.0, 2}};
        for (const auto& [hz, expected] : cases) {
            BandEnergyMeter m; m.prepare(rate);
            for (int i = 0; i < 48000; ++i) m.push(0, sine(hz, rate, i));
            const auto& e = m.energy();
            CHECK(static_cast<size_t>(std::max_element(e.begin(), e.end()) - e.begin()) == expected);
        }
    }
}

static void fifoTests() {
    SampleFifo<8> f; float x = 0;
    CHECK(!f.pop(x));
    for (int i = 0; i < 8; ++i) CHECK(f.push(static_cast<float>(i)));
    CHECK(!f.push(99.0f)); // full: newest is dropped, queued data is untouched
    for (int i = 0; i < 8; ++i) { CHECK(f.pop(x)); CHECK(x == static_cast<float>(i)); }
    CHECK(!f.pop(x));

    auto shared = std::make_unique<SampleFifo<64>>();
    constexpr int total = 200000;
    std::thread producer([&] { for (int i = 0; i < total;) if (shared->push(static_cast<float>(i))) ++i; else std::this_thread::yield(); });
    bool ordered = true;
    for (int i = 0; i < total;) if (shared->pop(x)) { ordered = ordered && x == static_cast<float>(i); ++i; } else std::this_thread::yield();
    producer.join();
    CHECK(ordered);
}

static void spectrumTests() {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const size_t band : {size_t{6}, size_t{14}, size_t{22}}) {
            SpectrumAnalyser a;
            for (int i = 0; i < SpectrumAnalyser::size; ++i) a.push(sine(bandCentreHz(band), rate, i));
            for (int i = 0; i < 40; ++i) a.analyse(rate); // let the display smoothing settle
            const auto& l = a.levels();
            CHECK(static_cast<size_t>(std::max_element(l.begin(), l.end()) - l.begin()) == band);
            CHECK(std::abs(l[band]) < 0.5f); // full-scale sine reads 0 dBFS
        }
    SpectrumAnalyser silent; silent.analyse(48000);
    CHECK(*std::max_element(silent.levels().begin(), silent.levels().end()) == SpectrumAnalyser::floorDb);
}

static void maskingTests() {
    BandLevels quiet; quiet.fill(-100.0f);
    auto a = quiet, b = quiet;
    CHECK(detectMasking(a, b).count == 0);
    a[10] = -12; b[20] = -12; CHECK(detectMasking(a, b).count == 0);      // different bands
    b[10] = -12; { const auto r = detectMasking(a, b); CHECK(r.count == 1); CHECK(r.conflicts[0].severity > 0.99f); CHECK(juce::approximatelyEqual(r.conflicts[0].centreHz, bandCentreHz(10))); }
    b[10] = -30; CHECK(detectMasking(a, b).count == 0);                   // one clearly dominates
    b = a = quiet;
    for (size_t i = 0; i < 5; ++i) { a[4 + i] = -10.0f - 3.0f * static_cast<float>(i); b[4 + i] = a[4 + i] + 1.0f; }
    const auto r = detectMasking(a, b);
    CHECK(r.count == MaskingReport::maximum);
    CHECK(r.conflicts[0].severity >= r.conflicts[1].severity && r.conflicts[1].severity >= r.conflicts[2].severity);
    CHECK(r.conflicts[0].referenceIsLouder);
    a[4] = std::numeric_limits<float>::quiet_NaN(); CHECK(detectMasking(a, b).count <= MaskingReport::maximum);
}

static void processorTests() {
    juce::MidiBuffer midi;
    AetherMixAudioProcessor p;
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> empty(2, 0); p.processBlock(empty, midi);
    juce::AudioBuffer<float> silence(2, 128); silence.clear(); p.processBlock(silence, midi);
    CHECK(silence.getMagnitude(0, 128) == 0.0f);
    CHECK(p.inputRmsDb.load() <= -100.0f);

    // A block larger than promised must be processed, and must match normal-sized blocks.
    AetherMixAudioProcessor small, large;
    for (auto* q : {&small, &large}) { q->applyValues({{"low", 6.0f}, {"drive", 0.4f}, {"mix", 80.0f}}); q->prepareToPlay(48000, 128); }
    auto x = tone(440, 48000, 1000), y = x; const auto original = x;
    large.processBlock(x, midi);
    for (int at = 0; at < 1000; at += 128) {
        float* ch[] {y.getWritePointer(0, at), y.getWritePointer(1, at)};
        juce::AudioBuffer<float> view(ch, 2, juce::jmin(128, 1000 - at)); small.processBlock(view, midi);
    }
    float difference = 0, effect = 0;
    for (int i = 0; i < 1000; ++i) { difference = juce::jmax(difference, std::abs(x.getSample(0, i) - y.getSample(0, i))); effect = juce::jmax(effect, std::abs(x.getSample(0, i) - original.getSample(0, i))); }
    CHECK(difference == 0.0f);
    CHECK(effect > 0.01f);

    // Output gain ramps instead of jumping.
    AetherMixAudioProcessor g; g.applyValues({{"threshold", 0.0f}, {"ratio", 1.0f}}); g.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> dc(2, 64); for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(dc.getWritePointer(c), 0.1f, 64);
    auto first = dc, second = dc; g.processBlock(first, midi);
    g.applyValues({{"output", -24.0f}}); g.processBlock(second, midi);
    CHECK(std::abs(second.getSample(0, 0) - first.getSample(0, 63)) < 0.001f);

    // Bus rules.
    using Set = juce::AudioChannelSet; juce::AudioProcessor::BusesLayout l;
    l.inputBuses = {Set::stereo(), Set::disabled()}; l.outputBuses = {Set::stereo()}; CHECK(p.isBusesLayoutSupported(l));
    l.inputBuses.set(1, Set::stereo()); CHECK(p.isBusesLayoutSupported(l));
    l.inputBuses.set(0, Set::mono()); CHECK(!p.isBusesLayoutSupported(l));
}

static void sideChainTests() {
    AetherMixAudioProcessor plain, withReference; juce::MidiBuffer midi;
    CHECK(withReference.enableAllBuses());
    CHECK(withReference.getTotalNumInputChannels() == 4);
    plain.prepareToPlay(48000, 512); withReference.prepareToPlay(48000, 512);
    auto main = tone(400, 48000, 512);
    juce::AudioBuffer<float> four(4, 512);
    for (int c = 0; c < 4; ++c) four.copyFrom(c, 0, c < 2 ? main.getReadPointer(c) : tone(3000, 48000, 512).getReadPointer(0), 512);
    plain.processBlock(main, midi); withReference.processBlock(four, midi);
    float leak = 0; for (int i = 0; i < 512; ++i) leak = juce::jmax(leak, std::abs(main.getSample(0, i) - four.getSample(0, i)));
    CHECK(leak == 0.0f); // the reference never reaches the output
    CHECK(withReference.referenceConnected.load() && !plain.referenceConnected.load());
}

static void stateTests() {
    AetherMixAudioProcessor a, b;
    a.applyValues({{"low", 7.5f}, {"mix", 42.0f}});
    juce::MemoryBlock state; a.getStateInformation(state);
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(a.currentValues() == b.currentValues());

    const auto before = b.currentValues();
    b.setStateInformation(nullptr, 10); b.setStateInformation("junk", 4); b.setStateInformation(state.getData(), 12);
    CHECK(b.currentValues() == before);

    juce::XmlElement hostile("PARAMETERS");
    const std::pair<const char*, const char*> rows[] {{"low", "9999"}, {"mix", "nan"}, {"nope", "1"}};
    for (const auto& [id, value] : rows) { auto* e = hostile.createNewChildElement("PARAM"); e->setAttribute("id", id); e->setAttribute("value", value); }
    juce::MemoryBlock bad; juce::AudioProcessor::copyXmlToBinary(hostile, bad);
    b.setStateInformation(bad.getData(), static_cast<int>(bad.getSize()));
    for (const auto& [id, v] : b.currentValues()) CHECK(std::isfinite(v) && v >= findParameter(id)->minimum && v <= findParameter(id)->maximum);
}

static void rawSql(const juce::File& f, const char* sql) {
    sqlite3* db = nullptr; CHECK(sqlite3_open(f.getFullPathName().toRawUTF8(), &db) == SQLITE_OK);
    CHECK(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK); sqlite3_close(db);
}
static int rawCount(const juce::File& f, const char* sql) {
    sqlite3* db = nullptr; sqlite3_stmt* s = nullptr; int n = -1;
    if (sqlite3_open(f.getFullPathName().toRawUTF8(), &db) == SQLITE_OK && sqlite3_prepare_v2(db, sql, -1, &s, nullptr) == SQLITE_OK && sqlite3_step(s) == SQLITE_ROW) n = sqlite3_column_int(s, 0);
    sqlite3_finalize(s); sqlite3_close(db); return n;
}

static void databaseTests(const juce::File& folder) {
    const auto file = folder.getChildFile("presets.sqlite3");
    const auto path = file.getFullPathName().toStdString();
    const std::string hostile = "x'); DROP TABLE presets; --";
    auto values = defaults(); values["low"] = 4.2f;
    {
        PresetStore db(path);
        db.savePreset("Vocal", defaults()); db.savePreset("Vocal", values); db.savePreset(hostile, defaults()); db.savePreset("bass", defaults());
        CHECK(db.listPresets().size() == 3);
        CHECK(!db.loadPreset("missing"));
        CHECK(throws([&] { db.savePreset("", values); }));
        CHECK(throws([&] { db.savePreset(std::string(81, 'x'), values); }));
        CHECK(throws([&] { db.savePreset("two\nlines", values); }));
        auto bad = values; bad["low"] = 500.0f;                                    CHECK(throws([&] { db.savePreset("Vocal", bad); }));
        bad = values; bad["low"] = std::numeric_limits<float>::quiet_NaN();        CHECK(throws([&] { db.savePreset("Vocal", bad); }));
        bad = values; bad.erase("mix");                                            CHECK(throws([&] { db.savePreset("Vocal", bad); }));
        bad["unknown"] = 1.0f;                                                     CHECK(throws([&] { db.savePreset("Vocal", bad); }));
        CHECK(db.loadPreset("Vocal") == values); // rejected saves changed nothing
    }
    {
        PresetStore db(path); // reopened: data survived
        CHECK(db.loadPreset("Vocal") == values);
        CHECK(db.loadPreset(hostile).has_value());
        AnalysisRecord r; r.presetName = "Vocal"; r.inputDb = -18; r.outputDb = -14; r.conflicts = {{250, 0.4}, {500, 0.9}};
        const auto id = db.saveAnalysis(r);
        auto history = db.recentAnalyses(5);
        CHECK(history.size() == 1 && history[0].id == id && history[0].presetName == "Vocal");
        CHECK(history[0].conflicts.size() == 2 && history[0].conflicts[0].centreHz == 500);
        r.conflicts = {{100, 0.5}, {200, 7.0}}; // second row violates a CHECK: the whole record must roll back
        CHECK(throws([&] { db.saveAnalysis(r); }));
        CHECK(db.recentAnalyses(5).size() == 1);
        CHECK(db.removePreset("Vocal")); CHECK(!db.removePreset("Vocal"));
        history = db.recentAnalyses(5);
        CHECK(history.size() == 1 && !history[0].presetName); // history outlives the preset
        r.conflicts = {{100, 0.5}}; for (int i = 0; i < PresetStore::maximumStoredAnalyses + 5; ++i) db.saveAnalysis(r);
        CHECK(static_cast<int>(db.recentAnalyses(10000).size()) == PresetStore::maximumStoredAnalyses);
    }
    CHECK(rawCount(file, "SELECT count(*) FROM preset_values WHERE preset_id NOT IN (SELECT id FROM presets)") == 0);
    CHECK(rawCount(file, "SELECT count(*) FROM analysis_conflicts WHERE analysis_id NOT IN (SELECT id FROM analyses)") == 0);

    rawSql(file, "UPDATE preset_values SET value = 9000.0 WHERE parameter_id = 'low'"); // edited outside the plugin
    { PresetStore db(path); CHECK(throws([&] { db.loadPreset("bass"); })); }
    rawSql(file, "PRAGMA user_version = 99"); CHECK(throws([&] { PresetStore db(path); }));
    const auto corrupt = folder.getChildFile("corrupt.sqlite3"); corrupt.replaceWithText(juce::String::repeatedString("not a database ", 100));
    CHECK(throws([&] { PresetStore db(corrupt.getFullPathName().toStdString()); }));

    // Two plugin instances share the file. A held write lock gives an error, not a hang or partial write.
    const auto shared = folder.getChildFile("shared.sqlite3"); const auto sharedPath = shared.getFullPathName().toStdString();
    PresetStore one(sharedPath), two(sharedPath); one.savePreset("A", defaults()); CHECK(two.loadPreset("A").has_value());
    sqlite3* lock = nullptr; sqlite3_open(sharedPath.c_str(), &lock); sqlite3_exec(lock, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr);
    CHECK(throws([&] { two.savePreset("B", defaults()); })); sqlite3_exec(lock, "ROLLBACK", nullptr, nullptr, nullptr); sqlite3_close(lock);
    two.savePreset("B", defaults()); CHECK(one.listPresets().size() == 2);
}

static void migrationTests(const juce::File& folder) {
    AetherMixAudioProcessor p; p.applyValues({{"high", -6.0f}});
    const auto xml = p.parameters.copyState().createXml()->toString(); // what Milestone Four stored
    const auto create = [&](const juce::File& f) {
        rawSql(f, "CREATE TABLE presets(name TEXT PRIMARY KEY NOT NULL, state TEXT NOT NULL, updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)");
        rawSql(f, ("INSERT INTO presets(name,state) VALUES('Old','" + xml + "')").toRawUTF8());
    };
    const auto good = folder.getChildFile("v1.sqlite3"); create(good);
    { PresetStore db(good.getFullPathName().toStdString(), AetherMixAudioProcessorEditor::decodeLegacyPreset); CHECK(db.loadPreset("Old") == p.currentValues()); }
    CHECK(rawCount(good, "SELECT count(*) FROM sqlite_schema WHERE name='presets_v1'") == 0);
    const auto mixed = folder.getChildFile("v1bad.sqlite3"); create(mixed); rawSql(mixed, "INSERT INTO presets(name,state) VALUES('Broken','<x/>')");
    { PresetStore db(mixed.getFullPathName().toStdString(), AetherMixAudioProcessorEditor::decodeLegacyPreset); CHECK(db.listPresets().size() == 1); }
    CHECK(rawCount(mixed, "SELECT count(*) FROM presets_v1") == 2); // unreadable originals are kept
}

static void editorTests(const juce::File& folder) {
    AetherMixAudioProcessor p;
    AetherMixAudioProcessorEditor e(p, folder.getChildFile("editor.sqlite3"));
    const std::pair<int, int> sizes[] {{e.getWidth(), e.getHeight()}, {880, 760}, {1500, 1100}};
    for (const auto& [w, h] : sizes) {
        e.setSize(w, h);
        int sliders = 0;
        for (auto* a : e.getChildren()) {
            if (!a->isVisible() || dynamic_cast<juce::ResizableCornerComponent*>(a)) continue;
            if (dynamic_cast<juce::Slider*>(a)) { ++sliders; CHECK(a->getWidth() >= 60 && a->getHeight() >= 70); }
            CHECK(!a->getBounds().isEmpty() && e.getLocalBounds().contains(a->getBounds()));
            for (auto* b : e.getChildren())
                if (a < b && b->isVisible() && !dynamic_cast<juce::ResizableCornerComponent*>(b)) CHECK(!a->getBounds().intersects(b->getBounds()));
        }
        CHECK(sliders == static_cast<int>(parameterSpecs.size()));
    }
    CHECK(!folder.getChildFile("editor.sqlite3").exists()); // opening the editor does not create files

    const auto button = [&e](const char* text) { for (auto* c : e.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*>(c)) if (b->getButtonText() == text) return b; return static_cast<juce::TextButton*>(nullptr); };
    juce::ComboBox* box = nullptr; for (auto* c : e.getChildren()) if (auto* b = dynamic_cast<juce::ComboBox*>(c)) box = b;
    p.applyValues({{"low", 5.0f}}); box->setText("Drums", juce::dontSendNotification); button("Save")->onClick();
    p.applyValues({{"low", 0.0f}}); button("Load")->onClick();
    CHECK(juce::approximatelyEqual(p.currentValues()["low"], 5.0f));
    CHECK(box->getNumItems() == 1);
}

static int preview(const juce::File& png, const juce::File& folder) {
    AetherMixAudioProcessor p; p.enableAllBuses();
    p.applyValues({{"low", 3.0f}, {"mid", -2.5f}, {"high", 2.0f}, {"drive", 0.15f}});
    p.setRateAndBufferSizeDetails(48000, 512); p.prepareToPlay(48000, 512);
    AetherMixAudioProcessorEditor e(p, folder.getChildFile("preview.sqlite3")); juce::MidiBuffer midi; juce::Random rng(499);
    std::array<float, 2> pink {};
    for (int block = 0, t = 0; block < 400; ++block) {
        juce::AudioBuffer<float> b(4, 512);
        for (int i = 0; i < 512; ++i, ++t) {
            for (auto& x : pink) x = 0.97f * x + 0.03f * (rng.nextFloat() - 0.5f);
            const float track = 0.12f * sine(110, 48000, t) + 0.10f * sine(403, 48000, t) + 0.05f * sine(2032, 48000, t) + pink[0];
            const float other = 0.10f * sine(403, 48000, t) + 0.06f * sine(1280, 48000, t) + 0.05f * sine(2032, 48000, t) + pink[1];
            for (int c = 0; c < 4; ++c) b.setSample(c, i, c < 2 ? track : other);
        }
        p.processBlock(b, midi);
        if (block % 8 == 7) juce::MessageManager::getInstance()->runDispatchLoopUntil(70);
    }
    juce::FileOutputStream out(png);
    return out.openedOk() && out.setPosition(0) && out.truncate().wasOk() && juce::PNGImageFormat().writeImageToStream(e.createComponentSnapshot(e.getLocalBounds()), out) ? 0 : 1;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("aethermix-tests", {}, false);
    folder.createDirectory();
    int result = 0;
    if (argc == 3 && juce::String(argv[1]) == "--preview") result = preview(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]), folder);
    else {
        bandMeterTests(); fifoTests(); spectrumTests(); maskingTests(); processorTests(); sideChainTests(); stateTests();
        databaseTests(folder); migrationTests(folder); editorTests(folder);
        std::printf("%d checks, %d failures\n", checks, failures);
        result = failures == 0 ? 0 : 1;
    }
    folder.deleteRecursively();
    return result;
}
