#include "PluginEditor.h"
#include <cmath>

namespace {
const auto bg = juce::Colour(0xff0d121b);
const auto panel = juce::Colour(0xff182331);
const auto cyan = juce::Colour(0xff52d5da);
const auto orange = juce::Colour(0xffffad65);
const auto muted = juce::Colour(0xff91a5ba);

constexpr float lowestHz = 20.0f, highestHz = 20000.0f;
float hzToUnit(float hz) { return std::log(hz / lowestHz) / std::log(highestHz / lowestHz); }
juce::String formatHz(double hz) {
    return hz >= 1000.0 ? juce::String(hz / 1000.0, 1) + " kHz" : juce::String(juce::roundToInt(hz)) + " Hz";
}
float energyDb(float meanSquare) { return juce::Decibels::gainToDecibels(std::sqrt(meanSquare), -100.0f); }
} // namespace

juce::File AetherMixAudioProcessorEditor::defaultPresetDatabase() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("AetherMix").getChildFile("presets.sqlite3");
}

std::optional<ParameterValues> AetherMixAudioProcessorEditor::decodeLegacyPreset(const std::string& text) {
    const auto xml = juce::parseXML(juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    if (xml == nullptr || !xml->hasTagName("PARAMETERS")) return std::nullopt;
    ParameterValues values;
    for (const auto* child : xml->getChildIterator())
        values[child->getStringAttribute("id").toStdString()] = static_cast<float>(child->getDoubleAttribute("value"));
    return values;
}

AetherMixAudioProcessorEditor::AetherMixAudioProcessorEditor(AetherMixAudioProcessor& p, juce::File presetDatabase)
    : AudioProcessorEditor(&p), audioProcessor(p), databaseFile(std::move(presetDatabase)) {
    heading.setText("AETHERMIX", juce::dontSendNotification);
    heading.setFont(juce::Font(juce::FontOptions(29.0f, juce::Font::bold)));
    heading.setColour(juce::Label::textColourId, juce::Colours::white);
    subheading.setText("v1.0  /  EQ  /  DYNAMICS  /  COLOR", juce::dontSendNotification);
    subheading.setColour(juce::Label::textColourId, muted);
    meters.setColour(juce::Label::textColourId, juce::Colours::white);
    overlap.setColour(juce::Label::textColourId, orange);
    status.setColour(juce::Label::textColourId, cyan);
    showStatus("Assistant: conservative rule-based settings (not machine learning).");
    for (auto* label : {&heading, &subheading, &meters, &overlap, &status}) addAndMakeVisible(label);

    buildControls();
    buildPresetBar();

    analyze.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1b808c));
    analyze.onClick = [this] {
        if (audioProcessor.inputRmsDb.load() > -85.0f) {
            audioProcessor.applyAssistantSuggestion();
            showStatus("Applied starter EQ and compression. Compare by ear and level-match.");
        } else {
            showStatus("No audio detected. Start playback and try again.");
        }
    };
    logButton.setTooltip("Store the current meter readings and overlap bands. No audio is saved.");
    logButton.onClick = [this] { logAnalysis(); };
    addAndMakeVisible(analyze);
    addAndMakeVisible(logButton);

    // Size last: setSize() triggers resized(), which can only lay out children that already exist.
    setResizable(true, true);
    setResizeLimits(880, 760, 1500, 1100);
    setSize(1020, 800);
    startTimerHz(15);
}

void AetherMixAudioProcessorEditor::buildControls() {
    for (const auto& spec : parameterSpecs) {
        auto slider = std::make_unique<juce::Slider>();
        slider->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
        slider->setColour(juce::Slider::rotarySliderFillColourId, cyan);
        slider->setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff34475a));
        slider->setColour(juce::Slider::thumbColourId, juce::Colours::white);
        slider->setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        slider->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider->setColour(juce::Slider::textBoxBackgroundColourId, panel);
        slider->setTitle(spec.name); // announced by screen readers
        auto label = std::make_unique<juce::Label>();
        label->setText(spec.label, juce::dontSendNotification);
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, muted);
        addAndMakeVisible(*slider);
        addAndMakeVisible(*label);
        attachments.push_back(std::make_unique<Attachment>(audioProcessor.parameters, spec.id, *slider));
        sliders.push_back(std::move(slider));
        labels.push_back(std::move(label));
    }
}

