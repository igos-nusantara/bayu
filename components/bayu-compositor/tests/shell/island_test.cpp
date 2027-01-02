// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/island/island_activity.h"
#include "shell/island/island_calendar.h"
#include "shell/island/island_spring.h"
#include "shell/island/island_painters.h"
#include "shell/island/island_style.h"
#include "shell/island/island_theme.h"
#include "shell/island/island_view.h"
#include "ui/application.h"
#include "ui/event.h"
#include "ui/keys.h"
#include "ui/test_input.h"
#include "ui/view.h"
#include "ui/window.h"

#include <algorithm>
#include <functional>
#include <string_view>

#include <gtest/gtest.h>

namespace {

using namespace bayu::shell;
namespace dbus = bayu::base::dbus;
namespace ui = bayu::ui;
using bayu::ui::PointF;
using bayu::ui::PointerEvent;

// --- IslandSpring ---

TEST(IslandSpringTest, settlesAtTheTargetFromAnyStartOffset)
{
    for (double start : {0.0, 120.0, -40.0, 360.0}) {
        IslandSpring spring(start);
        spring.setTarget(300.0);
        int steps = 0;
        while (!spring.atRest() && steps < 10000) {
            spring.step(1.0 / 60.0);
            ++steps;
        }
        EXPECT_TRUE(spring.atRest()) << "from " << start;
        EXPECT_DOUBLE_EQ(spring.position(), 300.0);
    }
}

TEST(IslandSpringTest, isFrameRateIndependent)
{
    // The same rest position at 30, 60 and 144 Hz.
    for (double hz : {30.0, 60.0, 144.0}) {
        IslandSpring spring(0.0);
        spring.setTarget(200.0);
        const double dt = 1.0 / hz;
        int steps = 0;
        while (!spring.atRest() && steps < 20000) {
            spring.step(dt);
            ++steps;
        }
        EXPECT_TRUE(spring.atRest()) << "at " << hz << " Hz";
        EXPECT_DOUBLE_EQ(spring.position(), 200.0);
    }
}

TEST(IslandSpringTest, aDroppedFrameClamps)
{
    IslandSpring spring(0.0);
    spring.setTarget(100.0);
    spring.step(10.0); // a stalled loop: one huge step
    EXPECT_TRUE(std::isfinite(spring.position()));
    EXPECT_TRUE(std::isfinite(spring.velocity()));
    EXPECT_LE(std::abs(spring.position() - 100.0), 100.0);
}

TEST(IslandSpringTest, retargetsMidFlight)
{
    IslandSpring spring(0.0);
    spring.setTarget(100.0);
    spring.step(1.0 / 60.0);
    spring.setTarget(50.0);
    int steps = 0;
    while (!spring.atRest() && steps < 10000) {
        spring.step(1.0 / 60.0);
        ++steps;
    }
    EXPECT_DOUBLE_EQ(spring.position(), 50.0);
}

TEST(IslandSpringTest, snapsWithoutAnimating)
{
    IslandSpring spring(0.0);
    spring.snap(42.0);
    EXPECT_TRUE(spring.atRest());
    EXPECT_DOUBLE_EQ(spring.position(), 42.0);
    EXPECT_DOUBLE_EQ(spring.velocity(), 0.0);
}

TEST(IslandSpringTest, theElasticGapKickSettlesAtTheRestGap)
{
    // The exact sequence IslandGap::kick uses: snap to the kicked position,
    // retarget to the rest gap, step until at rest. Both kick directions —
    // compressed (a task joins) and stretched (a task leaves) — settle at
    // the elastic rest gap.
    for (double from : {IslandMetrics::kElasticGap * 0.5, IslandMetrics::kElasticGap * 1.5}) {
        IslandSpring gap(IslandMetrics::kElasticGap);
        gap.snap(from);
        gap.setTarget(IslandMetrics::kElasticGap);
        EXPECT_FALSE(gap.atRest());
        int steps = 0;
        while (!gap.atRest() && steps < 10000) {
            gap.step(1.0 / 60.0);
            ++steps;
        }
        EXPECT_TRUE(gap.atRest()) << "from " << from;
        EXPECT_DOUBLE_EQ(gap.position(), IslandMetrics::kElasticGap);
        // The kick animates rather than snapping: it takes several frames.
        EXPECT_GT(steps, 5);
    }
}

// --- IslandActivity ---

TEST(IslandActivityTest, parsesAValidMap)
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(std::string("android-launch"));
    map["kind"] = dbus::Variant(std::string("progress"));
    map["title"] = dbus::Variant(std::string("Starting Chrome"));
    map["progress"] = dbus::Variant(62.0);
    map["accent"] = dbus::Variant(std::string("#3584E4"));
    map["density"] = dbus::Variant(std::string("compact"));

    IslandActivity activity;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.id, "android-launch");
    EXPECT_EQ(activity.kind, IslandActivity::Kind::Progress);
    EXPECT_EQ(activity.title, "Starting Chrome");
    EXPECT_DOUBLE_EQ(activity.progress, 62.0);
    EXPECT_EQ(activity.accent.value_or(0), 0x3584E4u);
    EXPECT_TRUE(activity.compact);
}

TEST(IslandActivityTest, needsAnId)
{
    dbus::VariantMap map;
    map["title"] = dbus::Variant(std::string("No id"));
    IslandActivity activity;
    EXPECT_FALSE(IslandActivity::fromVariantMap(map, activity));
}

TEST(IslandActivityTest, clampsProgress)
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(std::string("x"));
    map["progress"] = dbus::Variant(140.0);
    IslandActivity activity;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_DOUBLE_EQ(activity.progress, 100.0);

    map["progress"] = dbus::Variant(-20.0);
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_DOUBLE_EQ(activity.progress, 0.0);
}

TEST(IslandActivityTest, fallsBackOnMalformedValues)
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(std::string("x"));
    map["kind"] = dbus::Variant(std::string("nonsense"));
    map["accent"] = dbus::Variant(std::string("not-a-color"));
    map["density"] = dbus::Variant(std::string("wide"));
    IslandActivity activity;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.kind, IslandActivity::Kind::Status);
    EXPECT_FALSE(activity.accent.has_value());
    EXPECT_FALSE(activity.compact);
}

TEST(IslandActivityTest, capsActions)
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(std::string("x"));
    std::vector<std::tuple<std::string, std::string, std::string>> actions;
    for (int i = 0; i < 6; ++i)
        actions.emplace_back("Action " + std::to_string(i), "", "a" + std::to_string(i));
    map["actions"] = dbus::Variant(actions);
    IslandActivity activity;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.actions.size(), IslandActivity::kMaxActions);
}

TEST(IslandActivityTest, roundTripsThroughTheMap)
{
    IslandActivity activity;
    activity.id = "download";
    activity.kind = IslandActivity::Kind::Progress;
    activity.title = "Downloading";
    activity.subtitle = "Android images";
    activity.progress = 62.0;
    activity.accent = 0x3584E4u;
    activity.compact = true;
    activity.actions.push_back({"Open", "", "open"});

    const dbus::VariantMap map = activity.toVariantMap();
    IslandActivity parsed;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, parsed));
    EXPECT_EQ(parsed.id, activity.id);
    EXPECT_EQ(parsed.kind, activity.kind);
    EXPECT_EQ(parsed.title, activity.title);
    EXPECT_EQ(parsed.subtitle, activity.subtitle);
    EXPECT_DOUBLE_EQ(parsed.progress, activity.progress);
    EXPECT_EQ(parsed.accent.value_or(0), activity.accent.value_or(0));
    EXPECT_EQ(parsed.compact, activity.compact);
    ASSERT_EQ(parsed.actions.size(), 1u);
    EXPECT_EQ(parsed.actions[0].label, "Open");
    EXPECT_EQ(parsed.actions[0].id, "open");
}

TEST(IslandActivityTest, parsesCategory)
{
    dbus::VariantMap map;
    map["id"] = dbus::Variant(std::string("x"));
    map["category"] = dbus::Variant(std::string("critical-alert"));
    IslandActivity activity;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.category, IslandActivity::Category::CriticalAlert);

    // camelCase also reads.
    map["category"] = dbus::Variant(std::string("transientHud"));
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.category, IslandActivity::Category::TransientHUD);

    // An unknown category falls back to Idle.
    map["category"] = dbus::Variant(std::string("nonsense"));
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, activity));
    EXPECT_EQ(activity.category, IslandActivity::Category::Idle);
}

TEST(IslandActivityTest, roundTripsTheCategory)
{
    for (IslandActivity::Category category :
         {IslandActivity::Category::CriticalAlert, IslandActivity::Category::TransientHUD,
          IslandActivity::Category::ActiveCallRecording, IslandActivity::Category::LiveProgress,
          IslandActivity::Category::Media, IslandActivity::Category::Idle}) {
        IslandActivity activity;
        activity.id = "x";
        activity.category = category;
        const dbus::VariantMap map = activity.toVariantMap();
        IslandActivity parsed;
        ASSERT_TRUE(IslandActivity::fromVariantMap(map, parsed));
        EXPECT_EQ(parsed.category, category);
    }
}

TEST(IslandActivityTest, wantsFrameCallbackDefaultsOff)
{
    IslandActivity activity;
    EXPECT_FALSE(activity.wants_frame_callback());
    activity.wantsFrames = true;
    EXPECT_TRUE(activity.wants_frame_callback());
}

TEST(IslandActivityTest, roundTripsPositionAndLength)
{
    IslandActivity activity;
    activity.id = "media";
    activity.category = IslandActivity::Category::Media;
    activity.kind = IslandActivity::Kind::Progress;
    activity.position = 61.5;
    activity.length = 245.25;

    const dbus::VariantMap map = activity.toVariantMap();
    IslandActivity parsed;
    ASSERT_TRUE(IslandActivity::fromVariantMap(map, parsed));
    EXPECT_DOUBLE_EQ(parsed.position, 61.5);
    EXPECT_DOUBLE_EQ(parsed.length, 245.25);

    // Whole numbers read too, and negatives fall back to 0 (unknown).
    dbus::VariantMap whole;
    whole["id"] = dbus::Variant(std::string("media"));
    whole["position"] = dbus::Variant(int32_t{90});
    whole["length"] = dbus::Variant(int32_t{-5});
    IslandActivity fromWhole;
    ASSERT_TRUE(IslandActivity::fromVariantMap(whole, fromWhole));
    EXPECT_DOUBLE_EQ(fromWhole.position, 90.0);
    EXPECT_DOUBLE_EQ(fromWhole.length, 0.0);
}

// --- island_style ---

TEST(IslandStyleTest, expandedHeightGrowsWithContent)
{
    IslandActivity status;
    status.title = "Recording";
    IslandActivity busy = status;
    busy.kind = IslandActivity::Kind::Progress;
    busy.subtitle = "Downloading";
    busy.actions.push_back({"Open", "", "open"});

    const double plain = islandExpandedHeight(status);
    const double rich = islandExpandedHeight(busy);
    EXPECT_LT(plain, rich);
    EXPECT_GT(rich - plain, IslandMetrics::kRowSpacing);
}

TEST(IslandStyleTest, geometryForTheTwoStates)
{
    IslandActivity activity;
    activity.title = "Hello";
    const IslandGeometry pill = islandGeometryFor(activity, false, 80.0);
    EXPECT_DOUBLE_EQ(pill.height, IslandMetrics::kCollapsedHeight);
    EXPECT_GT(pill.height, IslandMetrics::kDockPanelHeight);
    EXPECT_LE(pill.height, IslandMetrics::kDockPanelHeight + 6.0);
    EXPECT_DOUBLE_EQ(pill.radius, IslandMetrics::kCollapsedBottomRadius);

    const IslandGeometry card = islandGeometryFor(activity, true, 80.0);
    EXPECT_DOUBLE_EQ(card.width, IslandMetrics::kExpandedWidth);
    EXPECT_DOUBLE_EQ(card.radius, IslandMetrics::kExpandedBottomRadius);
    EXPECT_DOUBLE_EQ(card.height, islandExpandedHeight(activity));
}

TEST(IslandStyleTest, compactNarrowsTheCard)
{
    IslandActivity activity;
    activity.compact = true;
    const IslandGeometry card = islandGeometryFor(activity, true, 80.0);
    EXPECT_DOUBLE_EQ(card.width, IslandMetrics::kCompactWidth);
    EXPECT_LT(card.width, IslandMetrics::kExpandedWidth);
}

TEST(IslandStyleTest, contrastInk)
{
    EXPECT_EQ(islandContrastInk(0xFFFFFFu), 0x1A1A1Au); // light fill: dark ink
    EXPECT_EQ(islandContrastInk(0x1A1A1Au), 0xFFFFFFu); // dark fill: white ink
}

TEST(IslandStyleTest, mediaCardIsTheFixedThreeColumnHeight)
{
    IslandActivity media;
    media.id = "media";
    media.category = IslandActivity::Category::Media;
    media.actions.push_back({"⏮", "", "media-previous"});
    media.actions.push_back({"▶", "", "media-play"});
    media.actions.push_back({"⏭", "", "media-next"});

    // single.media: 440 px wide, 133 px tall (padding 15/18, header 52,
    // gap 11, scrubber 5 + gap 7 + control row 28), 26/28/26 controls and
    // 18 px bottom corners.
    EXPECT_DOUBLE_EQ(islandExpandedHeight(media), IslandMetrics::kExpandedHeight);
    EXPECT_EQ(IslandMetrics::kExpandedHeight, 133.0);
    EXPECT_EQ(IslandMetrics::kExpandedWidth, 440.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardPadH, 18.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardPadV, 15.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardGap, 11.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardArt, 52.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardClose, 20.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaCardProgressHeight, 5.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaActionHeight, 28.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaActionSmall, 26.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kMediaActionGap, 6.0);
    const IslandGeometry card = islandGeometryFor(media, true, 80.0);
    EXPECT_DOUBLE_EQ(card.radius, 18.0);
    // The media-only card keeps the >= 2.2x band above; two task rows add the
    // 11 px shell gap + 34 + 6 + 34 px, capped by kExpandedMaxHeight.
    EXPECT_DOUBLE_EQ(islandExpandedMediaHeight(1), 178.0);
    EXPECT_DOUBLE_EQ(islandExpandedMediaHeight(2), 218.0);
    EXPECT_LE(islandExpandedMediaHeight(2), IslandMetrics::kExpandedMaxHeight);
}

TEST(IslandStyleTest, expandedMediaStacksCompactTaskRowsWithinCap)
{
    // Media + active tasks grows by one compact row per task, capped cleanly.
    const double one = islandExpandedMediaHeight(1);
    const double two = islandExpandedMediaHeight(2);
    EXPECT_GT(one, IslandMetrics::kExpandedHeight);
    EXPECT_GT(two, one);
    EXPECT_LE(two, IslandMetrics::kExpandedMaxHeight);
}

TEST(IslandStyleTest, formatTime)
{
    // Zero-padded minutes for tabular numerals; hours not padded.
    EXPECT_EQ(islandFormatTime(0), "00:00");
    EXPECT_EQ(islandFormatTime(83), "01:23");
    EXPECT_EQ(islandFormatTime(3723), "1:02:03");
    // Negatives clamp to zero; the seconds round.
    EXPECT_EQ(islandFormatTime(-5), "00:00");
    EXPECT_EQ(islandFormatTime(59.6), "01:00");
}

TEST(IslandStyleTest, clockChipText)
{
    // The clock title's double space becomes a middle dot separator.
    EXPECT_EQ(islandClockChipText("Rab 30 Des  12:41"), "Rab 30 Des · 12:41");
    EXPECT_EQ(islandClockChipText("Rab 30 Des 12:41"), "Rab 30 Des · 12:41");
    EXPECT_EQ(islandClockChipText("  12:41  "), "12:41");
    EXPECT_EQ(islandClockChipText("Rab"), "Rab");
    EXPECT_EQ(islandClockChipText(""), "");
}

// --- islandArbitrate (Rule of 2 + Overflow) ---
//
// The slots hold pointers into the input vector, so each test keeps its
// activities in a named vector that outlives the slots (as the Island's
// registry member does).

TEST(IslandArbitrateTest, emptySetHasNoSlots)
{
    const std::vector<IslandActivity> none;
    const IslandSlots slots = islandArbitrate(none);
    EXPECT_EQ(slots.primary, nullptr);
    EXPECT_EQ(slots.secondary, nullptr);
    EXPECT_EQ(slots.privacy, nullptr);
    EXPECT_TRUE(slots.overflow.empty());
    EXPECT_EQ(slots.visibleCount(), 0);
}

TEST(IslandArbitrateTest, oneActivityIsThePrimary)
{
    IslandActivity a;
    a.id = "media";
    a.priority = 35;
    const std::vector<IslandActivity> activities{a};
    const IslandSlots slots = islandArbitrate(activities);
    ASSERT_NE(slots.primary, nullptr);
    EXPECT_EQ(slots.primary->id, "media");
    EXPECT_EQ(slots.secondary, nullptr);
    EXPECT_TRUE(slots.overflow.empty());
    EXPECT_EQ(slots.visibleCount(), 1);
}

TEST(IslandArbitrateTest, twoActivitiesArePrimaryAndSecondary)
{
    IslandActivity media, timer;
    media.id = "media";
    media.priority = 35;
    timer.id = "timer";
    timer.priority = 20;
    const std::vector<IslandActivity> activities{media, timer};
    const IslandSlots slots = islandArbitrate(activities);
    EXPECT_EQ(slots.primary->id, "media");
    EXPECT_EQ(slots.secondary->id, "timer");
    EXPECT_TRUE(slots.overflow.empty());
    EXPECT_EQ(slots.visibleCount(), 2);
}

TEST(IslandArbitrateTest, threeActivitiesAddOneOverflow)
{
    IslandActivity a, b, c;
    a.id = "a";
    a.priority = 30;
    b.id = "b";
    b.priority = 20;
    c.id = "c";
    c.priority = 10;
    const std::vector<IslandActivity> activities{a, b, c};
    const IslandSlots slots = islandArbitrate(activities);
    EXPECT_EQ(slots.primary->id, "a");
    EXPECT_EQ(slots.secondary->id, "b");
    ASSERT_EQ(slots.overflow.size(), 1u);
    EXPECT_EQ(slots.overflow[0]->id, "c");
    EXPECT_EQ(slots.visibleCount(), 3);
}

TEST(IslandArbitrateTest, fiveActivitiesAggregateThreeOverflow)
{
    std::vector<IslandActivity> activities;
    for (int i = 0; i < 5; ++i) {
        IslandActivity a;
        a.id = "a" + std::to_string(i);
        a.priority = 50 - i * 10;
        activities.push_back(std::move(a));
    }
    const IslandSlots slots = islandArbitrate(activities);
    EXPECT_EQ(slots.primary->id, "a0");
    EXPECT_EQ(slots.secondary->id, "a1");
    ASSERT_EQ(slots.overflow.size(), 3u);
    // The bar shows the pill, the bubble and the overflow cluster.
    EXPECT_EQ(slots.visibleCount(), 3);
}

TEST(IslandArbitrateTest, highestPriorityWinsRegardlessOfOrder)
{
    IslandActivity low, high;
    low.id = "low";
    low.priority = 10;
    high.id = "high";
    high.priority = 90;
    const std::vector<IslandActivity> activities{low, high};
    const IslandSlots slots = islandArbitrate(activities);
    EXPECT_EQ(slots.primary->id, "high");
    EXPECT_EQ(slots.secondary->id, "low");
}

