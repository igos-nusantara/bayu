// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_STATUSBAR_SUMMARY_STYLE_H_
#define BAYU_SHELL_STATUSBAR_SUMMARY_STYLE_H_

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bayu::shell {

// The pure styling logic of the tray summary card, kept out of the views so
// a test can check it without a scene: the accent blend and its parsing, the
// progress percentage and the density geometry.

// Linear blend of two packed 0xRRGGBB colors; t is the weight of "to".
inline uint32_t mixRgb(uint32_t from, uint32_t to, float t)
{
    auto channel = [](uint32_t a, uint32_t b, float weight) {
        return static_cast<uint32_t>(static_cast<int>(a)
            + (static_cast<int>(b) - static_cast<int>(a)) * weight);
    };
    return (channel((from >> 16) & 0xFFu, (to >> 16) & 0xFFu, t) << 16)
        | (channel((from >> 8) & 0xFFu, (to >> 8) & 0xFFu, t) << 8)
        | channel(from & 0xFFu, to & 0xFFu, t);
}

// Parses a "#RRGGBB" (or bare "RRGGBB") tray accent from the exporter;
// empty or malformed values yield nullopt so the theme palette applies.
inline std::optional<uint32_t> parseAccent(const std::string &accent)
{
    std::string hex = accent;
    if (!hex.empty() && hex[0] == '#')
        hex.erase(hex.begin());
    if (hex.size() != 6)
        return std::nullopt;
    for (const char c : hex)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return std::nullopt;
    return static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
}

// A progress percentage from an exporter's value: the first number in the
// text ("62", "62%", " 47.5 "), clamped to 0..100; no number yields 0.
inline double parsePercent(const std::string &text)
{
    size_t i = 0;
    while (i < text.size() && !std::isdigit(static_cast<unsigned char>(text[i]))
           && text[i] != '-' && text[i] != '+' && text[i] != '.')
        ++i;
    const size_t start = i;
    bool seenDigit = false;
    bool seenDot = false;
    while (i < text.size()) {
        const char c = text[i];
        if (std::isdigit(static_cast<unsigned char>(c)))
            seenDigit = true;
        else if ((c == '.' || c == ',') && !seenDot)
            seenDot = true;
        else
            break;
        ++i;
    }
    if (!seenDigit || i == start)
        return 0;
    std::string number = text.substr(start, i - start);
    std::replace(number.begin(), number.end(), ',', '.');
    try {
        return std::clamp(std::stod(number), 0.0, 100.0);
    } catch (const std::exception &) {
        return 0;
    }
}

// Parses a comma-separated numeric series for a metric's sparkline
// ("12.5,13.1,46.0"); malformed entries are skipped so a partial series
// still draws. Plain "." decimals are expected.
inline std::vector<double> parseSeries(const std::string &text)
{
    std::vector<double> values;
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ',' || text[i] == ' '))
            ++i;
        if (i >= text.size())
            break;
        const size_t start = i;
        bool seenDigit = false;
        bool seenDot = false;
        if (text[i] == '-' || text[i] == '+')
            ++i;
        while (i < text.size()) {
            const char c = text[i];
            if (std::isdigit(static_cast<unsigned char>(c)))
                seenDigit = true;
            else if (c == '.' && !seenDot)
                seenDot = true;
            else
                break;
            ++i;
        }
        if (seenDigit) {
            try {
                values.push_back(std::stod(text.substr(start, i - start)));
            } catch (const std::exception &) {
            }
        } else {
            // Skip the malformed run so the scan always advances.
            while (i < text.size() && text[i] != ',')
                ++i;
        }
    }
    return values;
}

// The readable ink over a solid fill: near-black on light fills, white on
// dark ones (perceived luminance, threshold 140 of 255).
inline uint32_t contrastInk(uint32_t background)
{
    const double luminance = 0.299 * double((background >> 16) & 0xFFu)
        + 0.587 * double((background >> 8) & 0xFFu)
        + 0.114 * double(background & 0xFFu);
    return luminance >= 140 ? 0x1A1A1Au : 0xFFFFFFu;
}

// Geometry variants of the summary card, chosen by the root item's
// "x-bayu-tray-density" property. An absent or unknown value keeps the
// classic geometry, so ordinary menus never change.
struct SummaryMetrics
{
    double width = 360;
    double gap = 10;
    double metricWidth = 103;
};

inline SummaryMetrics summaryMetricsFor(const std::string &density)
{
    SummaryMetrics metrics;
    if (density == "compact") {
        metrics.width = 300;
        metrics.gap = 8;
        metrics.metricWidth = 88;
    }
    return metrics;
}

} // namespace bayu::shell

#endif // BAYU_SHELL_STATUSBAR_SUMMARY_STYLE_H_