void AetherMixAudioProcessorEditor::buildPresetBar() {
    presetBox.setEditableText(true);
    presetBox.setTitle("Preset name");
    presetBox.setTextWhenNothingSelected("Type or choose a preset");
    for (juce::Component* c : std::initializer_list<juce::Component*>{&presetBox, &saveButton, &loadButton, &deleteButton})
        addAndMakeVisible(c);
    saveButton.onClick = [this] { savePreset(); };
    loadButton.onClick = [this] { loadPreset(); };
    deleteButton.onClick = [this] { confirmDeletePreset(); };
    if (databaseFile.existsAsFile()) guarded([this] { refreshPresetList(); });
}

PresetStore& AetherMixAudioProcessorEditor::store() {
    if (presetStore == nullptr) {
        if (databaseFile.getParentDirectory().createDirectory().failed())
            throw std::runtime_error("Cannot create the preset folder");
        presetStore = std::make_unique<PresetStore>(databaseFile.getFullPathName().toStdString(), decodeLegacyPreset);
    }
    return *presetStore;
}

template <typename Action>
void AetherMixAudioProcessorEditor::guarded(Action&& action) {
    try { action(); }
    catch (const std::exception& e) { showStatus(juce::String::fromUTF8(e.what())); }
}

void AetherMixAudioProcessorEditor::refreshPresetList() {
    const auto typed = presetBox.getText();
    const auto presets = store().listPresets();
    presetBox.clear(juce::dontSendNotification);
    int id = 1;
    for (const auto& preset : presets) presetBox.addItem(juce::String::fromUTF8(preset.name.c_str()), id++);
    presetBox.setText(typed, juce::dontSendNotification);
}

void AetherMixAudioProcessorEditor::savePreset() {
    guarded([this] {
        store().savePreset(presetName(), audioProcessor.currentValues());
        refreshPresetList();
        showStatus("Preset saved.");
    });
}

void AetherMixAudioProcessorEditor::loadPreset() {
    guarded([this] {
        const auto values = store().loadPreset(presetName());
        if (values) audioProcessor.applyValues(*values);
        showStatus(values ? "Preset loaded." : "Preset not found.");
    });
}

void AetherMixAudioProcessorEditor::confirmDeletePreset() {
    const auto name = presetName();
    if (name.empty()) { showStatus("Choose a preset to delete."); return; }
    const auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::WarningIcon,
        "Delete preset", "Delete \"" + juce::String::fromUTF8(name.c_str()) + "\"? This cannot be undone.", "Delete", "Cancel", this);
    // The host may close the editor while the dialog is open, so hold a weak reference.
    juce::AlertWindow::showAsync(options, [safe = juce::Component::SafePointer<AetherMixAudioProcessorEditor>(this), name](int button) {
        if (safe == nullptr || button != 1) return;
        auto& editor = *safe;
        editor.guarded([&editor, &name] {
            const bool removed = editor.store().removePreset(name);
            editor.presetBox.setText({}, juce::dontSendNotification);
            editor.refreshPresetList();
            editor.showStatus(removed ? "Preset deleted." : "Preset not found.");
        });
    });
}

void AetherMixAudioProcessorEditor::logAnalysis() {
    if (audioProcessor.inputRmsDb.load() <= -85.0f) { showStatus("No audio detected. Start playback and try again."); return; }
    guarded([this] {
        const auto previous = store().recentAnalyses(1);
        AnalysisRecord r;
        if (const auto name = presetName(); !name.empty()) r.presetName = name;
        r.inputDb = audioProcessor.inputRmsDb.load();
        r.outputDb = audioProcessor.outputRmsDb.load();
        r.lowDb = energyDb(audioProcessor.lowEnergy.load());
        r.midDb = energyDb(audioProcessor.midEnergy.load());
        r.highDb = energyDb(audioProcessor.highEnergy.load());
        for (size_t i = 0; i < masking.count; ++i)
            r.conflicts.push_back({masking.conflicts[i].centreHz, masking.conflicts[i].severity});
        const auto id = store().saveAnalysis(r);
        juce::String message = "Analysis " + juce::String(id) + " logged.";
        if (!previous.empty())
            message << " Output changed " << juce::String(r.outputDb - previous[0].outputDb, 1) << " dB since the last log.";
        showStatus(message);
    });
}

void AetherMixAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    g.setColour(panel);
    g.fillRoundedRectangle(graphPanel.toFloat(), 12.0f);
    g.fillRoundedRectangle(controlPanel.toFloat(), 12.0f);
    g.setColour(muted);
    g.setFont(13.0f);
    g.drawText("EQ RESPONSE  /  OUTPUT SPECTRUM", graphPanel.reduced(20, 7).removeFromTop(20), juce::Justification::left);
    g.drawText("DYNAMICS  /  SATURATION  /  GAIN", controlPanel.reduced(20, 7).removeFromTop(20), juce::Justification::left);
    drawGraph(g);
}

void AetherMixAudioProcessorEditor::drawGraph(juce::Graphics& g) const {
    const auto area = graphPanel.reduced(38, 0).withTrimmedTop(40).withTrimmedBottom(26).toFloat();
    const auto xFor = [&](float hz) { return area.getX() + hzToUnit(hz) * area.getWidth(); };

    g.setColour(juce::Colour(0xff263b4b));
    for (const float hz : {20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f})
        g.drawVerticalLine(static_cast<int>(xFor(hz)), area.getY(), area.getBottom());
    for (int i = -2; i <= 2; ++i)
        g.drawHorizontalLine(static_cast<int>(area.getCentreY() + static_cast<float>(i) * area.getHeight() / 6.0f), area.getX(), area.getRight());

    // Spectra run from -90 dBFS at the bottom to 0 dBFS at the top.
    const auto drawSpectrum = [&](const BandLevels& levels, juce::Colour colour) {
        juce::Path shape;
        shape.startNewSubPath(xFor(bandCentreHz(0)), area.getBottom());
        for (size_t b = 0; b < spectrumBands; ++b) {
            const float level = juce::jlimit(0.0f, 1.0f, (levels[b] + 90.0f) / 90.0f);
            shape.lineTo(juce::jmin(area.getRight(), xFor(bandCentreHz(b))), area.getBottom() - level * area.getHeight());
        }
        shape.lineTo(area.getRight(), area.getBottom());
        shape.closeSubPath();
        g.setColour(colour);
        g.fillPath(shape);
    };
    const bool hasReference = audioProcessor.referenceConnected.load();
    if (hasReference) drawSpectrum(referenceSpectrum.levels(), orange.withAlpha(0.22f));
    drawSpectrum(trackSpectrum.levels(), cyan.withAlpha(0.22f));

    for (size_t i = 0; i < masking.count; ++i) {
        const auto& c = masking.conflicts[i];
        const float left = xFor(c.centreHz / std::exp2(1.0f / 6.0f));
        const float right = juce::jmin(area.getRight(), xFor(c.centreHz * std::exp2(1.0f / 6.0f)));
        g.setColour(orange.withAlpha(0.15f + 0.35f * c.severity));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, area.getY(), right, area.getBottom()));
    }

    // Response calculated from the same filter designs the audio thread uses.
    const double rate = audioProcessor.getSampleRate() > 0.0 ? audioProcessor.getSampleRate() : 48000.0;
    const auto value = [this](const char* id) { return audioProcessor.parameters.getRawParameterValue(id)->load(); };
    const juce::dsp::IIR::Coefficients<float> low(Equaliser::lowDesign(rate, value("low"))),
                                              mid(Equaliser::midDesign(rate, value("mid"))),
                                              high(Equaliser::highDesign(rate, value("high")));
    juce::Path response;
    for (int i = 0; i <= 300; ++i) {
        const float t = static_cast<float>(i) / 300.0f;
        const double hz = juce::jmin(static_cast<double>(lowestHz * std::pow(highestHz / lowestHz, t)), rate * 0.499);
        const double gain = low.getMagnitudeForFrequency(hz, rate) * mid.getMagnitudeForFrequency(hz, rate) * high.getMagnitudeForFrequency(hz, rate);
        const float db = juce::jlimit(-20.0f, 20.0f, static_cast<float>(juce::Decibels::gainToDecibels(gain)));
        const juce::Point<float> point(area.getX() + t * area.getWidth(), area.getCentreY() - db * area.getHeight() / 40.0f);
        if (i == 0) response.startNewSubPath(point); else response.lineTo(point);
    }
    g.setColour(cyan);
    g.strokePath(response, juce::PathStrokeType(2.5f));

    g.setColour(muted);
    g.setFont(11.0f);
    const auto axis = juce::Rectangle<float>(area.getX(), area.getBottom() + 4.0f, area.getWidth(), 16.0f);
    g.drawText("20 Hz", axis, juce::Justification::left);
    g.drawText("20 kHz", axis, juce::Justification::right);
    g.setColour(orange);
    g.drawText(hasReference ? "Orange: side-chain reference" : "Connect a side-chain to compare tracks",
               graphPanel.reduced(20, 7).removeFromTop(20), juce::Justification::right);
}