TEST(IslandArbitrateTest, privacyTakesTheMicroDotSlot)
{
    IslandActivity media, privacy, battery;
    media.id = "media";
    media.priority = 35;
    privacy.id = "privacy-camera";
    privacy.priority = 25;
    battery.id = "battery";
    battery.priority = 15;
    const std::vector<IslandActivity> activities{media, privacy, battery};
    const IslandSlots slots = islandArbitrate(activities);
    ASSERT_NE(slots.privacy, nullptr);
    EXPECT_EQ(slots.privacy->id, "privacy-camera");
    // The privacy indicator does not take the primary or secondary slots.
    EXPECT_EQ(slots.primary->id, "media");
    EXPECT_EQ(slots.secondary->id, "battery");
    EXPECT_TRUE(slots.overflow.empty());
}

// --- islandDrawerGeometry ---

TEST(IslandStyleTest, drawerGeometryScalesWithOverflow)
{
    std::vector<IslandActivity> acts(3);
    IslandSlots slots;
    for (int i = 0; i < 3; ++i)
        slots.overflow.push_back(&acts[i]);
    const IslandGeometry geo = islandDrawerGeometry(slots);
    EXPECT_DOUBLE_EQ(geo.width, IslandMetrics::kDrawerWidth);
    // 13/15 inner padding, 20 px header, 8 px gap, then three 40 px rows
    // 8 px apart; the bottom corners are the spec's 18 px.
    EXPECT_DOUBLE_EQ(geo.height, 2 * kDrawerPadV + kDrawerHeaderHeight + kDrawerRowGap
                                        + 3 * kDrawerRowHeight + 2 * kDrawerRowGap);
    EXPECT_DOUBLE_EQ(geo.radius, 18.0);
    // Narrow displays cap the width at 94 vw.
    EXPECT_DOUBLE_EQ(islandDrawerGeometry(slots, 300.0).width, 282.0);
    EXPECT_DOUBLE_EQ(islandDrawerGeometry(slots, 1440.0).width, 360.0);
}

TEST(IslandStyleTest, drawerHasAMinimumHeight)
{
    const IslandSlots slots; // no activities: the empty-state line shows
    const IslandGeometry geo = islandDrawerGeometry(slots);
    EXPECT_DOUBLE_EQ(geo.height, 2 * kDrawerPadV + kDrawerHeaderHeight + kDrawerRowGap
                                        + kDrawerEmptyHeight);
    EXPECT_GE(geo.height, 80.0);
    EXPECT_DOUBLE_EQ(geo.width, IslandMetrics::kDrawerWidth);
}

// --- buildDockedIslandPath ---

TEST(IslandDockedPathTest, boundsMatchTheContainer)
{
    // The flush pill (collapsed) and the docked card (expanded), across
    // protrusion heights from zero to full.
    const double panel = IslandMetrics::kDockPanelHeight;
    for (const auto &[w, h, bottom, shoulder] : {std::tuple{200.0, 26.0, 13.0, 14.0},   // pill, inside panel
                                                 std::tuple{640.0, 136.0, 24.0, 14.0},  // expanded media card
                                                 std::tuple{640.0, 40.0, 24.0, 14.0},   // just protruding
                                                 std::tuple{300.0, 100.0, 24.0, 14.0}}) { // compact card
        const auto path = buildDockedIslandPath(w, h, panel, bottom, shoulder);
        const auto bounds = path.boundingRect();
        EXPECT_NEAR(bounds.x, 0.0, 0.5) << "w=" << w << " h=" << h;
        EXPECT_NEAR(bounds.y, 0.0, 0.5) << "w=" << w << " h=" << h;
        EXPECT_NEAR(bounds.width, w, 0.5) << "w=" << w << " h=" << h;
        EXPECT_NEAR(bounds.height, h, 0.5) << "w=" << w << " h=" << h;
    }
}

TEST(IslandDockedPathTest, flushPillIsFullyRound)
{
    // Collapsed (height just past the panel): concave shoulders curving in
    // from y = 0 and round bottom corners, a single continuous silhouette.
    const auto path = buildDockedIslandPath(200.0, 37.0, IslandMetrics::kDockPanelHeight,
                                             IslandMetrics::kCollapsedBottomRadius,
                                             IslandMetrics::kExpandedShoulderRadius);
    // The centre is inside the pill.
    EXPECT_TRUE(path.contains({100.0, 18.0}));
    // The top-centre is flush at y = 0 and inside.
    EXPECT_TRUE(path.contains({100.0, 1.0}));
    // The concave shoulder cuts the top corners in, while the flat top
    // centre stays part of the silhouette.
    EXPECT_FALSE(path.contains({1.0, 1.0}));
    EXPECT_FALSE(path.contains({1.0, 12.0}));
    EXPECT_TRUE(path.contains({20.0, 12.0}));
    // The vertical side sits at the shoulder inset below the fillet.
    EXPECT_FALSE(path.contains({2.0, 24.0}));
    EXPECT_TRUE(path.contains({16.0, 24.0}));
    // The bottom corners are convexly rounded, the bottom centre is inside.
    EXPECT_FALSE(path.contains({2.0, 35.0}));
    EXPECT_TRUE(path.contains({100.0, 35.0}));
}

TEST(IslandDockedPathTest, expandedCardHasFlatTopNoHole)
{
    // The docked card's top edge is flat and flush at y = 0 — no concave
    // notch hole — with rounded bottom corners.
    const auto path = buildDockedIslandPath(640.0, 136.0, IslandMetrics::kDockPanelHeight, 24.0, 14.0);
    // Top-centre, just below the top edge: inside (flat top, no hole).
    EXPECT_TRUE(path.contains({320.0, 4.0}));
    // The body: inside.
    EXPECT_TRUE(path.contains({320.0, 80.0}));
    // The very bottom corner is rounded (outside).
    EXPECT_FALSE(path.contains({2.0, 134.0}));
}

TEST(IslandDockedPathTest, expandedCardHasConcaveShouldersAndFullWidthBody)
{
    // The expanded silhouette is a docked notch: flush at y = 0, concave
    // shoulder fillets curving in to the vertical sides (inset by the
    // shoulder radius), and large convex bottom corners.
    const double shoulder = 14.0;
    const auto path = buildDockedIslandPath(640.0, 136.0, IslandMetrics::kDockPanelHeight, 24.0, shoulder);
    EXPECT_TRUE(path.contains({320.0, 2.0}));
    EXPECT_TRUE(path.contains({320.0, 100.0}));
    // Within the shoulder fillet the top corners are excluded.
    EXPECT_FALSE(path.contains({638.0, 8.0}));
    EXPECT_FALSE(path.contains({1.0, 8.0}));
    // Below the fillet the body spans the inset vertical sides.
    EXPECT_TRUE(path.contains({640.0 - shoulder - 2.0, 32.0}));
    EXPECT_TRUE(path.contains({640.0 - shoulder - 2.0, 100.0}));
    EXPECT_FALSE(path.contains({640.0 - shoulder + 2.0, 100.0}));
    // Outside the silhouette is still outside.
    EXPECT_FALSE(path.contains({641.0, IslandMetrics::kDockPanelHeight}));
}

// --- IslandCalendar (idle hub mini-calendar) ---

TEST(IslandCalendarTest, daysInMonthHandlesLeapYears)
{
    // Gregorian leap rule: divisible by 4, except centuries unless by 400.
    EXPECT_EQ(islandDaysInMonth(2024, 2), 29); // leap year
    EXPECT_EQ(islandDaysInMonth(2026, 2), 28); // common year
    EXPECT_EQ(islandDaysInMonth(1900, 2), 28); // century, not leap
    EXPECT_EQ(islandDaysInMonth(2000, 2), 29); // century, leap (divisible by 400)
    EXPECT_EQ(islandDaysInMonth(2026, 1), 31);
    EXPECT_EQ(islandDaysInMonth(2026, 4), 30);
    EXPECT_EQ(islandDaysInMonth(2026, 12), 31);
}

TEST(IslandCalendarTest, firstWeekdayMatchesKnownDates)
{
    // Sakamoto's algorithm, 0 = Sunday … 6 = Saturday.
    EXPECT_EQ(islandFirstWeekday(2000, 1), 6); // 1 Jan 2000 was a Saturday
    EXPECT_EQ(islandFirstWeekday(2026, 1), 4); // 1 Jan 2026 was a Thursday
    EXPECT_EQ(islandFirstWeekday(2026, 12), 2); // 1 Dec 2026 was a Tuesday
}

TEST(IslandCalendarTest, monthGridPlacesDaysAndHighlightsToday)
{
    // December 2026: the 1st is a Tuesday, so the grid leads with two blanks
    // (Sunday, Monday), then days 1..31, then trailing blanks. 42 cells.
    const auto m = islandCalendarMonth(2026, 12, 2026, 12, 30);
    ASSERT_TRUE(m.valid());
    EXPECT_EQ(m.daysInMonth, 31);
    EXPECT_EQ(m.days.size(), 42u);

    // Leading blanks: Sunday (0) and Monday (1); the 1st lands on Tuesday (2).
    EXPECT_TRUE(m.days[0].isBlank());
    EXPECT_TRUE(m.days[1].isBlank());
    EXPECT_EQ(m.days[2].day, 1);
    EXPECT_EQ(m.days[2].month, 12);

    // The 30th (today) is highlighted; cell = firstWeekday + (day - 1) = 2 + 29.
    EXPECT_TRUE(m.days[31].isToday);
    EXPECT_EQ(m.days[31].day, 30);

    // Trailing blanks after the 31st (cell 32).
    EXPECT_TRUE(m.days[33].isBlank());

    // Exactly daysInMonth non-blank cells.
    int nonBlank = 0;
    for (const auto &d : m.days)
        if (!d.isBlank())
            ++nonBlank;
    EXPECT_EQ(nonBlank, 31);
}

TEST(IslandCalendarTest, monthNavigationRollsOverYears)
{
    const auto dec = islandCalendarMonth(2026, 12, 2026, 12, 30);

    // December → next is January of the following year.
    const auto jan = islandCalendarNext(dec, 2026, 12, 30);
    EXPECT_EQ(jan.year, 2027);
    EXPECT_EQ(jan.month, 1);
    EXPECT_EQ(jan.daysInMonth, 31);

    // December → previous is November of the same year.
    const auto nov = islandCalendarPrev(dec, 2026, 12, 30);
    EXPECT_EQ(nov.year, 2026);
    EXPECT_EQ(nov.month, 11);
    EXPECT_EQ(nov.daysInMonth, 30);

    // January → previous rolls back to December of the prior year.
    const auto janPrev = islandCalendarPrev(jan, 2026, 12, 30);
    EXPECT_EQ(janPrev.year, 2026);
    EXPECT_EQ(janPrev.month, 12);

    // A leap February navigates correctly both ways.
    const auto feb2024 = islandCalendarMonth(2024, 2, 2024, 2, 29);
    EXPECT_EQ(feb2024.daysInMonth, 29);
    // 1 Feb 2024 is a Thursday (firstWeekday 4), so the 29th sits at cell
    // 29 + 4 - 1 = 32.
    EXPECT_EQ(feb2024.days[32].day, 29);
    EXPECT_TRUE(feb2024.days[32].isToday); // 29 Feb 2024 is today
}

// --- The idle hub's contract ---

TEST(IslandHubTest, fitsTheSpecBand)
{
    // Spec v3: the 740 × 310 base with the integrated top utility bar.
    EXPECT_DOUBLE_EQ(IslandMetrics::kIdleHubWidth, 740.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kIdleHubHeight, 310.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kIdleHubTopBarHeight, 44.0);
    // The three columns take the full content width: their fractions sum to
    // one, with a 14 px gap between them.
    EXPECT_DOUBLE_EQ(IslandMetrics::kIdleHubCol1 + IslandMetrics::kIdleHubCol2
                         + (1.0 - IslandMetrics::kIdleHubCol1 - IslandMetrics::kIdleHubCol2),
                     1.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kIdleHubColGap, 14.0);
    // The hub keeps the card's content padding: 24 px horizontal, 16 px
    // vertical.
    EXPECT_DOUBLE_EQ(IslandMetrics::kContentPaddingH, 24.0);
    EXPECT_DOUBLE_EQ(IslandMetrics::kContentPaddingV, 16.0);
}

TEST(IslandHubTest, fitsNarrowDisplays)
{
    double col1 = 210, col2 = 236, col3 = 280;
    islandFitIdleHubColumns(0, col1, col2, col3);
    EXPECT_DOUBLE_EQ(col1, 210);
    EXPECT_DOUBLE_EQ(col2, 236);
    EXPECT_DOUBLE_EQ(col3, 280);

    // When the display is narrower than the natural hub, the columns shrink
    // proportionally and leave the 24 px screen margin and content padding.
    islandFitIdleHubColumns(620, col1, col2, col3);
    const double total = col1 + col2 + col3 + 2 * IslandMetrics::kIdleHubColGap
        + 2 * IslandMetrics::kContentPaddingH;
    EXPECT_LE(total, 620.0 - 24.0 + 0.001);
    EXPECT_GT(col1, 0.0);
    EXPECT_GT(col2, 0.0);
    EXPECT_GT(col3, 0.0);
}

TEST(IslandStyleTest, inputRegionFollowsDockedSilhouette)
{
    // Expanded card: docked notch with concave shoulders at y = 0 and rounded
    // bottom corners; the input region matches the drawn silhouette.
    using bayu::base::Point;
    using bayu::base::Rect;
    using bayu::base::Region;
    const Rect card(0, 0, 440, 144);
    const Region docked = islandInputRegion(card, 16, true);
    EXPECT_FALSE(docked.contains(Point(0, 0)));
    EXPECT_FALSE(docked.contains(Point(439, 0)));
    EXPECT_FALSE(docked.contains(Point(0, 100)));
    EXPECT_FALSE(docked.contains(Point(439, 100)));
    EXPECT_TRUE(docked.contains(Point(210, 2)));
    EXPECT_TRUE(docked.contains(Point(210, 100)));
    EXPECT_TRUE(docked.contains(Point(16, 100)));
    EXPECT_TRUE(docked.contains(Point(403, 100)));
    EXPECT_FALSE(docked.contains(Point(0, 143)));
    EXPECT_FALSE(docked.contains(Point(439, 143)));
    EXPECT_TRUE(docked.contains(Point(210, 143)));

    // Collapsed pill: both top and bottom corners stay rounded.
    const Rect pill(0, 0, 200, 37);
    const Region rounded = islandInputRegion(pill, IslandMetrics::kCollapsedBottomRadius, false);
    EXPECT_FALSE(rounded.contains(Point(0, 0)));
    EXPECT_FALSE(rounded.contains(Point(0, 36)));
    EXPECT_TRUE(rounded.contains(Point(100, 18)));
}

TEST(IslandHubTest, clockIsTheIdlePrimaryAndYieldsToTasks)
{
    // The idle baseline: only the clock runs, so it is the primary — the
    // expansion trigger checks `primary->id == "clock"` for the idle hub.
    std::vector<IslandActivity> activities;
    IslandActivity clock;
    clock.id = "clock";
    clock.kind = IslandActivity::Kind::Status;
    clock.category = IslandActivity::Category::Idle;
    clock.priority = 5;
    activities.push_back(clock);

    IslandSlots slots = islandArbitrate(activities);
    ASSERT_TRUE(slots.primary != nullptr);
    EXPECT_EQ(slots.primary->id, "clock");
    EXPECT_TRUE(slots.secondary == nullptr);
    EXPECT_TRUE(slots.overflow.empty());

    // A task takes over: media (35) becomes the primary and the clock yields
    // completely (the top bar already shows the time, and a secondary clock
    // bubble would squeeze the collapsed media title). The hub yields to the
    // media card.
    IslandActivity media;
    media.id = "media";
    media.kind = IslandActivity::Kind::Progress;
    media.category = IslandActivity::Category::Media;
    media.priority = 35;
    activities.push_back(media);

    slots = islandArbitrate(activities);
    ASSERT_TRUE(slots.primary != nullptr);
    EXPECT_EQ(slots.primary->id, "media");
    EXPECT_EQ(slots.secondary, nullptr);
    EXPECT_TRUE(slots.overflow.empty());
}

TEST(IslandHubTest, timerSitsBetweenTheClockAndPrivacy)
{
    // The local timer's priority (20) sits below privacy (25) and above the
    // clock (5), so the ladder orders them correctly in the bar.
    std::vector<IslandActivity> activities;
    IslandActivity clock;
    clock.id = "clock";
    clock.priority = 5;
    IslandActivity timer;
    timer.id = "timer";
    timer.kind = IslandActivity::Kind::Progress;
    timer.category = IslandActivity::Category::LiveProgress;
    timer.priority = 20;
    IslandActivity privacy;
    privacy.id = "privacy";
    privacy.category = IslandActivity::Category::CriticalAlert;
    privacy.priority = 25;
    activities.push_back(clock);
    activities.push_back(timer);
    activities.push_back(privacy);

    const IslandSlots slots = islandArbitrate(activities);
    // Privacy owns the bar's micro-dot slot, not primary or secondary.
    ASSERT_TRUE(slots.privacy != nullptr);
    EXPECT_EQ(slots.privacy->id, "privacy");
    // The timer (20) beats the clock (5) for the primary slot; the clock
    // yields instead of taking the secondary bubble.
    ASSERT_TRUE(slots.primary != nullptr);
    EXPECT_EQ(slots.primary->id, "timer");
    EXPECT_EQ(slots.secondary, nullptr);
    EXPECT_TRUE(slots.overflow.empty());
}

TEST(IslandHubTest, clockIsTheOnlyFallbackNotASecondaryOrOverflowTask)
{
    IslandActivity clock, timer, download, privacy;
    clock.id = "clock";
    clock.priority = 5;
    timer.id = "timer";
    timer.priority = 20;
    download.id = "download";
    download.priority = 15;
    privacy.id = "privacy";
    privacy.priority = 25;
    const std::vector<IslandActivity> activities{clock, timer, download, privacy};
    const IslandSlots slots = islandArbitrate(activities);
    ASSERT_TRUE(slots.primary != nullptr);
    EXPECT_EQ(slots.primary->id, "timer");
    ASSERT_TRUE(slots.secondary != nullptr);
    EXPECT_EQ(slots.secondary->id, "download");
    ASSERT_TRUE(slots.privacy != nullptr);
    EXPECT_EQ(slots.privacy->id, "privacy");
    EXPECT_TRUE(slots.overflow.empty());
}

// --- IslandView pointer routing -------------------------------------------
//
// These drive the real IslandView hit-testing and pointer handlers without a
// compositor: the media card's controls and scrubber must be reachable at
// their laid-out centres, carry the right action ids, and a scrubber press
// must seek rather than collapse the card.

