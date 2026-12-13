#pragma once
#include <array>
#include <string_view>

// Single definition of every automatable parameter. The processor layout, the editor
// and the preset database all read this table, so ranges cannot drift apart.
struct ParameterSpec {
    const char* id;
    const char* name;
    const char* label;
    float minimum, maximum, initial, step;
};

inline constexpr std::array<ParameterSpec, 11> parameterSpecs {{
    {"input",     "Input Gain dB",           "INPUT",     -24.0f,  24.0f,   0.0f, 0.1f},
    {"output",    "Output Gain dB",          "OUTPUT",    -24.0f,  24.0f,   0.0f, 0.1f},
    {"low",       "Low Shelf dB",            "LOW",       -18.0f,  18.0f,   0.0f, 0.1f},
    {"mid",       "Mid Bell dB",             "MID",       -18.0f,  18.0f,   0.0f, 0.1f},
    {"high",      "High Shelf dB",           "HIGH",      -18.0f,  18.0f,   0.0f, 0.1f},
    {"threshold", "Compressor Threshold dB", "THRESHOLD", -48.0f,   0.0f, -18.0f, 0.1f},
    {"ratio",     "Compressor Ratio",        "RATIO",       1.0f,  12.0f,   3.0f, 0.1f},
    {"attack",    "Attack ms",               "ATTACK",      1.0f, 100.0f,  15.0f, 0.1f},
    {"release",   "Release ms",              "RELEASE",    10.0f, 500.0f, 120.0f, 0.1f},
    {"drive",     "Saturation Drive",        "DRIVE",       0.0f,   1.0f,   0.0f, 0.01f},
    {"mix",       "Wet Mix Percent",         "WET MIX",     0.0f, 100.0f, 100.0f, 1.0f},
}};

constexpr const ParameterSpec* findParameter(std::string_view id) {
    for (const auto& spec : parameterSpecs)
        if (id == spec.id) return &spec;
    return nullptr;
}