void AetherMixAudioProcessorEditor::resized() {
    auto area = getLocalBounds().reduced(20, 12);

    auto header = area.removeFromTop(80);
    auto presetBar = header.removeFromRight(480).removeFromTop(34).withSizeKeepingCentre(480, 28);
    deleteButton.setBounds(presetBar.removeFromRight(70));
    loadButton.setBounds(presetBar.removeFromRight(68).withTrimmedRight(8));
    saveButton.setBounds(presetBar.removeFromRight(68).withTrimmedRight(8));
    presetBox.setBounds(presetBar.withTrimmedRight(8));
    heading.setBounds(header.removeFromTop(45).withTrimmedLeft(10));
    subheading.setBounds(header.removeFromTop(24).withTrimmedLeft(12));

    auto footer = area.removeFromBottom(90);
    auto buttons = footer.removeFromRight(180);
    analyze.setBounds(buttons.removeFromTop(36));
    buttons.removeFromTop(8);
    logButton.setBounds(buttons.removeFromTop(36));
    meters.setBounds(footer.removeFromTop(28));
    overlap.setBounds(footer.removeFromTop(28));
    status.setBounds(footer.removeFromTop(28));
    area.removeFromBottom(12);

    controlPanel = area.removeFromBottom(264);
    area.removeFromBottom(14);
    graphPanel = area;

    auto grid = controlPanel.withTrimmedTop(32).reduced(18, 0);
    constexpr int columns = 6;
    const int cellWidth = grid.getWidth() / columns;
    for (int i = 0; i < static_cast<int>(sliders.size()); ++i) {
        auto cell = juce::Rectangle<int>(grid.getX() + (i % columns) * cellWidth, grid.getY() + (i / columns) * 112, cellWidth, 108).reduced(4, 0);
        labels[static_cast<size_t>(i)]->setBounds(cell.removeFromTop(18));
        sliders[static_cast<size_t>(i)]->setBounds(cell);
    }
}

void AetherMixAudioProcessorEditor::timerCallback() {
    const double rate = audioProcessor.getSampleRate() > 0.0 ? audioProcessor.getSampleRate() : 48000.0;
    float sample = 0.0f;
    while (audioProcessor.trackSamples.pop(sample)) trackSpectrum.push(sample);
    while (audioProcessor.referenceSamples.pop(sample)) referenceSpectrum.push(sample);
    trackSpectrum.analyse(rate);
    referenceSpectrum.analyse(rate);
    const bool hasReference = audioProcessor.referenceConnected.load();
    masking = hasReference ? detectMasking(trackSpectrum.levels(), referenceSpectrum.levels()) : MaskingReport{};

    meters.setText(juce::String::formatted("IN %.1f dBFS    OUT %.1f dBFS    LOW %.1f    MID %.1f    HIGH %.1f dB",
        audioProcessor.inputRmsDb.load(), audioProcessor.outputRmsDb.load(), energyDb(audioProcessor.lowEnergy.load()),
        energyDb(audioProcessor.midEnergy.load()), energyDb(audioProcessor.highEnergy.load())), juce::dontSendNotification);

    juce::String text = hasReference ? "No strong overlap with the side-chain." : "Overlap detection: no side-chain connected.";
    if (masking.count > 0) {
        text = "Overlap with side-chain:";
        for (size_t i = 0; i < masking.count; ++i)
            text << (i ? ",  " : "  ") << formatHz(masking.conflicts[i].centreHz) << " " << juce::roundToInt(masking.conflicts[i].severity * 100.0f) << "%";
    }
    overlap.setText(text, juce::dontSendNotification);
    repaint(graphPanel);
}