namespace {

// Exposes the protected pointer handlers the way Window calls them.
class PointerIslandView : public IslandView
{
public:
    void pressAt(PointF p)
    {
        PointerEvent event;
        event.position = p;
        pointerPress(event);
    }
    void releaseAt(PointF p)
    {
        PointerEvent event;
        event.position = p;
        pointerRelease(event);
    }
    void moveAt(PointF p)
    {
        PointerEvent event;
        event.position = p;
        pointerMove(event);
    }
    bool scrollBy(double deltaY, int value120Y = 0)
    {
        ui::ScrollEvent event;
        event.deltaY = deltaY;
        event.value120Y = value120Y;
        return scroll(event);
    }
    bool pressKey(const ui::KeyEvent &event) { return keyPress(event); }
    // View::layoutTree() is private; the protected IslandView::layout() is
    // what positions the action and scrubber rects, so expose it directly.
    void layoutNow() { layout(); }
};

// The view needs a ui::Application for text measurement; Embedded reuses the
// test main's event loop and never opens a display or bus. Intentionally
// leaked, like the compositor's own toolkit::application().
ui::Application &testApplication()
{
    static char arg0[] = "island_test";
    static char *argv[] = {arg0, nullptr};
    static auto *application = new ui::Application(1, argv, ui::Application::Platform::Embedded);
    return *application;
}

IslandActivity testMediaActivity(bool playing)
{
    IslandActivity media;
    media.id = "media";
    media.category = IslandActivity::Category::Media;
    media.kind = IslandActivity::Kind::Progress;
    media.title = "HAMA QOLBI";
    media.subtitle = "HMA Al Anwar";
    media.length = 421.461;
    media.position = 120.0;
    media.progress = IslandActivity::clampPercent(120.0 / 421.461 * 100.0);
    media.wantsFrames = playing;
    media.priority = 35;
    media.actions = {
        {"\xE2\x8F\xAE", "media-skip-backward-symbolic", "media-previous"},
        {playing ? "\xE2\x8F\xB8" : "\xE2\x96\xB6",
         playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic",
         playing ? "media-pause" : "media-play"},
        {"\xE2\x8F\xAD", "media-skip-forward-symbolic", "media-next"},
    };
    return media;
}

std::vector<const IslandActionView *> actionViews(const ui::View *root)
{
    std::vector<const IslandActionView *> result;
    std::function<void(const ui::View *)> walk = [&](const ui::View *view) {
        if (const auto *action = dynamic_cast<const IslandActionView *>(view))
            result.push_back(action);
        for (const auto &child : view->children())
            walk(child.get());
    };
    walk(root);
    return result;
}

// Lays the view out at the settled expanded media-card size.
void settleExpandedMedia(PointerIslandView &view, bool playing = true)
{
    view.setActivity(testMediaActivity(playing), false);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kExpandedWidth, IslandMetrics::kExpandedHeight});
    view.layoutNow();
}

} // namespace

TEST(IslandPointerTest, MediaControlsAreHitTargetsAndCarryActionIds)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, true);

    std::vector<std::string> taken;
    view.onActionTaken = [&](const std::string &id) { taken.push_back(id); };

    std::vector<const IslandActionView *> live;
    for (const auto *action : actionViews(&view)) {
        if (action->isVisible() && action->isEnabled() && action->geometry().width > 0)
            live.push_back(action);
    }
    // Close + previous + play/pause + next.
    ASSERT_EQ(live.size(), 4u);
    std::vector<double> widths;
    for (const auto *action : live)
        widths.push_back(action->geometry().width);
    EXPECT_NE(std::find(widths.begin(), widths.end(), 20.0), widths.end()); // close
    EXPECT_EQ(std::count(widths.begin(), widths.end(), 26.0), 2);           // prev/next
    EXPECT_NE(std::find(widths.begin(), widths.end(), 28.0), widths.end()); // play/pause
    // single.media scrubber: 5 px full-width track inside the 18 px padding.
    const ui::RectF bar = view.scrubberRect();
    EXPECT_DOUBLE_EQ(bar.height, 5.0);
    EXPECT_DOUBLE_EQ(bar.x, IslandMetrics::kMediaCardPadH);
    EXPECT_DOUBLE_EQ(bar.width, IslandMetrics::kExpandedWidth - 2 * IslandMetrics::kMediaCardPadH);
    EXPECT_DOUBLE_EQ(view.mediaEqRect().width, 20.0);
    EXPECT_DOUBLE_EQ(view.mediaEqRect().height, 13.0);

    // The controls are the only accepting child views (labels do not take
    // pointer input), so their hit zones must be disjoint and their centres
    // inside the card: no two buttons overlap and no button lands outside the
    // surface where the input region would clip it.
    const auto contains = [](const ui::RectF &r, PointF p) {
        return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height;
    };
    for (const auto *action : live) {
        const ui::RectF &r = action->geometry();
        const PointF centre{r.x + r.width / 2.0, r.y + r.height / 2.0};
        EXPECT_TRUE(contains(r, centre));
        EXPECT_GE(r.x, 0.0);
        EXPECT_GE(r.y, 0.0);
        EXPECT_LE(r.x + r.width, IslandMetrics::kExpandedWidth);
        EXPECT_LE(r.y + r.height, IslandMetrics::kExpandedHeight);
        for (const auto *other : live) {
            if (other == action)
                continue;
            EXPECT_FALSE(contains(other->geometry(), centre))
                    << "control centres overlap at " << centre.x << "," << centre.y;
        }
    }

    // Header/controls layout: title, 20x13 EQ, 20 px close, 5 px scrubber and
    // the 26/28/26 controls are all inside the card and pairwise disjoint.
    const IslandActionView *closeAction = nullptr;
    const IslandActionView *prevAction = nullptr;
    const IslandActionView *playAction = nullptr;
    const IslandActionView *nextAction = nullptr;
    for (const auto *action : live) {
        const double w = action->geometry().width;
        if (w == 20.0)
            closeAction = action;
        else if (w == 28.0)
            playAction = action;
        else if (w == 26.0) {
            if (!prevAction || action->geometry().x < prevAction->geometry().x)
                prevAction = action;
            if (!nextAction || action->geometry().x > nextAction->geometry().x)
                nextAction = action;
        }
    }
    ASSERT_NE(closeAction, nullptr);
    ASSERT_NE(prevAction, nullptr);
    ASSERT_NE(playAction, nullptr);
    ASSERT_NE(nextAction, nullptr);
    const ui::RectF cardBounds{0, 0, IslandMetrics::kExpandedWidth, IslandMetrics::kExpandedHeight};
    const ui::RectF title = view.titleRect();
    const ui::RectF eq = view.mediaEqRect();
    ASSERT_GT(title.width, 0.0);
    ASSERT_GT(title.height, 0.0);
    ASSERT_DOUBLE_EQ(eq.width, 20.0);
    ASSERT_DOUBLE_EQ(eq.height, 13.0);
    const std::vector<std::pair<std::string, ui::RectF>> regions = {
        {"title", title},
        {"eq", eq},
        {"close", closeAction->geometry()},
        {"scrubber", bar},
        {"prev", prevAction->geometry()},
        {"play", playAction->geometry()},
        {"next", nextAction->geometry()},
    };
    const auto disjoint = [](const ui::RectF &a, const ui::RectF &b) {
        return a.x >= b.x + b.width || b.x >= a.x + a.width
            || a.y >= b.y + b.height || b.y >= a.y + a.height;
    };
    for (size_t i = 0; i < regions.size(); ++i) {
        const ui::RectF &r = regions[i].second;
        EXPECT_TRUE(contains(cardBounds, {r.x, r.y}))
                << regions[i].first << " starts outside the card";
        EXPECT_LE(r.x + r.width, cardBounds.width + 0.01) << regions[i].first;
        EXPECT_LE(r.y + r.height, cardBounds.height + 0.01) << regions[i].first;
        for (size_t j = i + 1; j < regions.size(); ++j) {
            EXPECT_TRUE(disjoint(r, regions[j].second))
                    << regions[i].first << " overlaps " << regions[j].first;
        }
    }

    // Release each control the way IslandActionView does; the wired ids must
    // reach the Island callback, with the middle button pausing a playing track.
    for (const auto *action : live) {
        if (action->onTaken)
            action->onTaken();
    }
    EXPECT_NE(std::find(taken.begin(), taken.end(), "close"), taken.end());
    EXPECT_NE(std::find(taken.begin(), taken.end(), "media-previous"), taken.end());
    EXPECT_NE(std::find(taken.begin(), taken.end(), "media-next"), taken.end());
    EXPECT_NE(std::find(taken.begin(), taken.end(), "media-pause"), taken.end());
    EXPECT_EQ(std::find(taken.begin(), taken.end(), "media-play"), taken.end());

    // Real pointer clicks at the centre of Prev, Play/Pause and Next route
    // through the Window hit test to each action view and fire its callback.
    struct Root final : ui::View
    {
        PointerIslandView *island = nullptr;
        Root() { island = addChild<PointerIslandView>(); }
    };
    ui::Window window;
    auto root = std::make_unique<Root>();
    PointerIslandView *routed = root->island;
    window.setContentView(std::move(root));
    window.resize({IslandMetrics::kExpandedWidth, IslandMetrics::kExpandedHeight});
    routed->setActivity(testMediaActivity(true), false);
    routed->setExpanded(true, false);
    routed->setGeometry({0, 0, IslandMetrics::kExpandedWidth, IslandMetrics::kExpandedHeight});
    routed->layoutNow();
    window.grab();
    std::vector<const IslandActionView *> routedLive;
    for (const auto *action : actionViews(routed)) {
        if (action->isVisible() && action->isEnabled() && action->geometry().width > 0)
            routedLive.push_back(action);
    }
    ASSERT_EQ(routedLive.size(), 4u);
    std::vector<std::string> clicked;
    routed->onActionTaken = [&](const std::string &id) { clicked.push_back(id); };
    const auto clickRouted = [&](double width, double x) {
        for (const auto *action : routedLive) {
            const ui::RectF r = action->geometry();
            if (r.width == width && r.x == x) {
                ui::TestInput::click(window, {r.x + r.width / 2.0, r.y + r.height / 2.0});
                return true;
            }
        }
        return false;
    };
    ASSERT_TRUE(clickRouted(26.0, prevAction->geometry().x));
    EXPECT_EQ(clicked, (std::vector<std::string>{"media-previous"}));
    clicked.clear();
    ASSERT_TRUE(clickRouted(28.0, playAction->geometry().x));
    EXPECT_EQ(clicked, (std::vector<std::string>{"media-pause"}));
    clicked.clear();
    ASSERT_TRUE(clickRouted(26.0, nextAction->geometry().x));
    EXPECT_EQ(clicked, (std::vector<std::string>{"media-next"}));
    clicked.clear();
    ASSERT_TRUE(clickRouted(20.0, closeAction->geometry().x));
    EXPECT_EQ(clicked, (std::vector<std::string>{"close"}));
}

TEST(IslandPointerTest, PausedTrackWiresThePlayAction)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, false);

    std::vector<std::string> taken;
    view.onActionTaken = [&](const std::string &id) { taken.push_back(id); };

    for (const auto *action : actionViews(&view)) {
        if (action->isVisible() && action->isEnabled() && action->geometry().width > 0 && action->onTaken)
            action->onTaken();
    }
    EXPECT_NE(std::find(taken.begin(), taken.end(), "media-play"), taken.end());
    EXPECT_EQ(std::find(taken.begin(), taken.end(), "media-pause"), taken.end());
}

TEST(IslandPointerTest, ScrubberPressSeeksWithoutCollapsingTheCard)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, true);

    bool collapsed = false;
    double seekFraction = -1.0;
    view.onPressed = [&] { collapsed = true; };
    view.onSeek = [&](double fraction) { seekFraction = fraction; };

    const ui::RectF bar = view.scrubberRect();
    ASSERT_GT(bar.width, 100.0);
    ASSERT_GT(bar.height, 0.0);

    // A press at 30 % seeks immediately and must not toggle the card.
    view.pressAt({bar.x + bar.width * 0.30, bar.y + bar.height / 2.0});
    EXPECT_NEAR(seekFraction, 0.30, 0.01);
    EXPECT_FALSE(collapsed);

    // Dragging to 70 % follows the pointer.
    view.moveAt({bar.x + bar.width * 0.70, bar.y + bar.height / 2.0});
    EXPECT_NEAR(seekFraction, 0.70, 0.01);

    // Releasing on the bar keeps the card open.
    view.releaseAt({bar.x + bar.width * 0.70, bar.y + bar.height / 2.0});
    EXPECT_FALSE(collapsed);
}

TEST(IslandPointerTest, LevelHudPressDragsWithoutCollapsingTheCard)
{
    testApplication();
    PointerIslandView view;
    IslandActivity hud;
    hud.id = kLevelHudId;
    hud.kind = IslandActivity::Kind::Progress;
    hud.category = IslandActivity::Category::TransientHUD;
    hud.compact = true;
    hud.levelHud = true;
    hud.title = "Volume";
    hud.progress = 40.0;
    hud.priority = 50;
    view.setActivity(hud, false);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 300.0, 102.0});
    view.layoutNow();

    bool collapsed = false;
    double level = -1.0;
    view.onPressed = [&] { collapsed = true; };
    view.onLevelChanged = [&](double fraction) { level = fraction; };

    const ui::RectF bar = view.levelHudRect();
    ASSERT_GT(bar.width, 100.0);
    ASSERT_GT(bar.height, 0.0);

    // A press at 30 % writes the level and must not toggle the card.
    view.pressAt({bar.x + bar.width * 0.30, bar.y + bar.height / 2.0});
    EXPECT_NEAR(level, 0.30, 0.01);
    EXPECT_FALSE(collapsed);
    EXPECT_TRUE(view.isAdjustingLevel());
    EXPECT_NEAR(view.activity().progress, 30.0, 1.0);

    // Dragging to 70 % follows the pointer too.
    view.moveAt({bar.x + bar.width * 0.70, bar.y + bar.height / 2.0});
    EXPECT_NEAR(level, 0.70, 0.01);

    // Releasing keeps the card open and ends the drag.
    view.releaseAt({bar.x + bar.width * 0.70, bar.y + bar.height / 2.0});
    EXPECT_FALSE(collapsed);
    EXPECT_FALSE(view.isAdjustingLevel());
}

TEST(IslandPointerTest, LevelHudScrollStepsClampsAndIgnoresMicrophone)
{
    testApplication();

    IslandActivity hud;
    hud.id = kLevelHudId;
    hud.kind = IslandActivity::Kind::Progress;
    hud.category = IslandActivity::Category::TransientHUD;
    hud.compact = true;
    hud.levelHud = true;
    hud.title = "Volume";
    hud.progress = 50.0;

    PointerIslandView view;
    view.setActivity(hud, false);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 300.0, 102.0});
    view.layoutNow();

    std::vector<double> levels;
    view.onLevelChanged = [&](double fraction) { levels.push_back(fraction); };

    // Wheel up steps +5 %, wheel down (value120 only) steps -5 %.
    EXPECT_TRUE(view.scrollBy(-120.0));
    ASSERT_EQ(levels.size(), 1u);
    EXPECT_NEAR(levels.back(), 0.55, 1e-6);
    EXPECT_NEAR(view.activity().progress, 55.0, 1e-6);
    EXPECT_TRUE(view.scrollBy(0.0, 120));
    ASSERT_EQ(levels.size(), 2u);
    EXPECT_NEAR(levels.back(), 0.50, 1e-6);

    // Clamped at both ends, never outside 0..1.
    for (int i = 0; i < 50; ++i)
        EXPECT_TRUE(view.scrollBy(-15.0));
    EXPECT_NEAR(levels.back(), 1.0, 1e-6);
    EXPECT_NEAR(view.activity().progress, 100.0, 1e-6);
    for (int i = 0; i < 50; ++i)
        EXPECT_TRUE(view.scrollBy(15.0));
    EXPECT_NEAR(levels.back(), 0.0, 1e-6);
    EXPECT_NEAR(view.activity().progress, 0.0, 1e-6);
    for (double fraction : levels) {
        EXPECT_GE(fraction, 0.0);
        EXPECT_LE(fraction, 1.0);
    }

    // The microphone HUD only toggles mute: the wheel is ignored.
    IslandActivity mic = hud;
    mic.title = "Mikrofon";
    mic.levelHudInteractive = false;
    mic.progress = 50.0;
    PointerIslandView micView;
    micView.setActivity(mic, false);
    micView.setExpanded(true, false);
    micView.setGeometry(ui::RectF{0, 0, 300.0, 102.0});
    micView.layoutNow();
    int micChanges = 0;
    micView.onLevelChanged = [&](double) { ++micChanges; };
    EXPECT_FALSE(micView.scrollBy(-120.0));
    EXPECT_FALSE(micView.scrollBy(120.0));
    EXPECT_EQ(micChanges, 0);
    EXPECT_NEAR(micView.activity().progress, 50.0, 1e-6);
}

TEST(IslandPointerTest, MediaScrollSeeksByFiveSeconds)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, true);

    double seekFraction = -1.0;
    view.onSeek = [&](double fraction) { seekFraction = fraction; };

    EXPECT_TRUE(view.scrollBy(-120.0));
    EXPECT_NEAR(seekFraction, (120.0 + 5.0) / 421.461, 1e-6);
    EXPECT_TRUE(view.scrollBy(0.0, 120));
    EXPECT_NEAR(seekFraction, (120.0 - 5.0) / 421.461, 1e-6);

    // A collapsed media chip uses the same seek callback.
    view.setExpanded(false, false);
    EXPECT_TRUE(view.scrollBy(-120.0));
    EXPECT_NEAR(seekFraction, (120.0 + 5.0) / 421.461, 1e-6);
}

TEST(IslandPointerTest, IdleHubNowPlayingScrollSeeks)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    clock.title = "12:00";
    clock.category = IslandActivity::Category::Idle;
    view.setActivity(clock, false);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);

    IslandIdleHubData data;
    data.mediaTitle = "Track";
    data.mediaArtist = "Artist";
    data.mediaLength = 200.0;
    data.mediaPosition = 100.0;
    view.setIdleHubData(data);

    double hubSeek = -1.0;
    view.onHubSeek = [&](double fraction) { hubSeek = fraction; };
    EXPECT_TRUE(view.scrollBy(-120.0));
    EXPECT_NEAR(hubSeek, (100.0 + 5.0) / 200.0, 1e-6);
    EXPECT_TRUE(view.scrollBy(120.0));
    EXPECT_NEAR(hubSeek, (100.0 - 5.0) / 200.0, 1e-6);
}

TEST(IslandPointerTest, EscapeCollapsesExpandedCardIdleHubAndDrawer)
{
    testApplication();
    PointerIslandView view;
    int dismissed = 0;
    view.onDismiss = [&] { ++dismissed; };

    ui::KeyEvent escape;
    escape.key = ui::key::Escape;
    ui::KeyEvent enter;
    enter.key = ui::key::Return;

    for (IslandExpansion expansion :
         {IslandExpansion::Card, IslandExpansion::IdleHub, IslandExpansion::Drawer}) {
        view.setExpanded(false, false);
        view.setExpansion(expansion);
        view.setExpanded(true, false);
        const int before = dismissed;
        EXPECT_TRUE(view.pressKey(escape));
        EXPECT_EQ(dismissed, before + 1);
        // Other keys are left for focus navigation / action activation.
        EXPECT_FALSE(view.pressKey(enter));
    }

    // Collapsed: Escape is not consumed and does not dismiss.
    view.setExpanded(false, false);
    const int before = dismissed;
    EXPECT_FALSE(view.pressKey(escape));
    EXPECT_EQ(dismissed, before);
}

TEST(IslandPointerTest, OutsideFocusLossCollapsesOnlyNonLevelHudExpanded)
{
    // The island collapses when focus moves away (a click outside its input
    // region) unless collapsed or showing the level HUD.
    EXPECT_TRUE(islandDismissesOnFocusLoss(true, false, false));
    EXPECT_FALSE(islandDismissesOnFocusLoss(false, false, false));
    EXPECT_FALSE(islandDismissesOnFocusLoss(true, false, true));
    EXPECT_FALSE(islandDismissesOnFocusLoss(true, true, false));
}

TEST(IslandPointerTest, ExpandedMediaOmitsVisualizerAndBackgroundCollapses)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, true);

    bool collapsed = false;
    double seekFraction = -1.0;
    view.onPressed = [&] { collapsed = true; };
    view.onSeek = [&](double fraction) { seekFraction = fraction; };

    // The old sine-wave visualizer is gone from the editorial media card.
    EXPECT_DOUBLE_EQ(view.visualizerRect().width, 0.0);

    // Empty card background below the controls still toggles collapse.
    view.pressAt({210.0, IslandMetrics::kExpandedHeight - 6.0});
    EXPECT_EQ(seekFraction, -1.0);
    EXPECT_TRUE(collapsed);
}

