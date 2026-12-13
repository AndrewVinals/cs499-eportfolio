#include "PluginEditor.h"
#include <cmath>

namespace {
const auto bg = juce::Colour(0xff0d121b);
const auto panel = juce::Colour(0xff182331);
const auto cyan = juce::Colour(0xff52d5da);
const auto orange = juce::Colour(0xffffad65);
const auto muted = juce::Colour(0xff91a5ba);
}

AetherMixAudioProcessorEditor::AetherMixAudioProcessorEditor(AetherMixAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p) {
    setSize(1020, 690);
    setResizable(true, true);
    setResizeLimits(880, 610, 1500, 960);
    heading.setText("AETHERMIX", juce::dontSendNotification);
    heading.setFont(juce::Font(juce::FontOptions(29.0f, juce::Font::bold)));
    heading.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(heading);
    subheading.setText("v0.2  /  EQ  /  DYNAMICS  /  COLOR", juce::dontSendNotification);
    subheading.setColour(juce::Label::textColourId, muted);
    addAndMakeVisible(subheading);
    const std::pair<const char*, const char*> controls[] = {
        {"input", "INPUT"}, {"output", "OUTPUT"}, {"low", "LOW"}, {"mid", "MID"}, {"high", "HIGH"},
        {"threshold", "THRESHOLD"}, {"ratio", "RATIO"}, {"attack", "ATTACK"}, {"release", "RELEASE"},
        {"drive", "DRIVE"}, {"mix", "WET MIX"}
    };
    for (auto [id, name] : controls) {
        auto slider = std::make_unique<juce::Slider>();
        slider->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
        slider->setColour(juce::Slider::rotarySliderFillColourId, cyan);
        slider->setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff34475a));
        slider->setColour(juce::Slider::thumbColourId, juce::Colours::white);
        slider->setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        slider->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider->setColour(juce::Slider::textBoxBackgroundColourId, panel);
        auto label = std::make_unique<juce::Label>();
        label->setText(name, juce::dontSendNotification);
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, muted);
        addAndMakeVisible(*slider);
        addAndMakeVisible(*label);
        attachments.push_back(std::make_unique<Attachment>(processor.parameters, id, *slider));
        sliders.push_back(std::move(slider));
        labels.push_back(std::move(label));
    }
    meters.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(meters);
    recommendation.setColour(juce::Label::textColourId, cyan);
    recommendation.setText("Assistant v0.2: conservative rule-based settings (not machine learning).", juce::dontSendNotification);
    recommendation.setFont(juce::Font(juce::FontOptions(13.0f)));
    addAndMakeVisible(recommendation);
    analyze.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1b808c));
    analyze.onClick = [this] {
        if (processor.inputRmsDb.load() > -85.0f) {
            processor.applyAssistantSuggestion();
            recommendation.setText("Applied starter EQ and compression. Compare by ear and level-match.", juce::dontSendNotification);
        } else {
            recommendation.setText("No audio detected. Start playback and try again.", juce::dontSendNotification);
        }
    };
    addAndMakeVisible(analyze);
    presetName.setText("Default");
    addAndMakeVisible(presetName);
    addAndMakeVisible(savePreset); addAndMakeVisible(loadPreset); addAndMakeVisible(deletePreset);
    savePreset.onClick = [this] { presetAction(0); };
    loadPreset.onClick = [this] { presetAction(1); };
    deletePreset.onClick = [this] { presetAction(2); };
    startTimerHz(15);
}

void AetherMixAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    const float w = static_cast<float>(getWidth());
    const float h = static_cast<float>(getHeight());
    g.setColour(panel);
    g.fillRoundedRectangle(20.0f, 108.0f, w - 40.0f, h * 0.40f, 12.0f);
    g.fillRoundedRectangle(20.0f, h * 0.40f + 124.0f, w - 40.0f, h * 0.35f, 12.0f);
    g.setColour(muted);
    g.setFont(13.0f);
    g.drawText("EQUALIZER  /  RESPONSE PREVIEW", 40, 115, 450, 20, juce::Justification::left);
    g.drawText("DYNAMICS  /  SATURATION  /  GAIN", 40, static_cast<int>(h * 0.40f + 130), 450, 20, juce::Justification::left);
    // This is a parameter-response preview, not an FFT or measured transfer function.
    auto area = juce::Rectangle<float>(58.0f, 150.0f, w - 116.0f, h * 0.40f - 62.0f);
    g.setColour(juce::Colour(0xff263b4b));
    for (int i = 0; i <= 8; ++i) {
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / 8.0f;
        g.drawVerticalLine(static_cast<int>(x), area.getY(), area.getBottom());
    }
    for (int i = -2; i <= 2; ++i) {
        const float y = area.getCentreY() + i * area.getHeight() / 6.0f;
        g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());
    }
    const auto value = [this](const char* id) { return processor.parameters.getRawParameterValue(id)->load(); };
    const float low = value("low"), mid = value("mid"), high = value("high");
    juce::Path response;
    for (int i = 0; i <= 300; ++i) {
        const float t = static_cast<float>(i) / 300.0f;
        const float logHz = std::log(20.0f) + t * std::log(1000.0f);
        const float hz = std::exp(logHz);
        const float lo = low / (1.0f + std::pow(hz / 150.0f, 2.0f));
        const float md = mid * std::exp(-0.5f * std::pow(std::log(hz / 1100.0f) / 0.7f, 2.0f));
        const float hi = high / (1.0f + std::pow(5500.0f / hz, 2.0f));
        const float x = area.getX() + t * area.getWidth();
        const float y = area.getCentreY() - juce::jlimit(-18.0f, 18.0f, lo + md + hi) * area.getHeight() / 40.0f;
        if (i == 0) response.startNewSubPath(x, y); else response.lineTo(x, y);
    }
    g.setColour(cyan);
    g.strokePath(response, juce::PathStrokeType(2.5f));
    g.setColour(muted);
    g.setFont(11.0f);
    g.drawText("20 Hz", static_cast<int>(area.getX()), static_cast<int>(area.getBottom()) + 3, 65, 16, juce::Justification::left);
    g.drawText("20 kHz", static_cast<int>(area.getRight()) - 65, static_cast<int>(area.getBottom()) + 3, 65, 16, juce::Justification::right);
    g.setColour(orange);
    g.drawText("Preview only • fixed EQ frequencies", static_cast<int>(area.getRight()) - 250, 115, 245, 20, juce::Justification::right);
}

void AetherMixAudioProcessorEditor::resized() {
    const int w = getWidth(), h = getHeight();
    heading.setBounds(30, 13, 360, 45);
    subheading.setBounds(32, 61, 440, 24);
    presetName.setBounds(w - 440, 18, 140, 26);
    savePreset.setBounds(w - 292, 18, 120, 26);
    loadPreset.setBounds(w - 164, 18, 60, 26);
    deletePreset.setBounds(w - 96, 18, 66, 26);
    const int top = static_cast<int>(h * 0.40f + 154);
    const int available = juce::jmax(1, w - 76);
    const int cols = 6;
    const int cell = available / cols;
    for (int i = 0; i < static_cast<int>(sliders.size()); ++i) {
        const int row = i / cols;
        const int col = i % cols;
        const int x = 38 + col * cell;
        const int y = top + row * 104;
        labels[static_cast<size_t>(i)]->setBounds(x, y, cell - 8, 18);
        sliders[static_cast<size_t>(i)]->setBounds(x + 3, y + 17, cell - 14, 84);
    }
    meters.setBounds(32, h - 92, 510, 26);
    recommendation.setBounds(32, h - 56, w - 60, 25);
    analyze.setBounds(w - 212, h - 96, 180, 35);
}

void AetherMixAudioProcessorEditor::timerCallback() {
    meters.setText(juce::String::formatted("INPUT  %.1f dBFS     OUTPUT  %.1f dBFS", processor.inputRmsDb.load(), processor.outputRmsDb.load()), juce::dontSendNotification);
    repaint();
}

void AetherMixAudioProcessorEditor::presetAction(int action) {
    try {
        auto folder = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("AetherMix");
        if (folder.createDirectory().failed()) throw std::runtime_error("Cannot create preset directory");
        PresetDatabase db(folder.getChildFile("presets.sqlite3").getFullPathName().toStdString());
        auto name = presetName.getText().trim().toStdString();
        juce::String message;
        if (action == 0) {
            auto xml = processor.parameters.copyState().createXml();
            if (!xml) throw std::runtime_error("Cannot serialize preset");
            db.save(name, xml->toString().toStdString()); message = "Preset saved.";
        } else if (action == 1) {
            auto state = db.load(name);
            if (!state) throw std::runtime_error("Preset not found");
            auto xml = juce::parseXML(juce::String::fromUTF8(state->data(), static_cast<int>(state->size())));
            if (!xml || !xml->hasTagName(processor.parameters.state.getType())) throw std::runtime_error("Invalid preset state");
            processor.parameters.replaceState(juce::ValueTree::fromXml(*xml)); message = "Preset loaded.";
        } else { message = db.remove(name) ? "Preset deleted." : "Preset not found."; }
        recommendation.setText(message, juce::dontSendNotification);
    } catch (const std::exception& ex) {
        recommendation.setText(juce::String::fromUTF8(ex.what()), juce::dontSendNotification);
    }
}
