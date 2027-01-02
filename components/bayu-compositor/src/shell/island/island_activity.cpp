// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_activity.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace bayu::shell {

namespace dbus = base::dbus;

namespace {

const dbus::Variant *find(const dbus::VariantMap &map, const char *key)
{
    const auto it = map.find(key);
    return it == map.end() ? nullptr : &it->second;
}

} // namespace

bool IslandActivity::fromVariantMap(const dbus::VariantMap &map, IslandActivity &out)
{
    const dbus::Variant *id = find(map, "id");
    if (!id)
        return false;
    out.id = id->value<std::string>();
    if (out.id.empty())
        return false;

    if (const dbus::Variant *kind = find(map, "kind"))
        out.kind = kindFromString(kind->value<std::string>());
    if (const dbus::Variant *category = find(map, "category"))
        out.category = categoryFromString(category->value<std::string>());
    if (const dbus::Variant *icon = find(map, "icon"))
        out.icon = icon->value<std::string>();
    if (const dbus::Variant *artUrl = find(map, "artUrl"))
        out.artUrl = artUrl->value<std::string>();
    if (const dbus::Variant *title = find(map, "title"))
        out.title = title->value<std::string>();
    if (const dbus::Variant *subtitle = find(map, "subtitle"))
        out.subtitle = subtitle->value<std::string>();
    if (const dbus::Variant *progress = find(map, "progress")) {
        // A double or a whole number both read.
        if (const auto percent = progress->get<double>())
            out.progress = clampPercent(*percent);
        else if (const auto whole = progress->get<int32_t>())
            out.progress = clampPercent(double(*whole));
    }
    // The scrubber's position and length, in seconds; a double or a whole
    // number both read, negatives fall back to 0 (unknown).
    if (const dbus::Variant *position = find(map, "position")) {
        if (const auto seconds = position->get<double>())
            out.position = std::max(*seconds, 0.0);
        else if (const auto whole = position->get<int32_t>())
            out.position = std::max(double(*whole), 0.0);
    }
    if (const dbus::Variant *length = find(map, "length")) {
        if (const auto seconds = length->get<double>())
            out.length = std::max(*seconds, 0.0);
        else if (const auto whole = length->get<int32_t>())
            out.length = std::max(double(*whole), 0.0);
    }
    if (const dbus::Variant *accent = find(map, "accent"))
        out.accent = parseAccent(accent->value<std::string>());
    if (const dbus::Variant *density = find(map, "density"))
        out.compact = density->value<std::string>() == "compact";

    out.actions.clear();
    if (const dbus::Variant *actions = find(map, "actions")) {
        if (const auto list = actions->get<std::vector<std::tuple<std::string, std::string, std::string>>>()) {
            for (const auto &[label, icon, actionId] : *list) {
                if (out.actions.size() >= kMaxActions)
                    break;
                out.actions.push_back(Action{label, icon, actionId});
            }
        }
    }
    return true;
}

dbus::VariantMap IslandActivity::toVariantMap() const
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(id);
    map["kind"] = dbus::Variant(kind == Kind::Progress ? "progress" : kind == Kind::Toggle ? "toggle" : "status");
    map["category"] = dbus::Variant(categoryToString(category));
    map["icon"] = dbus::Variant(icon);
    map["artUrl"] = dbus::Variant(artUrl);
    map["title"] = dbus::Variant(title);
    map["subtitle"] = dbus::Variant(subtitle);
    map["progress"] = dbus::Variant(progress);
    map["position"] = dbus::Variant(position);
    map["length"] = dbus::Variant(length);
    if (accent) {
        char hex[8];
        std::snprintf(hex, sizeof hex, "#%06X", *accent);
        map["accent"] = dbus::Variant(std::string(hex));
    }
    map["density"] = dbus::Variant(compact ? "compact" : "comfortable");
    std::vector<std::tuple<std::string, std::string, std::string>> tuples;
    tuples.reserve(kMaxActions);
    for (const Action &action : this->actions) {
        if (tuples.size() >= kMaxActions)
            break;
        tuples.emplace_back(action.label, action.icon, action.id);
    }
    map["actions"] = dbus::Variant(tuples);
    return map;
}

IslandActivity::Kind IslandActivity::kindFromString(const std::string &kind)
{
    if (kind == "progress")
        return Kind::Progress;
    if (kind == "toggle")
        return Kind::Toggle;
    return Kind::Status;
}

IslandActivity::Category IslandActivity::categoryFromString(const std::string &category)
{
    // Kebab-case and camelCase both read, as the D-Bus payloads vary.
    if (category == "critical-alert" || category == "criticalAlert")
        return Category::CriticalAlert;
    if (category == "transient-hud" || category == "transientHud")
        return Category::TransientHUD;
    if (category == "active-call-recording" || category == "activeCallRecording")
        return Category::ActiveCallRecording;
    if (category == "live-progress" || category == "liveProgress")
        return Category::LiveProgress;
    if (category == "media")
        return Category::Media;
    return Category::Idle;
}

const char *IslandActivity::categoryToString(IslandActivity::Category category)
{
    switch (category) {
    case Category::CriticalAlert:
        return "critical-alert";
    case Category::TransientHUD:
        return "transient-hud";
    case Category::ActiveCallRecording:
        return "active-call-recording";
    case Category::LiveProgress:
        return "live-progress";
    case Category::Media:
        return "media";
    case Category::Idle:
        break;
    }
    return "idle";
}

std::optional<uint32_t> IslandActivity::parseAccent(const std::string &accent)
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

double IslandActivity::clampPercent(double percent)
{
    return std::clamp(percent, 0.0, 100.0);
}

} // namespace bayu::shell