TEST(IslandPointerTest, ExpandedMediaStacksTaskRowsBelowControls)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;
    slots.overflow = {&copy};

    const double height = islandExpandedHeight(media, 2);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kExpandedWidth, height});
    view.layoutNow();

    const auto &rings = view.expandedTaskRings();
    ASSERT_EQ(rings.size(), 2u);
    const ui::RectF scrubber = view.scrubberRect();
    for (size_t i = 0; i < rings.size(); ++i) {
        const ui::RectF &ring = rings[i];
        EXPECT_DOUBLE_EQ(ring.width, 18.0);
        EXPECT_DOUBLE_EQ(ring.height, 18.0);
        EXPECT_GE(ring.x, IslandMetrics::kContentPaddingH);
        EXPECT_LE(ring.right(), IslandMetrics::kExpandedWidth - IslandMetrics::kContentPaddingH);
        EXPECT_GT(ring.y, scrubber.bottom());
        EXPECT_LE(ring.bottom(), height - IslandMetrics::kContentPaddingV);
        if (i > 0)
            EXPECT_GE(ring.y, rings[i - 1].bottom());
    }
}

TEST(IslandPointerTest, ActionControlsAreFocusableAndActivateFromKeyboard)
{
    testApplication();

    // A real expanded media card's action controls accept keyboard focus.
    PointerIslandView view;
    settleExpandedMedia(view, false);
    const auto actions = actionViews(&view);
    ASSERT_FALSE(actions.empty());
    // The first live control (the hub's hidden buttons are children too).
    const auto live = std::find_if(actions.begin(), actions.end(),
                                   [](const IslandActionView *a) {
                                       return a->isVisible() && a->isEnabled();
                                   });
    ASSERT_TRUE(live != actions.end());
    EXPECT_TRUE((*live)->acceptsFocus());

    // Return, Space and keypad Enter activate the button; other keys are left
    // for the window's focus navigation.
    class KeyboardActionView final : public IslandActionView
    {
    public:
        bool pressKey(const ui::KeyEvent &event) { return keyPress(event); }
    };
    KeyboardActionView action;
    action.setGeometry(ui::RectF{0, 0, 120, 32});
    EXPECT_TRUE(action.acceptsFocus());
    action.setEnabled(false);
    EXPECT_FALSE(action.acceptsFocus());
    action.setEnabled(true);

    int taken = 0;
    action.onTaken = [&] { ++taken; };
    ui::KeyEvent enter;
    enter.key = ui::key::Return;
    EXPECT_TRUE(action.pressKey(enter));
    EXPECT_EQ(taken, 1);
    ui::KeyEvent space;
    space.key = ui::key::Space;
    EXPECT_TRUE(action.pressKey(space));
    EXPECT_EQ(taken, 2);
    ui::KeyEvent left;
    left.key = ui::key::Left;
    EXPECT_FALSE(action.pressKey(left));
    EXPECT_EQ(taken, 2);
}

TEST(IslandPointerTest, CollapsedPillPressExpandsAndNeverSeeks)
{
    testApplication();
    PointerIslandView view;
    settleExpandedMedia(view, true);
    view.setExpanded(false, false);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kMaxCollapsedWidth, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    bool expanded = false;
    double seekFraction = -1.0;
    view.onPressed = [&] { expanded = true; };
    view.onSeek = [&](double fraction) { seekFraction = fraction; };

    view.pressAt({120.0, 13.0});
    EXPECT_TRUE(expanded);
    EXPECT_EQ(seekFraction, -1.0);
}

TEST(IslandPointerTest, ClockChipStaysWithRunningTask)
{
    testApplication();
    PointerIslandView view;

    IslandActivity clock;
    clock.id = "clock";
    clock.title = "Rab 30 Des  12:41";
    clock.category = IslandActivity::Category::Idle;
    clock.priority = 5;
    IslandActivity task;
    task.id = "task-1";
    task.title = "Menjalankan tugas";
    task.category = IslandActivity::Category::LiveProgress;
    task.priority = 22;
    task.progress = 62.0;
    const std::vector<IslandActivity> idle{clock};
    const std::vector<IslandActivity> busy{clock, task};

    view.setClockText(islandClockChipText(clock.title));
    // Idle: the clock is the pill's own title, so the chip is hidden.
    view.setSlots(islandArbitrate(idle));
    view.setActivity(clock, false);
    view.setExpanded(false, false);
    view.setGeometry(ui::RectF{0, 0, 360.0, IslandMetrics::kCollapsedHeight});
    view.layoutNow();
    EXPECT_DOUBLE_EQ(view.clockRect().width, 0.0);

    // A running task: the chip sits inside the collapsed pill.
    view.setSlots(islandArbitrate(busy));
    view.setActivity(task, false);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kMaxCollapsedWidth, IslandMetrics::kCollapsedHeight});
    view.layoutNow();
    EXPECT_GT(view.clockRect().width, 0.0);
    EXPECT_LE(view.clockRect().right(), IslandMetrics::kMaxCollapsedWidth);
    EXPECT_GE(view.clockRect().y, 0.0);
    EXPECT_LE(view.clockRect().bottom(), IslandMetrics::kCollapsedHeight);

    // Expanded card: the chip stays, inside the card.
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kExpandedWidth, IslandMetrics::kExpandedHeight});
    view.layoutNow();
    EXPECT_GT(view.clockRect().width, 0.0);
    EXPECT_LE(view.clockRect().right(), IslandMetrics::kExpandedWidth);
    EXPECT_LE(view.clockRect().bottom(), IslandMetrics::kExpandedHeight);

    // Compact card: the chip still fits inside the narrow card.
    view.setActivity(task, false);
    view.setExpansion(IslandExpansion::Compact);
    view.setGeometry(ui::RectF{0, 0, IslandMetrics::kCompactWidth, IslandMetrics::kExpandedHeight});
    view.layoutNow();
    EXPECT_GT(view.clockRect().width, 0.0);
    EXPECT_LE(view.clockRect().right(), IslandMetrics::kCompactWidth);

    // Drawer: the overflow list owns the card, so the chip is hidden.
    view.setExpansion(IslandExpansion::Drawer);
    view.layoutNow();
    EXPECT_DOUBLE_EQ(view.clockRect().width, 0.0);
}

TEST(IslandBarPlanTest, ordersMediaDownloadAndCopyAndAggregatesOverflow)
{
    IslandActivity media;
    media.id = "media";
    media.category = IslandActivity::Category::Media;
    media.title = "iPhone 75 JUTA!!! Unboxing";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandActivity task;
    task.id = "task-other";
    task.kind = IslandActivity::Kind::Progress;
    task.title = "Tugas lain";
    task.progress = 10.0;

    IslandSlots slots;
    slots.primary = &task;
    slots.secondary = &download;
    slots.overflow = {&copy, &media};
    const IslandBarPlan plan = islandPlanBar(slots);
    // The dense adaptive branch (3+ tasks) keeps two task chips (media then
    // download) and folds the rest into +N = total - 2.
    ASSERT_EQ(plan.items.size(), 2u);
    EXPECT_EQ(plan.items[0].role, IslandBarRole::Media);
    EXPECT_EQ(plan.items[1].role, IslandBarRole::Download);
    EXPECT_EQ(plan.overflowCount, 2);
    EXPECT_NEAR(plan.overflowProgress, 26.0, 0.001);

    slots.overflow = {&copy};
    const IslandBarPlan three = islandPlanBar(slots);
    // The dense branch keeps only recording/media/download chips; the file
    // copy and the generic task fold into +N = max(1, 3 - 2) = 1.
    EXPECT_EQ(three.items.size(), 1u);
    EXPECT_EQ(three.items[0].role, IslandBarRole::Download);
    EXPECT_EQ(three.overflowCount, 1);
    EXPECT_NEAR(three.overflowProgress, 26.0, 0.001);
}

TEST(IslandPointerTest, CollapsedMultiTaskRendersSimultaneouslyWithoutOverlap)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;
    slots.overflow = {&copy};

    view.setClockText(islandClockChipText("Jum 1 Jan  07:30"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    EXPECT_GT(width, 0.0);
    EXPECT_LE(width, IslandMetrics::kMaxCollapsedWidth);
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    ASSERT_EQ(view.barPlan().items.size(), 2u);
    ASSERT_EQ(view.barChips().size(), 2u);
    // Adaptive multi-task density: with 3 concurrent tasks the media chip
    // collapses to the compact play-ring, the second chip is the download,
    // the file copy folds into +N and the Hub Grid pill closes the bar.
    EXPECT_TRUE(view.barPlan().compactMedia);
    EXPECT_DOUBLE_EQ(view.barWaveRect().width, 0.0);
    EXPECT_GT(view.clockRect().width, 0.0);
    EXPECT_GT(view.hubGridRect().width, 0.0);
    for (const ui::RectF &chip : view.barChips()) {
        EXPECT_GE(chip.x, 0.0);
        EXPECT_GE(chip.y, 0.0);
        EXPECT_LE(chip.right(), width);
        EXPECT_LE(chip.bottom(), IslandMetrics::kCollapsedHeight);
    }
    // Modules are ordered left to right with no overlap between chips, the
    // overflow pill, the clock chip and the Hub Grid pill.
    EXPECT_LE(view.barChips()[0].right(), view.barChips()[1].x);
    EXPECT_LE(view.barChips()[1].right(), view.barOverflowRect().x);
    EXPECT_LE(view.barOverflowRect().right(), view.clockRect().x);
    EXPECT_LE(view.clockRect().right(), view.hubGridRect().x);
    EXPECT_LE(view.hubGridRect().right(), width);
    // The compact play-ring sits inside the media chip.
    EXPECT_GE(view.barIcons()[0].x, view.barChips()[0].x);
    EXPECT_LE(view.barIcons()[0].right(), view.barChips()[0].right());
}

TEST(IslandPointerTest, CollapsedOverflowPillOpensTheDrawer)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandActivity extra;
    extra.id = "task-other";
    extra.kind = IslandActivity::Kind::Progress;
    extra.title = "Tugas lain";
    extra.progress = 10.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;
    slots.overflow = {&copy, &extra};

    view.setClockText(islandClockChipText("Jum 1 Jan  07:30"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    view.setGeometry(ui::RectF{0, 0, view.drawnGeometry().width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    ASSERT_EQ(view.barPlan().items.size(), 2u);
    EXPECT_EQ(view.barPlan().overflowCount, 2);
    EXPECT_GT(view.barOverflowRect().width, 0.0);
    bool overflowTaken = false;
    view.onOverflowTaken = [&] { overflowTaken = true; };
    const ui::RectF r = view.barOverflowRect();
    view.pressAt({r.x + r.width / 2.0, r.y + r.height / 2.0});
    EXPECT_TRUE(overflowTaken);
}

TEST(IslandBarPlanTest, compactMediaRule)
{
    IslandActivity media;
    media.id = "media";
    media.category = IslandActivity::Category::Media;
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;

    // Media alone (or with only the clock): the wide chip.
    IslandSlots alone;
    alone.primary = &media;
    EXPECT_FALSE(islandCompactMedia(islandPlanBar(alone)));

    // Media + 2 tasks: the dense adaptive mode's compact play-ring.
    IslandSlots dense;
    dense.primary = &media;
    dense.secondary = &download;
    dense.overflow = {&copy};
    const IslandBarPlan densePlan = islandPlanBar(dense);
    EXPECT_TRUE(islandCompactMedia(densePlan));
    EXPECT_TRUE(densePlan.compactMedia);
    EXPECT_FALSE(densePlan.compactMediaChip);

    // Media + 1 task (density.2): the compact chip, not the play-ring.
    IslandSlots pair;
    pair.primary = &media;
    pair.secondary = &download;
    const IslandBarPlan pairPlan = islandPlanBar(pair);
    EXPECT_FALSE(pairPlan.compactMedia);
    EXPECT_TRUE(pairPlan.compactMediaChip);
    EXPECT_EQ(pairPlan.items.size(), 2u);

    // 4 tasks: two chips and +N = max(1, total - 2) = 2.
    IslandActivity recording;
    recording.id = "recording";
    recording.category = IslandActivity::Category::ActiveCallRecording;
    IslandSlots four;
    four.primary = &recording;
    four.secondary = &media;
    four.overflow = {&download, &copy};
    const IslandBarPlan fourPlan = islandPlanBar(four);
    // recording + media (play-ring) + download keep chips; the file copy folds.
    EXPECT_EQ(fourPlan.items.size(), 3u);
    EXPECT_EQ(fourPlan.items[0].role, IslandBarRole::Recording);
    EXPECT_EQ(fourPlan.items[1].role, IslandBarRole::Media);
    EXPECT_EQ(fourPlan.items[2].role, IslandBarRole::Download);
    EXPECT_EQ(fourPlan.overflowCount, 2);
    EXPECT_TRUE(fourPlan.compactMedia);
}

TEST(IslandPointerTest, CollapsedMediaShrinksToPlayRingWhenDense)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;
    slots.overflow = {&copy};

    view.setClockText(islandClockChipText("Jum 1 Jan  07:30"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    EXPECT_GT(width, 0.0);
    EXPECT_GE(width, IslandMetrics::kMinCollapsedWidth);
    EXPECT_LE(width, IslandMetrics::kMaxCollapsedWidth);
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    // Dense mode: media collapsed to the 26 px play-ring, so its chip is a
    // fixed pill with no title and no waveform.
    EXPECT_TRUE(view.barPlan().compactMedia);
    EXPECT_DOUBLE_EQ(view.barWaveRect().width, 0.0);
    ASSERT_FALSE(view.barChips().empty());
    const ui::RectF &mediaChip = view.barChips().front();
    EXPECT_DOUBLE_EQ(mediaChip.width, 2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize);
    // Every module still fits within the bar's 140–560 px bounds.
    for (const ui::RectF &chip : view.barChips()) {
        EXPECT_GE(chip.x, 0.0);
        EXPECT_LE(chip.right(), width);
    }
    EXPECT_LE(view.clockRect().right(), width);

    // Media alone: the wide chip returns with the waveform beside the title.
    IslandSlots alone;
    alone.primary = &media;
    view.setSlots(alone);
    view.setGeometry(ui::RectF{0, 0, view.drawnGeometry().width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();
    EXPECT_FALSE(view.barPlan().compactMedia);
    EXPECT_GT(view.barWaveRect().width, 0.0);
}

TEST(IslandPointerTest, CollapsedIdleHidesTheIndicatorWhenNothingUnread)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    clock.title = "Sab 2 Jan  06:23";
    clock.category = IslandActivity::Category::Idle;
    clock.priority = 5;
    IslandSlots idle;
    idle.primary = &clock;
    view.setClockText(islandClockChipText(clock.title));
    view.setSlots(idle);
    view.setActivity(clock, false);
    view.setExpanded(false, false);
    view.setGeometry(ui::RectF{0, 0, view.drawnGeometry().width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    // The date, the middot and the time are three labels with the same gap
    // either side of the dot.
    EXPECT_EQ(view.idleTimeText(), "06:23");
    EXPECT_EQ(view.idleDateText(), "Sab 2 Jan");
    EXPECT_EQ(view.idleSeparatorText(), "\xC2\xB7");
    const std::string idleClock =
            view.idleDateText() + view.idleSeparatorText() + view.idleTimeText();
    EXPECT_EQ(std::count(idleClock.begin(), idleClock.end(), '\xC2'), 1);
    const double leftGap = view.idleSeparatorRect().x - view.idleDateRect().right();
    const double rightGap = view.idleTimeRect().x - view.idleSeparatorRect().right();
    EXPECT_NEAR(leftGap, rightGap, 0.01);
    EXPECT_NEAR(leftGap, kIdleClockGap, 0.01);
    // Idle has no Hub Grid pill, and no indicator reserves room at unread 0.
    EXPECT_DOUBLE_EQ(view.hubGridRect().width, 0.0);
    const double cleanWidth = view.drawnGeometry().width;

    // Unread: the amber pill widens the bar.
    view.setIdleBadge(4, false);
    EXPECT_GT(view.drawnGeometry().width, cleanWidth);

    // DND: the crescent moon reserves room instead.
    view.setIdleBadge(0, true);
    EXPECT_GT(view.drawnGeometry().width, cleanWidth);

    // Back to neither: the bare clock returns.
    view.setIdleBadge(0, false);
    EXPECT_DOUBLE_EQ(view.drawnGeometry().width, cleanWidth);
}

TEST(IslandPointerTest, CollapsedSingleMediaKeepsTheWideChipWithTheHubGrid)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing yang sangat panjang";
    IslandSlots slots;
    slots.primary = &media;

    view.setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    // density.1: media alone keeps the wide chip (pad 4, art 20, title <= 152,
    // EQ 20x13) with the hairline divider and the Hub Grid pill at the end.
    ASSERT_EQ(view.barPlan().items.size(), 1u);
    EXPECT_FALSE(view.barPlan().compactMedia);
    EXPECT_FALSE(view.barPlan().compactMediaChip);
    ASSERT_EQ(view.barChips().size(), 1u);
    const double maxChip = 2 * kBarMediaChipPadH + IslandMetrics::kCollapsedIconSize + kBarIconGap
                         + IslandMetrics::kBarTitleMaxWidth + kBarTitleWaveGap
                         + IslandMetrics::kBarWaveformWidth;
    EXPECT_LE(view.barChips().front().width, maxChip);
    EXPECT_DOUBLE_EQ(view.barIcons().front().width, IslandMetrics::kCollapsedIconSize);
    EXPECT_DOUBLE_EQ(view.barWaveRect().width, IslandMetrics::kBarWaveformWidth);
    EXPECT_DOUBLE_EQ(view.barWaveRect().height, IslandMetrics::kBarWaveformHeight);
    EXPECT_DOUBLE_EQ(view.barDividerRect().width, 1.0);
    EXPECT_DOUBLE_EQ(view.barDividerRect().height, kBarDividerHeight);
    EXPECT_GE(view.barDividerRect().x, view.barChips().front().right());
    EXPECT_DOUBLE_EQ(view.hubGridRect().width, kHubGridSize);
    EXPECT_DOUBLE_EQ(view.hubGridRect().height, kHubGridSize);
    EXPECT_GE(view.hubGridRect().x, view.clockRect().right());
    EXPECT_LE(view.hubGridRect().right(), width);
}

TEST(IslandPointerTest, CollapsedTwoTasksKeepTheCompactMediaChip)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing yang sangat panjang";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 42.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;

    view.setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    // density.2: the media chip stays a chip (art 18, title <= 86, EQ 16),
    // never the dense play-ring.
    ASSERT_EQ(view.barPlan().items.size(), 2u);
    EXPECT_FALSE(view.barPlan().compactMedia);
    EXPECT_TRUE(view.barPlan().compactMediaChip);
    ASSERT_GE(view.barChips().size(), 2u);
    const ui::RectF &mediaChip = view.barChips().front();
    const double maxChip = 2 * kBarChipPadH + kBarCompactArt + kBarIconGap
                         + kBarCompactTitleMax + kBarTitleWaveGap + kBarCompactWaveWidth;
    EXPECT_LE(mediaChip.width, maxChip);
    EXPECT_GT(mediaChip.width, 2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize);
    EXPECT_DOUBLE_EQ(view.barIcons().front().width, kBarCompactArt);
    EXPECT_DOUBLE_EQ(view.barWaveRect().width, kBarCompactWaveWidth);
    EXPECT_DOUBLE_EQ(view.barWaveRect().height, IslandMetrics::kBarWaveformHeight);
    EXPECT_GT(view.hubGridRect().width, 0.0);
}

TEST(IslandPointerTest, CollapsedThreeTasksShrinkMediaToThePlayRing)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "iPhone 75 JUTA!!! Unboxing yang sangat panjang";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 42.0;
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 68.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;
    slots.overflow = {&copy};

    view.setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    // density.3plus: the 26 px play-ring, two task chips and +N = total - 2.
    EXPECT_TRUE(view.barPlan().compactMedia);
    EXPECT_EQ(view.barPlan().items.size(), 2u);
    EXPECT_EQ(view.barPlan().overflowCount, 1);
    ASSERT_FALSE(view.barChips().empty());
    EXPECT_DOUBLE_EQ(view.barChips().front().width,
                     2 * kBarChipPadH + IslandMetrics::kBarMediaRingSize);
    EXPECT_DOUBLE_EQ(view.barIcons().front().width, IslandMetrics::kBarMediaRingSize);
    EXPECT_DOUBLE_EQ(view.barWaveRect().width, 0.0);
    EXPECT_GT(view.barOverflowRect().width, 0.0);
    // The +N pill is text only: no 16 px progress ring before the count.
    EXPECT_LT(view.barOverflowRect().width,
              2 * kBarChipPadH + IslandMetrics::kBarRingSize + kBarPercentGap);
    EXPECT_GT(view.hubGridRect().width, 0.0);
    EXPECT_LE(view.hubGridRect().right(), width);
}

TEST(IslandPointerTest, HubGridPillOpensTheHubWithoutOpeningACard)
{
    testApplication();
    PointerIslandView view;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 42.0;
    IslandSlots slots;
    slots.primary = &media;
    slots.secondary = &download;

    view.setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    view.setAvailableWidth(1440.0);
    view.setSlots(slots);
    view.setActivity(media, false);
    view.setExpanded(false, false);
    const double width = view.drawnGeometry().width;
    view.setGeometry(ui::RectF{0, 0, width, IslandMetrics::kCollapsedHeight});
    view.layoutNow();

    bool hubOpened = false;
    bool pressed = false;
    bool overflowTaken = false;
    view.onOpenHub = [&] { hubOpened = true; };
    view.onPressed = [&] { pressed = true; };
    view.onOverflowTaken = [&] { overflowTaken = true; };
    const ui::RectF grid = view.hubGridRect();
    ASSERT_GT(grid.width, 0.0);
    view.pressAt({grid.x + grid.width / 2.0, grid.y + grid.height / 2.0});
    EXPECT_TRUE(hubOpened);
    EXPECT_FALSE(pressed);
    EXPECT_FALSE(overflowTaken);
}

// --- IdleHubTab & notification grouping (Plan 2D) ---

TEST(IslandHubTabTest, tabIdsRoundTrip)
{
    EXPECT_STREQ(idleHubTabId(IdleHubTab::Ringkasan), "ringkasan");
    EXPECT_STREQ(idleHubTabId(IdleHubTab::Notifikasi), "notifikasi");
    EXPECT_STREQ(idleHubTabId(IdleHubTab::Kalender), "kalender");
    // The hub's "tab:<id>" callback payload selects the matching enum value.
    EXPECT_EQ(idleHubTabFromId(idleHubTabId(IdleHubTab::Ringkasan)), IdleHubTab::Ringkasan);
    EXPECT_EQ(idleHubTabFromId(idleHubTabId(IdleHubTab::Notifikasi)), IdleHubTab::Notifikasi);
    EXPECT_EQ(idleHubTabFromId(idleHubTabId(IdleHubTab::Kalender)), IdleHubTab::Kalender);
    // An unknown id falls back to the summary tab, never a crash.
    EXPECT_EQ(idleHubTabFromId("salah"), IdleHubTab::Ringkasan);
}

TEST(IslandHubTabTest, groupsNotificationsByAppPreservingOrder)
{
    std::vector<IslandHubNotification> notifications = {
        {"icon-a", "Pesan baru", "Halo", "12:01"},
        {"icon-b", "Update siap", "1 paket", "12:02"},
        {"icon-a", "Pesan lagi", "Lagi", "12:03"},
        {"icon-c", "Catatan", "", "12:04"},
        {"icon-a", "Pesan ketiga", "Ok", "12:05"},
    };
    const auto groups = islandGroupHubNotifications(notifications);
    ASSERT_EQ(groups.size(), 3u);
    // First-seen order: a, b, c.
    EXPECT_EQ(groups[0].appIcon, "icon-a");
    EXPECT_EQ(groups[1].appIcon, "icon-b");
    EXPECT_EQ(groups[2].appIcon, "icon-c");
    // Counts per app: 3, 1, 1.
    EXPECT_EQ(groups[0].items.size(), 3u);
    EXPECT_EQ(groups[1].items.size(), 1u);
    EXPECT_EQ(groups[2].items.size(), 1u);
    // The pointers point at the flat stack's real rows, in order.
    EXPECT_EQ(groups[0].items[0]->body, "Halo");
    EXPECT_EQ(groups[0].items[2]->body, "Ok");
    EXPECT_EQ(groups[2].items[0]->title, "Catatan");
}

TEST(IslandHubTabTest, emptyStackHasNoGroups)
{
    EXPECT_TRUE(islandGroupHubNotifications({}).empty());
}

TEST(IslandHubTabTest, groupsByAppNameAndSupportsExpandCollapseClear)
{
    std::vector<IslandHubNotification> notifications = {
        {"slack-icon", "Chat", "Pesan a", "12:01", "Slack"},
        {"slack-icon", "Chat", "Pesan b", "12:02", "Slack"},
        {"mail-icon", "Surel", "Tagihan", "12:03", "Email"},
        {"slack-icon", "Chat", "Pesan c", "12:04", "Slack"},
    };
    const auto groups = islandGroupHubNotifications(notifications);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].appName, "Slack");
    EXPECT_EQ(groups[0].items.size(), 3u);
    EXPECT_EQ(groups[1].appName, "Email");
    EXPECT_EQ(groups[1].items.size(), 1u);

    // Expand/collapse: click an open multi-item group toggles it; a single
    // item group never expands; clicking another group opens only that one.
    EXPECT_EQ(islandToggleHubGroup(-1, 0, 3), 0);
    EXPECT_EQ(islandToggleHubGroup(0, 0, 3), -1);
    EXPECT_EQ(islandToggleHubGroup(-1, 1, 1), -1);
    EXPECT_EQ(islandToggleHubGroup(0, 1, 2), 1);

    // Clear per-group leaves the other apps' rows intact; clear all empties.
    const auto afterClearSlack = islandRemoveHubGroup(notifications, "Slack");
    ASSERT_EQ(afterClearSlack.size(), 1u);
    EXPECT_EQ(afterClearSlack[0].appName, "Email");
    const auto afterClearAll = islandRemoveHubGroup(afterClearSlack, "Email");
    EXPECT_TRUE(afterClearAll.empty());
}

TEST(IslandHubTabTest, notificationTextStopsBeforeTheRowActionButtons)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    view.setActivity(clock, false);
    view.setAvailableWidth(1440);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 740, 310});

    IslandIdleHubData data;
    data.clockTime = "12:34";
    data.clockDate = "Jum 1 Jan";
    data.tab = IdleHubTab::Ringkasan;
    data.unreadCount = 1;
    data.notifications = {{"mail", "Rapat desain pukul 10:00",
                           "Ruang rapat lantai 3 · 45 menit bersama tim desain", "09:42", "Email"}};
    view.setIdleHubData(data);
    view.layoutNow();

    const IslandIdleHub &hub = view.idleHub();
    ASSERT_GT(hub.notifRowCount(), 0u);
    ASSERT_TRUE(hub.notifRow(0)->isVisible());
    ASSERT_TRUE(hub.notifBody(0)->isVisible());
    const ui::RectF open = hub.notifOpenButton(0)->geometry();
    const ui::RectF body = hub.notifBody(0)->geometry();
    const ui::RectF title = hub.notifTitle(0)->geometry();

    // The body and title elide inside the row instead of running under the
    // open / clear buttons.
    EXPECT_GT(body.width, 0);
    EXPECT_LE(body.x + body.width, open.x + 0.001);
    EXPECT_LE(title.x + title.width, open.x + 0.001);
}

TEST(IslandHubTabTest, ringkasanLiveTasksKeepTheRowSlots)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    view.setActivity(clock, false);
    view.setAvailableWidth(1440);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 740, 310});

    IslandIdleHubData data;
    data.clockTime = "12:34";
    data.clockDate = "Jum 1 Jan";
    data.tab = IdleHubTab::Ringkasan;
    data.mediaTitle = "Lampu Kuning";
    data.mediaArtist = "Ellis Sekar";
    data.mediaLength = 214.0;
    data.mediaPosition = 84.0;
    data.liveTasks = {{"download-bayu", "bayu-os-1.2.iso", 42.0, false},
                      {"recording", "Merekam layar", 100.0, true, 42.0}};
    view.setIdleHubData(data);
    view.layoutNow();

    const IslandIdleHub &hub = view.idleHub();
    const ui::RectF card = hub.nowPlayingRect();
    const ui::RectF art = hub.mediaArtRect();
    const ui::RectF eq = hub.mediaEqRect();
    EXPECT_DOUBLE_EQ(art.width, 52.0);
    EXPECT_DOUBLE_EQ(art.height, 52.0);
    EXPECT_DOUBLE_EQ(eq.width, 20.0);
    EXPECT_DOUBLE_EQ(eq.height, 13.0);
    EXPECT_LE(eq.x + eq.width, card.x + card.width + 0.001);
    EXPECT_FALSE(hub.mediaPlayLast()->isVisible());

    // Each 34 px live-task row keeps its title clear of the status text, and
    // the cancel pill clear of both, centred vertically in the row.
    ASSERT_EQ(hub.liveTaskRects().size(), 2u);
    ASSERT_EQ(hub.liveTaskCancelRects().size(), 2u);
    for (size_t i = 0; i < hub.liveTaskRects().size(); ++i) {
        const ui::RectF row = hub.liveTaskRects()[i];
        const ui::RectF pill = hub.liveTaskCancelRects()[i];
        const ui::RectF title = hub.liveTaskTitle(i)->geometry();
        EXPECT_DOUBLE_EQ(row.height, 34.0);
        EXPECT_TRUE(hub.liveTaskCancel(i)->isVisible());
        EXPECT_GT(title.width, 0.0);
        EXPECT_LE(title.x + title.width, pill.x + 0.001);
        EXPECT_LE(pill.x + pill.width, row.x + row.width + 0.001);
        EXPECT_DOUBLE_EQ(pill.y + pill.height / 2.0, row.y + row.height / 2.0);
    }
    // The strip's last row ends on the column's own bottom edge, level with
    // the calendar card's.
    const ui::RectF lastRow = hub.liveTaskRects()[1];
    const ui::RectF calendar = hub.calendarCardRect();
    EXPECT_DOUBLE_EQ(lastRow.y + lastRow.height, calendar.y + calendar.height);

    // The pill cancels through the island's activity dispatcher.
    data.liveTasks[0].actionId = "cancel";
    view.setIdleHubData(data);
    view.layoutNow();
    std::string takenId, takenAction;
    view.onHubTaskAction = [&](const std::string &id, const std::string &actionId) {
        takenId = id;
        takenAction = actionId;
    };
    hub.liveTaskCancel(0)->onTaken();
    EXPECT_EQ(takenId, "download-bayu");
    EXPECT_EQ(takenAction, "cancel");

    // The empty state's CTA sits under the copy, inside the card, and the
    // active card's equalizer is gone.
    IslandIdleHubData empty = data;
    empty.mediaTitle.clear();
    empty.liveTasks.clear();
    view.setIdleHubData(empty);
    view.layoutNow();
    const ui::RectF emptyCard = hub.nowPlayingRect();
    const ui::RectF cta = hub.mediaPlayLast()->geometry();
    EXPECT_TRUE(hub.mediaPlayLast()->isVisible());
    EXPECT_FALSE(hub.mediaPlayLast()->labelText().empty());
    EXPECT_DOUBLE_EQ(cta.height, 21.0);
    EXPECT_EQ(hub.mediaPlayLast()->pillBorder(), 0x2C4C72u);
    EXPECT_GE(cta.y, emptyCard.y);
    EXPECT_LE(cta.y + cta.height, emptyCard.y + emptyCard.height + 0.001);
    EXPECT_DOUBLE_EQ(hub.mediaEqRect().width, 0.0);
    EXPECT_TRUE(hub.liveTaskRects().empty());
}

TEST(IslandHubTabTest, notifTabFilterPillsFilterTheGroupedList)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    view.setActivity(clock, false);
    view.setAvailableWidth(1440);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 740, 310});

    IslandIdleHubData data;
    data.clockTime = "12:34";
    data.clockDate = "Jum 1 Jan";
    data.tab = IdleHubTab::Notifikasi;
    data.unreadCount = 3;
    data.notifications = {
        {"chat", "Rani", "Halo, sudah cek aset?", "07:58", "Pesan"},
        {"mail", "Laporan Q4", "Berkas sudah diunggah", "08:15", "Email"},
        {"calendar", "Pengingat", "Jatuh tempo hari ini", "06:00", "Kalender"},
    };
    view.setIdleHubData(data);
    view.layoutNow();

    const auto visibleRows = [&view] {
        size_t rows = 0;
        for (size_t i = 0; i < view.idleHub().notifRowCount(); ++i) {
            if (view.idleHub().notifRow(i)->isVisible())
                ++rows;
        }
        return rows;
    };

    ASSERT_EQ(view.idleHub().filterRects().size(), 3u);
    EXPECT_EQ(visibleRows(), 3u);

    view.idleHub().setNotifFilter(IslandHubNotifFilter::Pesan);
    view.layoutNow();
    ASSERT_EQ(visibleRows(), 1u);
    EXPECT_EQ(view.idleHub().notifTitle(0)->text(), "Pesan");

    view.idleHub().setNotifFilter(IslandHubNotifFilter::Sistem);
    view.layoutNow();
    ASSERT_EQ(visibleRows(), 2u);
    EXPECT_EQ(view.idleHub().notifTitle(0)->text(), "Email");
    EXPECT_EQ(view.idleHub().notifTitle(1)->text(), "Kalender");

    view.idleHub().setNotifFilter(IslandHubNotifFilter::Semua);
    view.layoutNow();
    EXPECT_EQ(visibleRows(), 3u);

    // A filter with no match leaves an empty list (the hub shows its empty
    // state there) instead of a stale row.
    IslandIdleHubData systemOnly = data;
    systemOnly.notifications = {{"mail", "Laporan Q4", "Berkas sudah diunggah", "08:15", "Email"}};
    view.idleHub().setNotifFilter(IslandHubNotifFilter::Pesan);
    view.setIdleHubData(systemOnly);
    view.layoutNow();
    EXPECT_EQ(visibleRows(), 0u);
}

TEST(IslandHubTabTest, selectingSegmentTabsThroughViewUpdatesActiveState)
{
    testApplication();
    PointerIslandView view;
    IslandActivity clock;
    clock.id = "clock";
    clock.title = "12:34";
    clock.priority = 5;
    view.setActivity(clock, false);
    view.setAvailableWidth(1440);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 740, 310});

    IslandIdleHubData data;
    data.clockTime = "12:34";
    data.clockDate = "Jum 1 Jan";
    data.batteryPercent = 80;
    data.tab = IdleHubTab::Ringkasan;
    view.setIdleHubData(data);
    view.layoutNow();
    ASSERT_EQ(view.idleHub().tabRects().size(), 3u);

    std::vector<std::string> toggles;
    view.onHubToggle = [&](const std::string &id) { toggles.push_back(id); };

    const auto pressTab = [&](size_t index) {
        const ui::RectF &r = view.idleHub().tabRects()[index];
        view.pressAt({r.x + r.width / 2.0, r.y + r.height / 2.0});
    };
    pressTab(1);
    ASSERT_EQ(toggles.size(), 1u);
    EXPECT_EQ(toggles.back(), "tab:notifikasi");
    data.tab = idleHubTabFromId(toggles.back().substr(4));
    view.setIdleHubData(data);
    view.layoutNow();
    EXPECT_EQ(view.idleHubData().tab, IdleHubTab::Notifikasi);

    pressTab(2);
    ASSERT_EQ(toggles.size(), 2u);
    EXPECT_EQ(toggles.back(), "tab:kalender");
    data.tab = idleHubTabFromId(toggles.back().substr(4));
    view.setIdleHubData(data);
    view.layoutNow();
    EXPECT_EQ(view.idleHubData().tab, IdleHubTab::Kalender);

    pressTab(0);
    ASSERT_EQ(toggles.size(), 3u);
    EXPECT_EQ(toggles.back(), "tab:ringkasan");
    data.tab = idleHubTabFromId(toggles.back().substr(4));
    view.setIdleHubData(data);
    view.layoutNow();
    EXPECT_EQ(view.idleHubData().tab, IdleHubTab::Ringkasan);
}

TEST(IslandPointerTest, DrawerRowPressFocusesAndInlineActionCancelsOnlyThatTask)
{
    testApplication();
    PointerIslandView view;
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    download.actions = {{"Cancel", "", "cancel"}};
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandSlots slots;
    slots.overflow = {&download, &copy};
    const IslandGeometry geo = islandDrawerGeometry(slots);
    view.setSlots(slots);
    view.setActivity(download, false);
    view.setExpansion(IslandExpansion::Drawer);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view.layoutNow();

    ASSERT_EQ(view.drawerRowRects().size(), 2u);
    ASSERT_EQ(view.drawerActionRects().size(), 2u);
    EXPECT_EQ(view.drawerRowColors()[0], ui::Color::rgb(kDownloadColor));
    EXPECT_EQ(view.drawerRowColors()[1], islandActivitySemantic(copy));

    std::vector<std::string> opened;
    std::vector<std::pair<std::string, std::string>> actions;
    view.onDrawerRowTaken = [&](const std::string &id) { opened.push_back(id); };
    view.onDrawerRowActionTaken = [&](const std::string &id, const std::string &actionId) {
        actions.emplace_back(id, actionId);
    };

    // Clicking the row body (left of the action pill) focuses that card.
    const ui::RectF row = view.drawerRowRects()[1];
    view.pressAt({row.x + 60.0, row.y + row.height / 2.0});
    ASSERT_EQ(opened.size(), 1u);
    EXPECT_EQ(opened.back(), "file-op-copy");
    EXPECT_TRUE(actions.empty());

    // Clicking the row's 20 px close button dismisses that activity alone
    // without opening its card.
    const ui::RectF cancel = view.drawerActionRects()[0];
    EXPECT_DOUBLE_EQ(cancel.width, 20.0);
    EXPECT_DOUBLE_EQ(cancel.height, 20.0);
    view.pressAt({cancel.x + cancel.width / 2.0, cancel.y + cancel.height / 2.0});
    ASSERT_EQ(actions.size(), 1u);
    EXPECT_EQ(actions.back().first, "download-1");
    EXPECT_EQ(actions.back().second, "close");
    const ui::RectF dismiss = view.drawerActionRects()[1];
    view.pressAt({dismiss.x + dismiss.width / 2.0, dismiss.y + dismiss.height / 2.0});
    ASSERT_EQ(actions.size(), 2u);
    EXPECT_EQ(actions.back().first, "file-op-copy");
    EXPECT_EQ(actions.back().second, "close");
    EXPECT_EQ(opened.size(), 1u);
}

TEST(IslandPointerTest, PrivacyCardShowsSemanticSensorColorsAndUsers)
{
    testApplication();
    PointerIslandView view;
    IslandActivity privacy;
    privacy.id = "privacy";
    privacy.kind = IslandActivity::Kind::Status;
    privacy.category = IslandActivity::Category::CriticalAlert;
    privacy.title = "Privacy";
    privacy.subtitle = "Camera and microphone are active";
    privacy.icon = "camera,microphone";
    privacy.cameraUsers = {"Firefox", "Zoom"};
    privacy.microphoneUsers = {"Discord"};
    privacy.priority = 25;
    view.setActivity(privacy, false);
    view.setExpanded(true, false);
    IslandGeometry geo = islandGeometryFor(privacy, true, 0);
    view.setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view.layoutNow();

    ASSERT_EQ(view.privacyRowRects().size(), 2u);
    ASSERT_EQ(view.privacyRowColors().size(), 2u);
    EXPECT_EQ(view.privacyRowColors()[0], ui::Color::rgb(kPrivacyCameraColor));
    EXPECT_EQ(view.privacyRowColors()[1], ui::Color::rgb(kPrivacyMicrophoneColor));
    EXPECT_GT(view.privacyRowRects()[0].width, 0.0);
    EXPECT_GT(view.privacyRowRects()[1].width, 0.0);
    EXPECT_NE(view.privacyDetailText(true).find("Firefox"), std::string::npos);
    EXPECT_NE(view.privacyDetailText(true).find("Zoom"), std::string::npos);
    EXPECT_NE(view.privacyDetailText(false).find("Discord"), std::string::npos);

    // Microphone-only card keeps the amber sensor colour and leaves the
    // camera row empty.
    IslandActivity mic = privacy;
    mic.icon = "microphone";
    mic.cameraUsers.clear();
    view.setActivity(mic, false);
    geo = islandGeometryFor(mic, true, 0);
    view.setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view.layoutNow();
    ASSERT_EQ(view.privacyRowColors().size(), 2u);
    EXPECT_DOUBLE_EQ(view.privacyRowRects()[0].width, 0.0);
    EXPECT_GT(view.privacyRowRects()[1].width, 0.0);
    EXPECT_EQ(view.privacyRowColors()[1], ui::Color::rgb(kPrivacyMicrophoneColor));
}

TEST(IslandPointerTest, RecordingCardShowsElapsedTimerAndCoralStopAction)
{
    testApplication();
    PointerIslandView view;
    IslandActivity recording;
    recording.id = "recording";
    recording.kind = IslandActivity::Kind::Status;
    recording.title = "Recording screen";
    recording.subtitle = "Bayu screen recorder";
    recording.position = 83.0;
    recording.accent = kRecordingColor;
    recording.actions = {{"Stop", "", "stop"}};
    recording.priority = 40;
    view.setActivity(recording, false);
    view.setExpanded(true, false);
    const IslandGeometry geo = islandGeometryFor(recording, true, 0);
    view.setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view.layoutNow();

    EXPECT_NE(view.subtitleText().find("01:23"), std::string::npos);
    bool foundStop = false;
    for (const auto *action : actionViews(&view)) {
        if (!action->isVisible())
            continue;
        if (action->labelText() != "Hentikan Rekaman")
            continue;
        foundStop = true;
        EXPECT_EQ(action->fill(), kRecordingColor);
        EXPECT_EQ(action->fill(), 0xFF5C6Du);
    }
    EXPECT_TRUE(foundStop);
}

TEST(IslandHubTest, idleHubGeometryMatchesSpecV3)
{
    // The spec's 740 × 310 base, fully preserved on a large display.
    const IslandGeometry wide = islandIdleHubGeometry(1920, 1080);
    EXPECT_DOUBLE_EQ(wide.width, 740.0);
    EXPECT_DOUBLE_EQ(wide.height, 310.0);
    // A narrow display shrinks both dimensions instead of overflowing.
    const IslandGeometry narrow = islandIdleHubGeometry(600, 900);
    EXPECT_LE(narrow.width, 600.0 - 24.0);
    EXPECT_LT(narrow.height, 310.0);
    // A short display shrinks the height (and the width with it).
    const IslandGeometry shortDisplay = islandIdleHubGeometry(1920, 300);
    EXPECT_LE(shortDisplay.height, 300.0 - 24.0);
    EXPECT_LT(shortDisplay.width, 740.0);
    // Unknown dimensions keep the spec base.
    const IslandGeometry unknown = islandIdleHubGeometry(0, 0);
    EXPECT_DOUBLE_EQ(unknown.width, 740.0);
    EXPECT_DOUBLE_EQ(unknown.height, 310.0);
}

namespace {
constexpr double kRectEps = 0.01;

bool rectInside(const ui::RectF &inner, const ui::RectF &outer)
{
    return inner.x >= outer.x - kRectEps && inner.y >= outer.y - kRectEps
            && inner.x + inner.width <= outer.x + outer.width + kRectEps
            && inner.y + inner.height <= outer.y + outer.height + kRectEps;
}

bool rectsOverlap(const ui::RectF &a, const ui::RectF &b)
{
    return a.x < b.x + b.width - kRectEps && b.x < a.x + a.width - kRectEps
            && a.y < b.y + b.height - kRectEps && b.y < a.y + a.height - kRectEps;
}

bool rectsDisjoint(const ui::RectF &a, const ui::RectF &b)
{
    return !rectsOverlap(a, b);
}

PointF rectCenter(const ui::RectF &r)
{
    return {r.x + r.width / 2.0, r.y + r.height / 2.0};
}

void clickRect(PointerIslandView &view, const ui::RectF &rect)
{
    const PointF centre = rectCenter(rect);
    view.pressAt(centre);
    view.releaseAt(centre);
    view.layoutNow();
}

PointerIslandView &prepareIdleHubView(PointerIslandView &view, IslandIdleHubData &data)
{
    testApplication();
    IslandActivity clock;
    clock.id = "clock";
    view.setActivity(clock, false);
    view.setAvailableWidth(1440);
    view.setExpansion(IslandExpansion::IdleHub);
    view.setExpanded(true, false);
    view.setGeometry(ui::RectF{0, 0, 740, 310});
    data.clockTime = "12:34";
    data.clockDate = "Sab 2 Jan";
    data.calYear = 2027;
    data.calMonth = 1;
    data.todayYear = 2027;
    data.todayMonth = 1;
    data.todayDay = 2;
    view.setIdleHubData(data);
    view.layoutNow();
    return view;
}
} // namespace

TEST(IslandHubTabTest, miniCalendarHeaderFooterAndMonthNavUseRealPointerClicks)
{
    PointerIslandView view;
    IslandIdleHubData data;
    data.tab = IdleHubTab::Ringkasan;
    prepareIdleHubView(view, data);

    const IslandIdleHub &hub = view.idleHub();
    const ui::RectF card = hub.calendarCardRect();
    ASSERT_GT(card.width, 0.0);
    ASSERT_GT(card.height, 0.0);

    static const char *const kDays[] = {"Mg", "Sn", "Sl", "Rb", "Km", "Jm", "Sb"};
    for (int i = 0; i < 7; ++i) {
        ASSERT_TRUE(hub.weekdayLabel(i)->isVisible());
        EXPECT_EQ(hub.weekdayLabel(i)->text(), kDays[i]);
        const ui::RectF wd = hub.weekdayLabel(i)->geometry();
        EXPECT_TRUE(rectInside(wd, card));
        // The weekday header sits exactly over its date column.
        const ui::RectF cell = hub.dateCell(i)->geometry();
        EXPECT_NEAR(wd.x + wd.width / 2.0, cell.x + cell.width / 2.0, 0.01);
    }
    EXPECT_EQ(hub.monthLabel()->text(), "JANUARI 2027");
    EXPECT_TRUE(rectInside(hub.monthLabel()->geometry(), card));
    EXPECT_TRUE(rectInside(hub.calPrevButton()->geometry(), card));
    EXPECT_TRUE(rectInside(hub.calNextButton()->geometry(), card));
    EXPECT_TRUE(rectsDisjoint(hub.monthLabel()->geometry(), hub.calPrevButton()->geometry()));
    EXPECT_TRUE(rectsDisjoint(hub.calPrevButton()->geometry(), hub.calNextButton()->geometry()));

    for (int i = 0; i < 42; ++i) {
        const ui::RectF cell = hub.dateCell(i)->geometry();
        EXPECT_TRUE(rectInside(cell, card));
        for (int j = i + 1; j < 42; ++j)
            EXPECT_TRUE(rectsDisjoint(cell, hub.dateCell(j)->geometry()));
    }
    const ui::RectF focusButton = hub.focusButton()->geometry();
    EXPECT_TRUE(rectInside(focusButton, card));
    EXPECT_TRUE(rectInside(hub.footerLabel()->geometry(), focusButton));
    EXPECT_TRUE(rectInside(hub.focusLabel()->geometry(), focusButton));
    EXPECT_TRUE(rectsDisjoint(hub.footerLabel()->geometry(), hub.focusLabel()->geometry()));
    EXPECT_EQ(hub.focusLabel()->text(), "Fokus →");
    EXPECT_EQ(hub.footerLabel()->text(), "2 Januari 2027");
    EXPECT_FALSE(rectsOverlap(card, ui::RectF{}));
    for (int i = 0; i < 42; ++i)
        EXPECT_TRUE(rectsDisjoint(hub.dateCell(i)->geometry(), focusButton));

    // Real pointer clicks on the month navigation centres change the month
    // (and roll the year over December/January) without collapsing the hub.
    clickRect(view, hub.calPrevButton()->geometry());
    EXPECT_EQ(view.idleHubData().calMonth, 12);
    EXPECT_EQ(view.idleHubData().calYear, 2026);
    EXPECT_EQ(hub.monthLabel()->text(), "DESEMBER 2026");
    clickRect(view, hub.calNextButton()->geometry());
    EXPECT_EQ(view.idleHubData().calMonth, 1);
    EXPECT_EQ(view.idleHubData().calYear, 2027);
    clickRect(view, hub.calNextButton()->geometry());
    EXPECT_EQ(view.idleHubData().calMonth, 2);
    EXPECT_EQ(view.idleHubData().calYear, 2027);

    // "Fokus →" navigates to the Kalender tab through a real pointer click.
    std::string toggleId;
    view.onHubToggle = [&](const std::string &id) { toggleId = id; };
    clickRect(view, focusButton);
    EXPECT_EQ(toggleId, "tab:kalender");
    EXPECT_EQ(view.idleHubData().tab, IdleHubTab::Kalender);
    EXPECT_EQ(view.idleHub().tab(), IdleHubTab::Kalender);
}

TEST(IslandHubTabTest, kalenderTabAgendaFocusTimerAndBoundsRespondToRealPointerClicks)
{
    PointerIslandView view;
    IslandIdleHubData data;
    data.tab = IdleHubTab::Kalender;
    data.agendaItems = {
        {"09:30", "Rapat desain mingguan"},
        {"14:00", "Review aset Dynamic Island"},
    };
    prepareIdleHubView(view, data);

    const IslandIdleHub &hub = view.idleHub();
    const ui::RectF card = hub.calendarCardRect();
    ASSERT_GT(card.width, 0.0);
    EXPECT_EQ(hub.monthLabel()->text(), "JANUARI 2027");
    static const char *const kDays[] = {"Mg", "Sn", "Sl", "Rb", "Km", "Jm", "Sb"};
    for (int i = 0; i < 7; ++i) {
        ASSERT_TRUE(hub.weekdayLabel(i)->isVisible());
        EXPECT_EQ(hub.weekdayLabel(i)->text(), kDays[i]);
        EXPECT_TRUE(rectInside(hub.weekdayLabel(i)->geometry(), card));
        const ui::RectF cell = hub.dateCell(i)->geometry();
        EXPECT_NEAR(hub.weekdayLabel(i)->geometry().x + hub.weekdayLabel(i)->geometry().width / 2.0,
                    cell.x + cell.width / 2.0, 0.01);
    }
    for (int i = 0; i < 42; ++i) {
        const ui::RectF cell = hub.dateCell(i)->geometry();
        EXPECT_TRUE(rectInside(cell, card));
        for (int j = i + 1; j < 42; ++j)
            EXPECT_TRUE(rectsDisjoint(cell, hub.dateCell(j)->geometry()));
    }
    EXPECT_TRUE(rectInside(hub.calPrevButton()->geometry(), card));
    EXPECT_TRUE(rectInside(hub.calNextButton()->geometry(), card));
    EXPECT_TRUE(rectsDisjoint(hub.monthLabel()->geometry(), hub.calPrevButton()->geometry()));

    // The right column's agenda card: heading + two rows, all inside and
    // non-overlapping.
    const ui::RectF agendaCard = hub.agendaCardRect();
    const ui::RectF timerCard = hub.focusTimerCardRect();
    ASSERT_GT(agendaCard.width, 0.0);
    ASSERT_GT(timerCard.width, 0.0);
    EXPECT_TRUE(rectsDisjoint(agendaCard, timerCard));
    EXPECT_TRUE(rectsDisjoint(card, agendaCard));
    EXPECT_TRUE(rectsDisjoint(card, timerCard));
    EXPECT_EQ(hub.agendaTitleLabel()->text(), "AGENDA · 2 JANUARI 2027");
    EXPECT_TRUE(hub.agendaTitleLabel()->isVisible());
    EXPECT_TRUE(rectInside(hub.agendaTitleLabel()->geometry(), agendaCard));
    ASSERT_EQ(hub.agendaRowRects().size(), 2u);
    for (int i = 0; i < 2; ++i) {
        const ui::RectF row = hub.agendaRowRects()[size_t(i)];
        EXPECT_TRUE(rectInside(row, agendaCard));
        EXPECT_TRUE(rectsDisjoint(row, hub.agendaTitleLabel()->geometry()));
        EXPECT_TRUE(hub.agendaTimeLabel(i)->isVisible());
        EXPECT_TRUE(hub.agendaItemTitle(i)->isVisible());
        EXPECT_FALSE(hub.agendaTimeLabel(i)->text().empty());
        EXPECT_FALSE(hub.agendaItemTitle(i)->text().empty());
        EXPECT_TRUE(rectInside(hub.agendaTimeLabel(i)->geometry(), row));
        EXPECT_TRUE(rectInside(hub.agendaItemTitle(i)->geometry(), row));
        EXPECT_TRUE(rectsDisjoint(hub.agendaTimeLabel(i)->geometry(),
                                  hub.agendaItemTitle(i)->geometry()));
        if (i == 1) {
            EXPECT_TRUE(rectsDisjoint(row, hub.agendaRowRects()[0]));
            EXPECT_TRUE(rectsDisjoint(hub.agendaTimeLabel(1)->geometry(),
                                      hub.agendaTimeLabel(0)->geometry()));
        }
    }

    // The focus timer card: label/timer on the left, presets and actions on
    // the right, all inside the card and disjoint.
    EXPECT_EQ(hub.timerLabel()->text(), "SESI FOKUS");
    EXPECT_EQ(hub.timerTextLabel()->text(), "25:00");
    EXPECT_EQ(hub.timerPresetMin(), 25);
    EXPECT_EQ(hub.timerSeconds(), 25 * 60);
    EXPECT_FALSE(hub.timerRunning());
    EXPECT_TRUE(rectInside(hub.timerLabel()->geometry(), timerCard));
    EXPECT_TRUE(rectInside(hub.timerTextLabel()->geometry(), timerCard));
    EXPECT_TRUE(rectsDisjoint(hub.timerLabel()->geometry(), hub.timerTextLabel()->geometry()));
    EXPECT_EQ(hub.timerStartPauseButton()->labelText(), "Mulai");
    EXPECT_EQ(hub.timerResetButton()->labelText(), "Reset");
    std::vector<ui::RectF> controls;
    for (int minutes : {15, 25, 45}) {
        IslandActionView *preset = hub.timerPresetButton(minutes);
        ASSERT_NE(preset, nullptr);
        ASSERT_TRUE(preset->isVisible());
        EXPECT_EQ(preset->labelText(), std::to_string(minutes) + "m");
        const ui::RectF r = preset->geometry();
        EXPECT_TRUE(rectInside(r, timerCard));
        EXPECT_TRUE(rectInside(r, ui::RectF{0, 0, 740, 310}));
        EXPECT_TRUE(rectsDisjoint(r, hub.timerLabel()->geometry()));
        EXPECT_TRUE(rectsDisjoint(r, hub.timerTextLabel()->geometry()));
        for (const ui::RectF &other : controls)
            EXPECT_TRUE(rectsDisjoint(r, other));
        controls.push_back(r);
    }
    for (IslandActionView *action : {hub.timerStartPauseButton(), hub.timerResetButton()}) {
        ASSERT_TRUE(action->isVisible());
        const ui::RectF r = action->geometry();
        EXPECT_TRUE(rectInside(r, timerCard));
        EXPECT_TRUE(rectInside(r, ui::RectF{0, 0, 740, 310}));
        EXPECT_TRUE(rectsDisjoint(r, hub.timerLabel()->geometry()));
        EXPECT_TRUE(rectsDisjoint(r, hub.timerTextLabel()->geometry()));
        for (const ui::RectF &other : controls)
            EXPECT_TRUE(rectsDisjoint(r, other));
        controls.push_back(r);
    }

    // Real pointer clicks on the preset pills, start/pause and reset change
    // the timer state and its label/readout.
    clickRect(view, hub.timerPresetButton(15)->geometry());
    EXPECT_EQ(hub.timerPresetMin(), 15);
    EXPECT_EQ(hub.timerSeconds(), 15 * 60);
    EXPECT_EQ(hub.timerTextLabel()->text(), "15:00");
    EXPECT_FALSE(hub.timerRunning());
    clickRect(view, hub.timerPresetButton(45)->geometry());
    EXPECT_EQ(hub.timerPresetMin(), 45);
    EXPECT_EQ(hub.timerSeconds(), 45 * 60);
    EXPECT_EQ(hub.timerTextLabel()->text(), "45:00");
    clickRect(view, hub.timerStartPauseButton()->geometry());
    EXPECT_TRUE(hub.timerRunning());
    EXPECT_EQ(hub.timerStartPauseButton()->labelText(), "Jeda");
    clickRect(view, hub.timerStartPauseButton()->geometry());
    EXPECT_FALSE(hub.timerRunning());
    EXPECT_EQ(hub.timerStartPauseButton()->labelText(), "Mulai");
    clickRect(view, hub.timerStartPauseButton()->geometry());
    clickRect(view, hub.timerResetButton()->geometry());
    EXPECT_FALSE(hub.timerRunning());
    EXPECT_EQ(hub.timerSeconds(), 45 * 60);
    EXPECT_EQ(hub.timerTextLabel()->text(), "45:00");
    clickRect(view, hub.timerPresetButton(25)->geometry());
    EXPECT_EQ(hub.timerPresetMin(), 25);
    EXPECT_EQ(hub.timerTextLabel()->text(), "25:00");

    // A real pointer click on a date selects it and updates the agenda title.
    // In January 2027 the 15th is index 5 (Friday) + 14 = 19.
    const int day15 = 5 + 14;
    ASSERT_EQ(hub.dateCell(day15)->text(), "15");
    clickRect(view, hub.dateCell(day15)->geometry());
    EXPECT_EQ(hub.selectedDay(), 15);
    EXPECT_EQ(hub.selectedCell(), day15);
    EXPECT_EQ(hub.agendaTitleLabel()->text(), "AGENDA · 15 JANUARI 2027");

    // The full calendar's own month navigation responds to pointer clicks.
    clickRect(view, hub.calPrevButton()->geometry());
    EXPECT_EQ(view.idleHubData().calMonth, 12);
    EXPECT_EQ(view.idleHubData().calYear, 2026);
    EXPECT_EQ(hub.monthLabel()->text(), "DESEMBER 2026");
    clickRect(view, hub.calNextButton()->geometry());
    EXPECT_EQ(view.idleHubData().calMonth, 1);
    EXPECT_EQ(view.idleHubData().calYear, 2027);
}

TEST(IslandPointerTest, DownloadAndFileOpsCardsPolishLayoutAndRouteRealClicks)
{
    testApplication();

    const auto verifyCard = [](IslandActivity activity, const std::string &expectedMeta,
                               const std::vector<std::pair<std::string, std::string>> &expected,
                               bool expectProgress) {
        struct Root final : ui::View
        {
            PointerIslandView *island = nullptr;
            Root() { island = addChild<PointerIslandView>(); }
        };
        const IslandGeometry geo = islandGeometryFor(activity, true, 0);
        EXPECT_DOUBLE_EQ(geo.width, IslandMetrics::kExpandedWidth);
        // Live Activity shell: 14*2 + 40 = 68 px on error; active/complete add
        // the 12 px gap + 3 px track = 83 px.
        const double expectedHeight = 2 * IslandMetrics::kTransferCardPadV
                + IslandMetrics::kTransferCardBadge
                + (expectProgress ? IslandMetrics::kTransferCardGap
                                        + IslandMetrics::kTransferCardProgressHeight
                                  : 0.0);
        EXPECT_DOUBLE_EQ(geo.height, expectedHeight);
        EXPECT_DOUBLE_EQ(geo.height, expectProgress ? 83.0 : 68.0);
        EXPECT_DOUBLE_EQ(geo.radius, 18.0);

        ui::Window window;
        auto root = std::make_unique<Root>();
        PointerIslandView *view = root->island;
        window.setContentView(std::move(root));
        window.resize({geo.width, geo.height});
        view->setClockText(islandClockChipText("Sab 2 Jan  06:23"));
        IslandSlots slots;
        slots.primary = &activity;
        view->setSlots(slots);
        view->setActivity(activity, false);
        view->setExpansion(IslandExpansion::Card);
        view->setExpanded(true, false);
        view->setGeometry(ui::RectF{0, 0, geo.width, geo.height});
        view->layoutNow();
        window.grab();
        view->layoutNow();

        std::vector<const IslandActionView *> buttons;
        for (const auto *action : actionViews(view)) {
            if (action->isVisible() && action->isEnabled() && action->geometry().width > 0)
                buttons.push_back(action);
        }
        ASSERT_EQ(buttons.size(), expected.size());
        const bool active = expectProgress && !islandTransferComplete(activity);
        for (size_t i = 0; i < expected.size(); ++i) {
            const IslandActionView *button = nullptr;
            for (const auto *candidate : buttons) {
                if (candidate->labelText() == expected[i].first)
                    button = candidate;
            }
            ASSERT_NE(button, nullptr) << expected[i].first;
            EXPECT_EQ(button->pillBorder(), 0u);
            // Every transfer control — pause/resume, cancel, open-folder, close
            // — is a 32 px borderless circular icon button.
            EXPECT_DOUBLE_EQ(button->geometry().width, IslandMetrics::kTransferCardButton);
            EXPECT_DOUBLE_EQ(button->geometry().height, IslandMetrics::kTransferCardButton);
            if (expected[i].second == "open-folder" || expected[i].second == "close") {
                // Explicit contract for the two standalone icon circles: no
                // text pill fallback, exactly 32 x 32 px.
                EXPECT_DOUBLE_EQ(button->geometry().width, 32.0);
                EXPECT_DOUBLE_EQ(button->geometry().height, 32.0);
            }
            if (!active) {
                const bool primaryAction = expected[i].second == "open-folder";
                EXPECT_EQ(button->fill(), primaryAction ? kMediaColor : 0xFFFFFFu);
            }
        }

        // Single 40 px row: circular ring badge | dense two-line title/meta |
        // right controls; the 3 px track sits 12 px below on active/complete,
        // and is omitted on error. No close button, clock, hero or footer.
        const ui::RectF card{0, 0, geo.width, geo.height};
        const ui::RectF icon = view->iconRect();
        const ui::RectF title = view->titleRect();
        const ui::RectF subtitle = view->subtitleRect();
        const ui::RectF progress = view->scrubberRect();
        // Horizontal padding is measured from the inner body rect, inside the
        // 12 px shoulder inset on each side: 12 + 18 = 30 px from the card edge.
        const double inset = IslandMetrics::kExpandedShoulderRadius
                           + IslandMetrics::kTransferCardPadH;
        EXPECT_DOUBLE_EQ(inset, 30.0);
        EXPECT_DOUBLE_EQ(icon.width, IslandMetrics::kTransferCardBadge);
        EXPECT_DOUBLE_EQ(icon.height, IslandMetrics::kTransferCardBadge);
        EXPECT_DOUBLE_EQ(icon.x, inset);
        EXPECT_DOUBLE_EQ(icon.y, IslandMetrics::kTransferCardPadV);
        EXPECT_DOUBLE_EQ(view->clockRect().width, 0.0);
        EXPECT_DOUBLE_EQ(view->closeRect().width, 0.0);
        EXPECT_TRUE(view->heroMetricText().empty());
        EXPECT_TRUE(view->footerInfoText().empty());
        EXPECT_DOUBLE_EQ(view->percentRect().width, 0.0);
        EXPECT_DOUBLE_EQ(view->footerInfoRect().width, 0.0);
        EXPECT_EQ(view->subtitleText(), expectedMeta);
        EXPECT_GT(title.width, 0.0);
        EXPECT_GT(subtitle.width, 0.0);
        EXPECT_NEAR(title.x, icon.x + icon.width + 12.0, 0.01);
        EXPECT_NEAR(subtitle.x, title.x, 0.01);
        EXPECT_NEAR(subtitle.width, title.width, 0.01);
        EXPECT_LE(title.y + title.height, subtitle.y);
        EXPECT_GE(subtitle.y + subtitle.height, icon.y);
        EXPECT_LE(subtitle.y + subtitle.height, icon.y + icon.height);
        double rightmost = 0.0;
        for (const auto *button : buttons)
            rightmost = std::max(rightmost,
                                 button->geometry().x + button->geometry().width);
        EXPECT_NEAR(card.width - rightmost, inset, 0.01);
        for (const auto *button : buttons) {
            const ui::RectF r = button->geometry();
            EXPECT_NEAR(r.y + r.height / 2.0, icon.y + icon.height / 2.0, 0.01);
            EXPECT_GE(r.x, title.x + title.width);
        }
        if (expectProgress) {
            EXPECT_DOUBLE_EQ(progress.height, IslandMetrics::kTransferCardProgressHeight);
            EXPECT_DOUBLE_EQ(progress.width, geo.width - 2 * inset);
            EXPECT_DOUBLE_EQ(progress.x, inset);
            EXPECT_NEAR(progress.y, icon.y + icon.height + IslandMetrics::kTransferCardGap,
                        0.01);
            const double bottomPad = card.height - (progress.y + progress.height);
            EXPECT_GE(bottomPad, 14.0);
            EXPECT_LE(bottomPad, 16.0);
        } else {
            EXPECT_DOUBLE_EQ(progress.width, 0.0);
            EXPECT_DOUBLE_EQ(progress.height, 0.0);
        }
        std::vector<std::pair<std::string, ui::RectF>> regions = {
            {"icon", icon}, {"title", title}, {"subtitle", subtitle},
        };
        if (expectProgress)
            regions.emplace_back("progress", progress);
        for (const auto *button : buttons)
            regions.emplace_back(button->labelText(), button->geometry());
        for (size_t i = 0; i < regions.size(); ++i) {
            const ui::RectF &r = regions[i].second;
            ASSERT_GT(r.width, 0.0) << regions[i].first;
            ASSERT_GT(r.height, 0.0) << regions[i].first;
            EXPECT_TRUE(rectInside(r, card)) << regions[i].first;
            for (size_t j = i + 1; j < regions.size(); ++j) {
                EXPECT_TRUE(rectsDisjoint(r, regions[j].second))
                        << regions[i].first << " overlaps " << regions[j].first;
            }
        }

        // Real pointer clicks at each control's centre route through the
        // Window hit test and deliver the exact action id to the callback.
        std::vector<std::string> clicked;
        view->onActionTaken = [&](const std::string &id) { clicked.push_back(id); };
        for (size_t i = 0; i < expected.size(); ++i) {
            const IslandActionView *button = nullptr;
            for (const auto *candidate : buttons) {
                if (candidate->labelText() == expected[i].first)
                    button = candidate;
            }
            ASSERT_NE(button, nullptr);
            ui::TestInput::click(window, rectCenter(button->geometry()));
            ASSERT_EQ(clicked.size(), i + 1) << expected[i].first;
            EXPECT_EQ(clicked.back(), expected[i].second);
        }
    };

    IslandActivity download;
    download.id = "download-bayu";
    download.kind = IslandActivity::Kind::Progress;
    download.category = IslandActivity::Category::LiveProgress;
    download.icon = "folder-download";
    download.title = "bayu-os-1.2-desktop-amd64-long-name.iso";
    download.subtitle = "12,4 MB / 29,5 MB · 8,2 MB/dtk · 00:42 tersisa";
    download.progress = 42.0;
    download.actions = {{"Jeda", "", "pause"}, {"Batal", "", "cancel"}};
    verifyCard(download, "42% · 12,4 MB / 29,5 MB · 00:42",
               {{"Jeda", "pause"}, {"Batal", "cancel"}}, true);

    IslandActivity fileOps;
    fileOps.id = "file-op-copy";
    fileOps.kind = IslandActivity::Kind::Progress;
    fileOps.category = IslandActivity::Category::LiveProgress;
    fileOps.icon = "edit-copy";
    fileOps.title = "Menyalin \xE2\x80\x9C" "Laporan Q4.pdf" "\xE2\x80\x9D ke \xE2\x80\x9C" "Arsip" "\xE2\x80\x9D";
    fileOps.subtitle = "812,6 MB / 1,3 GB · 24,5 MB/dtk · 00:18 tersisa";
    fileOps.progress = 68.0;
    fileOps.actions = {{"Lanjutkan", "", "resume"}, {"Batal", "", "cancel"}};
    verifyCard(fileOps, "68% · 812,6 MB / 1,3 GB · 00:18",
               {{"Lanjutkan", "resume"}, {"Batal", "cancel"}}, true);

    IslandActivity error = fileOps;
    error.id = "file-op-error";
    error.icon = "edit-delete";
    error.title = "Menghapus \xE2\x80\x9C" "Berkas Lama" "\xE2\x80\x9D";
    error.subtitle = "Gagal: izin ditolak";
    error.progress = 55.0;
    error.accent = kErrorColor;
    error.actions = {{"Tutup", "", "close"}};
    verifyCard(error, "Gagal: izin ditolak", {{"Tutup", "close"}}, false);

    IslandActivity complete = download;
    complete.title = "bayu-os-1.2.iso";
    complete.subtitle = "29,5 MB · Tersimpan di Unduhan";
    complete.progress = 100.0;
    complete.actions = {{"Buka Folder", "", "open-folder"}};
    verifyCard(complete, "29,5 MB · Tersimpan di Unduhan",
               {{"Buka Folder", "open-folder"}}, true);
}

TEST(IslandPointerTest, RecordingCardMatchesSpecLayoutAndRoutesRealStopClick)
{
    testApplication();
    struct Root final : ui::View
    {
        PointerIslandView *island = nullptr;
        Root() { island = addChild<PointerIslandView>(); }
    };
    IslandActivity recording;
    recording.id = "recording";
    recording.kind = IslandActivity::Kind::Status;
    recording.title = "Recording screen";
    recording.subtitle = "Bayu screen recorder";
    recording.position = 42.0;
    recording.accent = kRecordingColor;
    recording.actions = {{"Stop", "", "stop"}};
    recording.priority = 40;

    const IslandGeometry geo = islandGeometryFor(recording, true, 0);
    EXPECT_DOUBLE_EQ(geo.width, 380.0);
    EXPECT_DOUBLE_EQ(geo.height, 112.0);
    EXPECT_DOUBLE_EQ(geo.radius, 18.0);

    ui::Window window;
    auto root = std::make_unique<Root>();
    PointerIslandView *view = root->island;
    window.setContentView(std::move(root));
    window.resize({geo.width, geo.height});
    view->setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    IslandSlots slots;
    slots.primary = &recording;
    view->setSlots(slots);
    view->setActivity(recording, false);
    view->setExpansion(IslandExpansion::Card);
    view->setExpanded(true, false);
    view->setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view->layoutNow();
    window.grab();
    view->layoutNow();

    const ui::RectF card{0, 0, geo.width, geo.height};
    const double padH = IslandMetrics::kExpandedShoulderRadius + kRecordingCardPadH;
    EXPECT_DOUBLE_EQ(padH, 28.0);
    const ui::RectF icon = view->iconRect();
    const ui::RectF title = view->titleRect();
    const ui::RectF subtitle = view->subtitleRect();
    const ui::RectF eq = view->recordingEqRect();
    EXPECT_DOUBLE_EQ(icon.width, 36.0);
    EXPECT_DOUBLE_EQ(icon.height, 36.0);
    EXPECT_DOUBLE_EQ(icon.x, padH);
    EXPECT_DOUBLE_EQ(icon.y, kRecordingCardPadV);
    EXPECT_DOUBLE_EQ(eq.width, 24.0);
    EXPECT_DOUBLE_EQ(eq.height, 13.0);
    EXPECT_DOUBLE_EQ(eq.x + eq.width, card.width - padH);
    EXPECT_NEAR(eq.y + eq.height / 2.0, icon.y + icon.height / 2.0, 0.01);
    EXPECT_NEAR(title.x, padH + 36.0 + 10.0, 0.01);
    EXPECT_NEAR(subtitle.x, title.x, 0.01);
    EXPECT_NEAR(subtitle.width, title.width, 0.01);
    EXPECT_LE(title.x + title.width, eq.x - 8.0);
    EXPECT_LE(title.y + title.height, subtitle.y);
    EXPECT_NE(view->subtitleText().find("00:42"), std::string::npos);
    EXPECT_DOUBLE_EQ(view->closeRect().width, 0.0);
    EXPECT_DOUBLE_EQ(view->clockRect().width, 0.0);
    EXPECT_EQ(view->activity().title, "Recording screen");

    std::vector<const IslandActionView *> buttons;
    for (const auto *action : actionViews(view)) {
        if (action->isVisible() && action->isEnabled() && action->geometry().width > 0)
            buttons.push_back(action);
    }
    ASSERT_EQ(buttons.size(), 1u);
    const IslandActionView *stop = buttons.front();
    EXPECT_EQ(stop->labelText(), "Hentikan Rekaman");
    EXPECT_EQ(stop->fill(), kRecordingColor);
    EXPECT_EQ(stop->pillBorder(), 0u);
    const ui::RectF stopRect = stop->geometry();
    EXPECT_DOUBLE_EQ(stopRect.x, padH);
    EXPECT_DOUBLE_EQ(stopRect.y, kRecordingCardPadV + kRecordingCardHeader + kRecordingCardGap);
    EXPECT_DOUBLE_EQ(stopRect.width, card.width - 2 * padH);
    EXPECT_DOUBLE_EQ(stopRect.height, kRecordingCardButton);
    EXPECT_DOUBLE_EQ(stopRect.height, 34.0);
    EXPECT_DOUBLE_EQ(card.height - (stopRect.y + stopRect.height), kRecordingCardPadV);

    const std::vector<std::pair<std::string, ui::RectF>> regions = {
        {"icon", icon}, {"title", title}, {"subtitle", subtitle},
        {"eq", eq}, {"stop", stopRect},
    };
    for (size_t i = 0; i < regions.size(); ++i) {
        const ui::RectF &r = regions[i].second;
        ASSERT_GT(r.width, 0.0) << regions[i].first;
        ASSERT_GT(r.height, 0.0) << regions[i].first;
        EXPECT_TRUE(rectInside(r, card)) << regions[i].first;
        for (size_t j = i + 1; j < regions.size(); ++j)
            EXPECT_TRUE(rectsDisjoint(r, regions[j].second))
                    << regions[i].first << " overlaps " << regions[j].first;
    }

    std::vector<std::string> clicked;
    view->onActionTaken = [&](const std::string &id) { clicked.push_back(id); };
    ui::TestInput::click(window, rectCenter(stopRect));
    ASSERT_EQ(clicked.size(), 1u);
    EXPECT_EQ(clicked.front(), "stop");
}

TEST(IslandPointerTest, PrivacyCardMatchesSpecLayoutAndRoutesRealCloseClick)
{
    testApplication();
    struct Root final : ui::View
    {
        PointerIslandView *island = nullptr;
        Root() { island = addChild<PointerIslandView>(); }
    };
    IslandActivity privacy;
    privacy.id = "privacy";
    privacy.kind = IslandActivity::Kind::Status;
    privacy.category = IslandActivity::Category::CriticalAlert;
    privacy.title = "Privacy";
    privacy.subtitle = "Camera and microphone are active";
    privacy.icon = "camera,microphone";
    privacy.cameraUsers = {"Firefox", "Zoom", "Google Chrome with a very long window title"};
    privacy.microphoneUsers = {"Discord"};
    privacy.priority = 25;

    const IslandGeometry geo = islandGeometryFor(privacy, true, 0);
    EXPECT_DOUBLE_EQ(geo.width, 360.0);
    EXPECT_DOUBLE_EQ(geo.height, 160.0);
    EXPECT_DOUBLE_EQ(geo.radius, 18.0);

    ui::Window window;
    auto root = std::make_unique<Root>();
    PointerIslandView *view = root->island;
    window.setContentView(std::move(root));
    window.resize({geo.width, geo.height});
    view->setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    IslandSlots slots;
    slots.primary = &privacy;
    view->setSlots(slots);
    view->setActivity(privacy, false);
    view->setExpansion(IslandExpansion::Card);
    view->setExpanded(true, false);
    view->setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view->layoutNow();
    window.grab();
    view->layoutNow();

    const ui::RectF card{0, 0, geo.width, geo.height};
    const double padH = IslandMetrics::kExpandedShoulderRadius + kPrivacyCardPadH;
    EXPECT_DOUBLE_EQ(padH, 28.0);
    const ui::RectF title = view->titleRect();
    const ui::RectF close = view->closeRect();
    EXPECT_DOUBLE_EQ(close.width, 20.0);
    EXPECT_DOUBLE_EQ(close.height, 20.0);
    EXPECT_DOUBLE_EQ(close.x, card.width - padH - 20.0);
    EXPECT_DOUBLE_EQ(close.y, kPrivacyCardPadV);
    EXPECT_GT(close.x, title.x);
    EXPECT_LE(title.x + title.width, close.x - kTitleCloseGap + kRectEps);
    EXPECT_TRUE(rectsDisjoint(title, close));
    EXPECT_DOUBLE_EQ(view->clockRect().width, 0.0);

    ASSERT_EQ(view->privacyRowRects().size(), 2u);
    ASSERT_EQ(view->privacyRowColors().size(), 2u);
    EXPECT_EQ(view->privacyRowColors()[0], ui::Color::rgb(kPrivacyCameraColor));
    EXPECT_EQ(view->privacyRowColors()[1], ui::Color::rgb(kPrivacyMicrophoneColor));
    const double rowW = card.width - 2 * padH;
    const double firstY = kPrivacyCardPadV + kPrivacyCardHeader + kPrivacyCardGap;
    const ui::RectF row0 = view->privacyRowRects()[0];
    const ui::RectF row1 = view->privacyRowRects()[1];
    EXPECT_DOUBLE_EQ(row0.x, padH);
    EXPECT_DOUBLE_EQ(row0.y, firstY);
    EXPECT_DOUBLE_EQ(row0.width, rowW);
    EXPECT_DOUBLE_EQ(row0.height, kPrivacyCardRowHeight);
    EXPECT_DOUBLE_EQ(row1.x, padH);
    EXPECT_DOUBLE_EQ(row1.y, firstY + kPrivacyCardRowHeight + kPrivacyCardGap);
    EXPECT_DOUBLE_EQ(row1.width, rowW);
    EXPECT_DOUBLE_EQ(row1.height, kPrivacyCardRowHeight);
    EXPECT_DOUBLE_EQ(card.height - (row1.y + row1.height), kPrivacyCardPadV);
    EXPECT_TRUE(rectsDisjoint(row0, row1));

    EXPECT_TRUE(rectsDisjoint(title, row0));
    EXPECT_TRUE(rectsDisjoint(close, row0));
    EXPECT_TRUE(rectsDisjoint(title, row1));
    EXPECT_TRUE(rectsDisjoint(close, row1));

    for (int sensor = 0; sensor < 2; ++sensor) {
        const bool camera = sensor == 0;
        const ui::RectF &row = sensor == 0 ? row0 : row1;
        const ui::RectF name = view->privacyNameRect(camera);
        const ui::RectF detail = view->privacyDetailRect(camera);
        const ui::RectF status = view->privacyStatusRect(camera);
        const ui::RectF icon{row.x + 10.0, row.y + (row.height - kPrivacyCardIcon) / 2.0,
                             kPrivacyCardIcon, kPrivacyCardIcon};
        EXPECT_DOUBLE_EQ(name.x, row.x + 10.0 + kPrivacyCardIcon + 8.0);
        EXPECT_DOUBLE_EQ(detail.x, name.x);
        EXPECT_DOUBLE_EQ(name.width, detail.width);
        EXPECT_DOUBLE_EQ(name.y, row.y + 8.0);
        EXPECT_DOUBLE_EQ(detail.y, row.y + 23.0);
        EXPECT_NEAR(status.x + status.width, row.x + row.width - 10.0, 0.01);
        EXPECT_GT(status.width, 0.0);
        EXPECT_GT(status.height, 0.0);
        const std::vector<std::pair<std::string, ui::RectF>> parts = {
            {"icon", icon}, {"name", name}, {"detail", detail}, {"status", status},
        };
        for (size_t i = 0; i < parts.size(); ++i) {
            const ui::RectF &r = parts[i].second;
            ASSERT_GT(r.width, 0.0) << parts[i].first;
            ASSERT_GT(r.height, 0.0) << parts[i].first;
            EXPECT_TRUE(rectInside(r, row)) << parts[i].first;
            for (size_t j = i + 1; j < parts.size(); ++j)
                EXPECT_TRUE(rectsDisjoint(r, parts[j].second))
                        << parts[i].first << " overlaps " << parts[j].first;
        }
    }

    std::vector<std::string> clicked;
    view->onActionTaken = [&](const std::string &id) { clicked.push_back(id); };
    ui::TestInput::click(window, rectCenter(close));
    ASSERT_EQ(clicked.size(), 1u);
    EXPECT_EQ(clicked.front(), "close");

    // One active sensor yields the compact 104 px shell.
    IslandActivity micOnly = privacy;
    micOnly.icon = "microphone";
    micOnly.cameraUsers.clear();
    EXPECT_DOUBLE_EQ(islandGeometryFor(micOnly, true, 0).height, 104.0);
}

TEST(IslandPointerTest, DrawerMatchesSpecLayoutAndRoutesRealPointerClicks)
{
    testApplication();
    struct Root final : ui::View
    {
        PointerIslandView *island = nullptr;
        Root() { island = addChild<PointerIslandView>(); }
    };
    IslandActivity recording;
    recording.id = "recording";
    recording.kind = IslandActivity::Kind::Status;
    recording.title = "Merekam layar";
    recording.position = 42.0;
    recording.accent = kRecordingColor;
    IslandActivity media = testMediaActivity(true);
    media.artUrl.clear();
    media.title = "Lampu Kuning";
    media.subtitle = "Ellis Sekar";
    IslandActivity download;
    download.id = "download-1";
    download.kind = IslandActivity::Kind::Progress;
    download.title = "bayu.iso";
    download.progress = 68.0;
    download.actions = {{"Batal", "", "cancel"}};
    IslandActivity copy;
    copy.id = "file-op-copy";
    copy.kind = IslandActivity::Kind::Progress;
    copy.icon = "edit-copy";
    copy.title = "Menyalin berkas";
    copy.progress = 42.0;
    IslandActivity privacy;
    privacy.id = "privacy";
    privacy.kind = IslandActivity::Kind::Status;
    privacy.category = IslandActivity::Category::CriticalAlert;
    privacy.title = "Privasi";
    privacy.icon = "camera,microphone";
    privacy.cameraUsers = {"Chrome"};
    privacy.microphoneUsers = {"Telepon"};

    // Scrambled slots: the drawer still lists all five in row_order.
    IslandSlots slots;
    slots.primary = &download;
    slots.secondary = &copy;
    slots.overflow = {&privacy, &media, &recording};
    slots.privacy = &privacy;
    const IslandGeometry geo = islandDrawerGeometry(slots);
    EXPECT_DOUBLE_EQ(geo.width, 360.0);
    EXPECT_DOUBLE_EQ(geo.height, 2 * kDrawerPadV + kDrawerHeaderHeight + kDrawerRowGap
                                        + 5 * kDrawerRowHeight + 4 * kDrawerRowGap);
    EXPECT_DOUBLE_EQ(geo.radius, 18.0);

    ui::Window window;
    auto root = std::make_unique<Root>();
    PointerIslandView *view = root->island;
    window.setContentView(std::move(root));
    window.resize({geo.width, geo.height});
    view->setClockText(islandClockChipText("Sab 2 Jan  06:23"));
    view->setSlots(slots);
    view->setActivity(media, false);
    view->setExpansion(IslandExpansion::Drawer);
    view->setExpanded(true, false);
    view->setGeometry(ui::RectF{0, 0, geo.width, geo.height});
    view->layoutNow();
    window.grab();
    view->layoutNow();

    const std::vector<std::string> ids = view->drawerRowIds();
    ASSERT_EQ(ids.size(), 5u);
    EXPECT_EQ(ids[0], "recording");
    EXPECT_EQ(ids[1], "media");
    EXPECT_EQ(ids[2], "download-1");
    EXPECT_EQ(ids[3], "file-op-copy");
    EXPECT_EQ(ids[4], "privacy");
    EXPECT_EQ(view->drawerTitleText(), "AKTIVITAS BERJALAN (5)");

    ASSERT_EQ(view->drawerRowRects().size(), 5u);
    ASSERT_EQ(view->drawerActionRects().size(), 5u);
    ASSERT_EQ(view->drawerRowColors().size(), 5u);
    EXPECT_EQ(view->drawerRowColors()[0], ui::Color::rgb(kRecordingColor));
    EXPECT_EQ(view->drawerRowColors()[1], ui::Color::rgb(kMediaColor));
    EXPECT_EQ(view->drawerRowColors()[2], ui::Color::rgb(kDownloadColor));
    EXPECT_EQ(view->drawerRowColors()[3], ui::Color::rgb(kFileCopyColor));
    EXPECT_EQ(view->drawerRowColors()[4], ui::Color::rgb(kPrivacyCameraColor));

    const ui::RectF card{0, 0, geo.width, geo.height};
    const double padH = IslandMetrics::kExpandedShoulderRadius + kDrawerPadH;
    EXPECT_DOUBLE_EQ(padH, 27.0);
    const ui::RectF headerTitle = view->drawerTitleRect();
    const ui::RectF headerClose = view->drawerCloseRect();
    EXPECT_DOUBLE_EQ(headerTitle.x, padH);
    EXPECT_DOUBLE_EQ(headerTitle.y, kDrawerPadV);
    EXPECT_DOUBLE_EQ(headerTitle.height, kDrawerHeaderHeight);
    EXPECT_DOUBLE_EQ(headerClose.width, 20.0);
    EXPECT_DOUBLE_EQ(headerClose.height, 20.0);
    EXPECT_DOUBLE_EQ(headerClose.x, geo.width - padH - 20.0);
    EXPECT_DOUBLE_EQ(headerClose.y, kDrawerPadV);
    EXPECT_TRUE(rectInside(headerTitle, card));
    EXPECT_TRUE(rectInside(headerClose, card));
    EXPECT_TRUE(rectsDisjoint(headerTitle, headerClose));

    std::vector<ui::RectF> rows;
    for (size_t i = 0; i < 5; ++i) {
        const ui::RectF row = view->drawerRowRects()[i];
        const ui::RectF action = view->drawerActionRects()[i];
        rows.push_back(row);
        EXPECT_DOUBLE_EQ(row.x, padH);
        EXPECT_DOUBLE_EQ(row.width, geo.width - 2 * padH);
        EXPECT_DOUBLE_EQ(row.height, kDrawerRowHeight);
        EXPECT_DOUBLE_EQ(row.y, kDrawerPadV + kDrawerHeaderHeight + kDrawerRowGap
                                       + double(i) * (kDrawerRowHeight + kDrawerRowGap));
        EXPECT_TRUE(rectInside(row, card));
        EXPECT_LE(headerTitle.y + headerTitle.height, row.y);
        EXPECT_DOUBLE_EQ(action.width, kDrawerClose);
        EXPECT_DOUBLE_EQ(action.height, kDrawerClose);
        EXPECT_DOUBLE_EQ(action.x, row.x + row.width - kDrawerRowPadH - kDrawerClose);
        EXPECT_DOUBLE_EQ(action.y, row.y + (row.height - kDrawerClose) / 2.0);
        EXPECT_TRUE(rectInside(action, row));
        // Two-line meta and the 8 px dot sit left of the close button with
        // the 9 px left gap, and never overlap each other or the button.
        const double titleX = row.x + kDrawerRowPadH + kDrawerDotSize + kDrawerRowLeftGap;
        const double titleW = action.x - 8.0 - titleX;
        const ui::RectF dot{row.x + kDrawerRowPadH,
                            row.y + (row.height - kDrawerDotSize) / 2.0,
                            kDrawerDotSize, kDrawerDotSize};
        const ui::RectF title{titleX, row.y + 5.0, titleW, 15.0};
        const ui::RectF subtitle{titleX, row.y + 21.0, titleW, 14.0};
        EXPECT_DOUBLE_EQ(dot.width, 8.0);
        EXPECT_DOUBLE_EQ(dot.height, 8.0);
        ASSERT_GT(titleW, 0.0);
        for (const ui::RectF &part : {dot, title, subtitle, action})
            EXPECT_TRUE(rectInside(part, row));
        EXPECT_TRUE(rectsDisjoint(dot, title));
        EXPECT_TRUE(rectsDisjoint(dot, subtitle));
        EXPECT_TRUE(rectsDisjoint(dot, action));
        EXPECT_TRUE(rectsDisjoint(title, subtitle));
        EXPECT_TRUE(rectsDisjoint(title, action));
        EXPECT_TRUE(rectsDisjoint(subtitle, action));
        for (size_t j = 0; j < i; ++j) {
            EXPECT_TRUE(rectsDisjoint(row, rows[j]));
            EXPECT_TRUE(rectsDisjoint(action, view->drawerActionRects()[j]));
        }
    }
    EXPECT_LE(rows.back().y + rows.back().height, geo.height - kDrawerPadV + kRectEps);
    EXPECT_DOUBLE_EQ(geo.height - (rows.back().y + rows.back().height), kDrawerPadV);

    // Real pointer clicks: a row body focuses that card; a row's 20 px ×
    // closes only that activity without opening the card; the header ×
    // collapses the drawer.
    std::vector<std::string> opened;
    std::vector<std::pair<std::string, std::string>> actions;
    view->onDrawerRowTaken = [&](const std::string &id) { opened.push_back(id); };
    view->onDrawerRowActionTaken = [&](const std::string &id, const std::string &actionId) {
        actions.emplace_back(id, actionId);
    };
    const ui::RectF downloadRow = view->drawerRowRects()[2];
    ui::TestInput::click(window, {downloadRow.x + 60.0,
                                  downloadRow.y + downloadRow.height / 2.0});
    ASSERT_EQ(opened.size(), 1u);
    EXPECT_EQ(opened.back(), "download-1");
    EXPECT_TRUE(actions.empty());

    ui::TestInput::click(window, rectCenter(view->drawerActionRects()[0]));
    ASSERT_EQ(actions.size(), 1u);
    EXPECT_EQ(actions.back().first, "recording");
    EXPECT_EQ(actions.back().second, "close");
    EXPECT_EQ(opened.size(), 1u);

    int dismissed = 0;
    view->onDismiss = [&] { ++dismissed; };
    ui::TestInput::click(window, rectCenter(view->drawerCloseRect()));
    EXPECT_EQ(dismissed, 1);
    EXPECT_EQ(opened.size(), 1u);
    EXPECT_EQ(actions.size(), 1u);
}

TEST(IslandStyleTest, osdHudGeometryMatchesSpec)
{
    IslandActivity volume;
    volume.id = kLevelHudId;
    volume.kind = IslandActivity::Kind::Progress;
    volume.category = IslandActivity::Category::TransientHUD;
    volume.compact = true;
    volume.levelHud = true;
    volume.title = "Volume";
    volume.progress = 65.0;
    EXPECT_TRUE(islandLevelHudIsOsd(volume));
    EXPECT_FALSE(islandLevelHudIsBrightness(volume));
    EXPECT_FALSE(islandLevelHudMuted(volume));
    IslandGeometry geo = islandGeometryFor(volume, true, 80.0);
    EXPECT_DOUBLE_EQ(geo.width, kOsdHudWidth);
    EXPECT_DOUBLE_EQ(geo.width, 280.0);
    EXPECT_DOUBLE_EQ(geo.height, kOsdHudHeight);
    EXPECT_DOUBLE_EQ(geo.height, 37.0);
    EXPECT_DOUBLE_EQ(geo.radius, kOsdHudRadius);
    EXPECT_DOUBLE_EQ(geo.radius, 16.0);
    EXPECT_DOUBLE_EQ(islandExpandedHeight(volume), 37.0);

    IslandActivity brightness = volume;
    brightness.title = "Kecerahan layar";
    brightness.icon = "brightness.svg";
    brightness.progress = 80.0;
    EXPECT_TRUE(islandLevelHudIsOsd(brightness));
    EXPECT_TRUE(islandLevelHudIsBrightness(brightness));
    EXPECT_FALSE(islandLevelHudMuted(brightness));
    geo = islandGeometryFor(brightness, true, 80.0);
    EXPECT_DOUBLE_EQ(geo.width, 280.0);
    EXPECT_DOUBLE_EQ(geo.height, 37.0);
    EXPECT_DOUBLE_EQ(geo.radius, 16.0);

    IslandActivity muted = volume;
    muted.progress = 0.0;
    muted.subtitle = "Muted";
    muted.icon = "audio-volume-muted-symbolic.svg";
    EXPECT_TRUE(islandLevelHudIsOsd(muted));
    EXPECT_TRUE(islandLevelHudMuted(muted));

    IslandActivity mic = volume;
    mic.title = "Mikrofon";
    mic.icon = "microphone.svg";
    EXPECT_FALSE(islandLevelHudIsOsd(mic));
    IslandActivity keyboard = volume;
    keyboard.title = "Keyboard backlight";
    keyboard.icon = "keyboard-brightness.svg";
    EXPECT_FALSE(islandLevelHudIsOsd(keyboard));
}

TEST(IslandPointerTest, OsdHudMatchesSpecLayoutAndMuteState)
{
    testApplication();
    const auto verify = [](IslandActivity activity, const std::string &expectedPercent) {
        struct Root final : ui::View
        {
            PointerIslandView *island = nullptr;
            Root() { island = addChild<PointerIslandView>(); }
        };
        const IslandGeometry geo = islandGeometryFor(activity, true, 0);
        EXPECT_DOUBLE_EQ(geo.width, 280.0);
        EXPECT_DOUBLE_EQ(geo.height, 37.0);
        EXPECT_DOUBLE_EQ(geo.radius, 16.0);

        ui::Window window;
        auto root = std::make_unique<Root>();
        PointerIslandView *view = root->island;
        window.setContentView(std::move(root));
        window.resize({geo.width, geo.height});
        view->setClockText(islandClockChipText("Sab 2 Jan  06:23"));
        IslandSlots slots;
        slots.primary = &activity;
        view->setSlots(slots);
        view->setActivity(activity, false);
        view->setExpansion(IslandExpansion::Card);
        view->setExpanded(true, false);
        view->setGeometry(ui::RectF{0, 0, geo.width, geo.height});
        view->layoutNow();
        window.grab();
        view->layoutNow();

        const ui::RectF card{0, 0, geo.width, geo.height};
        const double padH = IslandMetrics::kExpandedShoulderRadius + kOsdHudPadH;
        EXPECT_DOUBLE_EQ(padH, 25.0);
        const ui::RectF icon = view->iconRect();
        const ui::RectF track = view->levelHudRect();
        const ui::RectF pct = view->percentRect();

        EXPECT_DOUBLE_EQ(icon.width, 14.0);
        EXPECT_DOUBLE_EQ(icon.height, 14.0);
        EXPECT_DOUBLE_EQ(icon.x, padH);
        EXPECT_DOUBLE_EQ(icon.y, (geo.height - 14.0) / 2.0);
        EXPECT_DOUBLE_EQ(track.x, padH + 14.0 + kOsdHudGap);
        EXPECT_DOUBLE_EQ(track.y, (geo.height - 5.0) / 2.0);
        EXPECT_DOUBLE_EQ(track.width, geo.width - 2.0 * padH - 14.0 - 2.0 * kOsdHudGap - 34.0);
        EXPECT_DOUBLE_EQ(track.width, 160.0);
        EXPECT_DOUBLE_EQ(track.height, 5.0);
        EXPECT_DOUBLE_EQ(pct.x, geo.width - padH - 34.0);
        EXPECT_DOUBLE_EQ(pct.y, (geo.height - kSubtitleHeight) / 2.0);
        EXPECT_DOUBLE_EQ(pct.width, 34.0);
        EXPECT_DOUBLE_EQ(pct.height, kSubtitleHeight);
        EXPECT_EQ(view->heroMetricText(), expectedPercent);

        const std::vector<ui::RectF> parts = {icon, track, pct};
        for (size_t i = 0; i < parts.size(); ++i) {
            EXPECT_TRUE(rectInside(parts[i], card)) << i;
            for (size_t j = i + 1; j < parts.size(); ++j)
                EXPECT_TRUE(rectsDisjoint(parts[i], parts[j])) << i << " vs " << j;
        }
        EXPECT_DOUBLE_EQ(view->closeRect().width, 0.0);
        EXPECT_DOUBLE_EQ(view->clockRect().width, 0.0);
        EXPECT_DOUBLE_EQ(view->titleRect().width, 0.0);
        EXPECT_DOUBLE_EQ(view->subtitleRect().width, 0.0);
    };

    IslandActivity volume;
    volume.id = kLevelHudId;
    volume.kind = IslandActivity::Kind::Progress;
    volume.category = IslandActivity::Category::TransientHUD;
    volume.compact = true;
    volume.levelHud = true;
    volume.levelHudInteractive = true;
    volume.priority = 50;
    volume.title = "Volume";
    volume.icon = "audio-volume-high-symbolic.svg";
    volume.progress = 65.0;
    verify(volume, "65%");

    IslandActivity brightness = volume;
    brightness.title = "Kecerahan layar";
    brightness.icon = "brightness.svg";
    brightness.progress = 80.0;
    verify(brightness, "80%");

    IslandActivity muted = volume;
    muted.progress = 0.0;
    muted.subtitle = "Muted";
    muted.icon = "audio-volume-muted-symbolic.svg";
    verify(muted, "0%");
}

} // namespace
// island_view.cpp asks the control-centre style helper for icon file paths;
// the pointer-routing tests do not load SVG, so satisfy that one symbol
// hermetically at global scope (the tests' own namespace is anonymous)
// instead of linking the whole control-centre library.
namespace bayu::shell::panel {
std::string artwork(std::string_view /*name*/, bool /*white*/)
{
    return {};
}
} // namespace bayu::shell::panel
