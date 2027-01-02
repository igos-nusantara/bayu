// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Offscreen PNG snapshots of every Dynamic Island state: renders the real
// IslandView with its layout (no Wayland, no GPU, no session restart) over a
// soft light backdrop with 24 px padding, so the docked notch, the chips and
// the fillets can be reviewed as images.
//
//   island_snapshot [--out DIR] [--scale N]

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "shell/island/island_activity.h"
#include "shell/island/island_idle_hub.h"
#include "shell/island/island_style.h"
#include "shell/island/island_view.h"
#include "shell/island/island_theme.h"
#include "shell/shell_data.h"

#include "ui/application.h"
#include "ui/image.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace bayu;

namespace {

constexpr uint32_t kBackdrop = 0xDCE8F5u; // the soft light review backdrop

// Exposes the protected layout pass so a detached view can be laid out.
class SnapshotView : public shell::IslandView
{
public:
    void layoutNow() { layout(); }
};

// The window's content: the review backdrop with the island inset by 24 px.
class SceneView : public ui::View
{
public:
    SceneView() { m_island = addChild<SnapshotView>(); }
    SnapshotView *island() const { return m_island; }

protected:
    void paint(ui::Painter &painter) override
    {
        painter.fillRect(localRect(), ui::Color::rgb(kBackdrop));
    }

private:
    SnapshotView *m_island = nullptr;
};

shell::IslandActivity mediaActivity(bool playing)
{
    shell::IslandActivity media;
    media.id = "media";
    media.category = shell::IslandActivity::Category::Media;
    media.kind = shell::IslandActivity::Kind::Progress;
    media.title = "Lampu Kuning";
    media.subtitle = "Ellis Sekar";
    media.length = 214.0;
    media.position = 84.0;
    media.progress = shell::IslandActivity::clampPercent(84.0 / 214.0 * 100.0);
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

shell::IslandActivity progressActivity(std::string id, std::string icon, std::string title,
                                       std::string subtitle, double progress)
{
    shell::IslandActivity activity;
    activity.id = std::move(id);
    activity.kind = shell::IslandActivity::Kind::Progress;
    activity.category = shell::IslandActivity::Category::LiveProgress;
    activity.icon = std::move(icon);
    activity.title = std::move(title);
    activity.subtitle = std::move(subtitle);
    activity.progress = progress;
    activity.priority = 22;
    return activity;
}

shell::IslandActivity recordingActivity()
{
    // Mirrors Island::setRecording: a Status activity with the coral accent,
    // the live elapsed position and a label-only Stop action.
    shell::IslandActivity activity;
    activity.id = "recording";
    activity.kind = shell::IslandActivity::Kind::Status;
    activity.title = "Merekam layar";
    activity.subtitle = "Perekam layar Bayu";
    activity.position = 42.0;
    activity.priority = 40;
    activity.accent = shell::kRecordingColor;
    activity.actions = {{"Stop", "", "stop"}};
    return activity;
}

shell::IslandActivity privacyActivity()
{
    shell::IslandActivity activity;
    activity.id = "privacy";
    activity.category = shell::IslandActivity::Category::CriticalAlert;
    activity.title = "Privasi";
    activity.subtitle = "Kamera & mikrofon aktif";
    activity.icon = "camera,microphone";
    activity.cameraUsers = {"Google Chrome"};
    activity.microphoneUsers = {"Google Chrome", "Telepon"};
    activity.priority = 25;
    return activity;
}

shell::IslandActivity levelHud(std::string title, double progress)
{
    shell::IslandActivity activity;
    activity.id = shell::kLevelHudId;
    activity.kind = shell::IslandActivity::Kind::Progress;
    activity.category = shell::IslandActivity::Category::TransientHUD;
    activity.compact = true;
    activity.levelHud = true;
    activity.levelHudInteractive = true;
    activity.priority = 50;
    activity.title = std::move(title);
    activity.progress = progress;
    return activity;
}

shell::IslandIdleHubData hubData(shell::IdleHubTab tab, bool withMedia)
{
    shell::IslandIdleHubData data;
    data.calYear = 2027;
    data.calMonth = 1;
    data.todayYear = 2027;
    data.todayMonth = 1;
    data.todayDay = 2;
    data.agendaItems = {
        {"09:30", "Rapat desain mingguan"},
        {"14:00", "Review aset Dynamic Island"},
    };
    data.unreadCount = 4;
    data.batteryPercent = 82;
    data.onBattery = true;
    data.charging = false;
    data.batteryStatus = "82%";
    data.clockTime = "06:23";
    data.clockDate = "Sab 2 Jan";
    data.doNotDisturb = true;
    data.tab = tab;
    data.notifications = {
        {"mail", "Rapat desain pukul 10:00", "Ruang rapat lantai 3 · 45 menit", "09:42", "Email"},
        {"mail", "Revisi laporan Q4", "Berkas terbaru sudah diunggah", "08:15", "Email"},
        {"chat", "Rani mengirim pesan", "Sudah cek aset island baru?", "07:58", "Pesan"},
        {"calendar", "Pengingat: bayar listrik", "Jatuh tempo hari ini", "06:00", "Kalender"},
    };
    if (withMedia) {
        data.mediaTitle = "Lampu Kuning";
        data.mediaArtist = "Ellis Sekar";
        data.mediaPlaying = true;
        data.mediaPosition = 84.0;
        data.mediaLength = 214.0;
        data.liveTasks = {
            {"download-bayu", "bayu-os-1.2.iso", 42.0, false},
            {"recording", "Merekam layar", 100.0, true, 42.0},
        };
    }
    return data;
}

struct Scene {
    std::string file;
    std::function<void(SnapshotView &)> setup;
};

std::string outDir = "island-snapshots";
double scale = 2.0;
int failures = 0;

void renderScene(const Scene &scene)
{
    // The island is built and configured without a window, so the elastic gap
    // and hover springs stay at rest; the window then lays out and renders.
    auto root = std::make_unique<SceneView>();
    SnapshotView *island = root->island();
    island->setAvailableWidth(1440.0);
    island->setMaxExpandedHeight(900.0);
    scene.setup(*island);
    const shell::IslandGeometry geometry = island->drawnGeometry();
    island->setGeometry(ui::RectF{24, 24, std::max(1.0, geometry.width),
                                  std::max(1.0, geometry.height)});
    const double width = std::max(1.0, geometry.width) + 48.0;
    const double height = std::max(1.0, geometry.height) + 48.0;

    ui::Window window;
    window.setScale(scale);
    window.setContentView(std::move(root));
    window.resize({width, height});
    const ui::Image image = window.grab();
    const std::string path = outDir + "/" + scene.file;
    if (image.isNull() || !image.savePng(path)) {
        std::fprintf(stderr, "cannot render %s\n", path.c_str());
        ++failures;
        return;
    }
    std::printf("%-44s %4d x %4d\n", scene.file.c_str(), image.width(), image.height());
}

} // namespace

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--out" && i + 1 < argc)
            outDir = argv[++i];
        else if (argument == "--scale" && i + 1 < argc)
            scale = std::atof(argv[++i]);
    }
    std::filesystem::create_directories(outDir);

    ui::Application app(argc, argv, ui::Application::Platform::Headless);
    shell::setShellDataDirectoryForTesting(BAYU_SOURCE_DIR "/data/shell");
    ui::Theme::setCurrent(ui::Theme::light());

    const std::string clock = shell::islandClockChipText("Sab 2 Jan  06:23");
    shell::IslandActivity clockActivity;
    clockActivity.id = "clock";
    clockActivity.kind = shell::IslandActivity::Kind::Status;
    clockActivity.category = shell::IslandActivity::Category::Idle;
    clockActivity.title = "Sab 2 Jan  06:23";
    clockActivity.priority = 5;

    shell::IslandActivity media = mediaActivity(true);
    shell::IslandActivity download = progressActivity("download-bayu", "download", "bayu-os-1.2.iso",
                                                      "12,4 MB / 29,5 MB", 42.0);
    download.priority = 30;
    download.actions = {{"Batal", "", "cancel"}};
    shell::IslandActivity copy = progressActivity("n-copy", "edit-copy",
                                                  "Menyalin \xE2\x80\x9C" "Laporan Q4.pdf" "\xE2\x80\x9D",
                                                  "Ke folder Arsip", 68.0);
    shell::IslandActivity move = progressActivity("n-move", "edit-cut",
                                                  "Memindahkan \xE2\x80\x9C" "Arsip.zip" "\xE2\x80\x9D",
                                                  "Ke folder Cadangan", 35.0);
    shell::IslandActivity remove = progressActivity("n-delete", "edit-delete",
                                                    "Menghapus \xE2\x80\x9C" "Berkas Lama" "\xE2\x80\x9D",
                                                    "3 dari 8 item", 55.0);
    shell::IslandActivity recording = recordingActivity();
    shell::IslandActivity privacy = privacyActivity();

    // A failed file operation: the semantic error red on its card.
    shell::IslandActivity fileOpsError = progressActivity(
            "n-error", "edit-delete", "Menghapus \xE2\x80\x9C" "Berkas Lama" "\xE2\x80\x9D",
            "Gagal: izin ditolak", 55.0);
    fileOpsError.category = shell::IslandActivity::Category::CriticalAlert;
    fileOpsError.accent = shell::kErrorColor;
    fileOpsError.actions = {{"Tutup", "", "close"}};

    shell::IslandActivity downloadCard = progressActivity(
            "download-bayu", "folder-download", "bayu-os-1.2-desktop-amd64.iso",
            "12,4 MB / 29,5 MB · 8,2 MB/dtk · 00:42 tersisa", 42.0);
    downloadCard.actions = {{"Jeda", "", "pause"}, {"Batal", "", "cancel"}};
    shell::IslandActivity fileOpsCard = progressActivity(
            "n-copy-card", "edit-copy",
            "Menyalin \xE2\x80\x9C" "Laporan Q4.pdf" "\xE2\x80\x9D ke \xE2\x80\x9C" "Arsip" "\xE2\x80\x9D",
            "812,6 MB / 1,3 GB · 24,5 MB/dtk · 00:18 tersisa", 68.0);
    fileOpsCard.actions = {{"Jeda", "", "pause"}, {"Batal", "", "cancel"}};
    shell::IslandActivity downloadComplete = progressActivity(
            "download-bayu", "folder-download", "bayu-os-1.2.iso",
            "29,5 MB · Tersimpan di Unduhan", 100.0);
    downloadComplete.actions = {{"Buka Folder", "", "open-folder"}};

    std::vector<Scene> scenes;

    // 01-02: density.0, the idle pill with and without unread notifications.
    scenes.push_back({"01_collapsed_idle_clean.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &clockActivity;
        view.setSlots(slots);
        view.setActivity(clockActivity, false);
        view.setIdleBadge(0, false);
        view.setExpanded(false, false);
    }});
    scenes.push_back({"02_collapsed_idle_unread.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &clockActivity;
        view.setSlots(slots);
        view.setActivity(clockActivity, false);
        view.setIdleBadge(4, false);
        view.setExpanded(false, false);
    }});

    // 03-06: the adaptive multi-task density branches.
    scenes.push_back({"03_collapsed_density1_media.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        view.setSlots(slots);
        view.setActivity(media, false);
        view.setExpanded(false, false);
    }});
    scenes.push_back({"04_collapsed_density2_media_download.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        slots.secondary = &download;
        view.setSlots(slots);
        view.setActivity(media, false);
        view.setExpanded(false, false);
    }});
    scenes.push_back({"05_collapsed_density3plus_multitask.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &recording;
        slots.secondary = &media;
        slots.overflow = {&download, &copy};
        view.setSlots(slots);
        view.setActivity(recording, false);
        view.setExpanded(false, false);
    }});
    scenes.push_back({"06_collapsed_recording_privacy.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &recording;
        slots.privacy = &privacy;
        view.setSlots(slots);
        view.setActivity(recording, false);
        view.setExpanded(false, false);
    }});

    // 07-09: the idle hub's three tabs.
    const auto hubScene = [&](std::string file, shell::IdleHubTab tab, bool withMedia) {
        scenes.push_back({std::move(file), [&, tab, withMedia](SnapshotView &view) {
            view.setClockText(clock);
            shell::IslandSlots slots;
            slots.primary = &clockActivity;
            view.setSlots(slots);
            view.setActivity(clockActivity, false);
            view.setIdleHubData(hubData(tab, withMedia));
            view.setExpansion(shell::IslandExpansion::IdleHub);
            view.setExpanded(true, false);
        }});
    };
    hubScene("07_idle_hub_ringkasan.png", shell::IdleHubTab::Ringkasan, false);
    hubScene("08_idle_hub_notifikasi.png", shell::IdleHubTab::Notifikasi, false);
    hubScene("09_idle_hub_kalender.png", shell::IdleHubTab::Kalender, false);

    // 10-12: the focused cards.
    scenes.push_back({"10_card_media.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        slots.secondary = &download;
        slots.overflow = {&copy};
        view.setSlots(slots);
        view.setActivity(media, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"11_card_recording.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &recording;
        view.setSlots(slots);
        view.setActivity(recording, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"12_card_privacy.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        slots.privacy = &privacy;
        view.setSlots(slots);
        view.setActivity(privacy, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});

    // 13: the overflow drawer with all five activity rows in spec order.
    scenes.push_back({"13_drawer.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &recording;
        slots.secondary = &media;
        slots.overflow = {&download, &copy};
        slots.privacy = &privacy;
        view.setSlots(slots);
        view.setActivity(media, false);
        view.setExpansion(shell::IslandExpansion::Drawer);
        view.setExpanded(true, false);
    }});

    // 14, 19: the OSD level HUDs.
    scenes.push_back({"14_osd_hud.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandActivity volume = levelHud("Volume", 65.0);
        volume.icon = shell::shellDataFile("audio-volume-high-symbolic.svg");
        shell::IslandSlots slots;
        slots.primary = &volume;
        view.setSlots(slots);
        view.setActivity(volume, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"19_osd_hud_brightness.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandActivity brightness = levelHud("Kecerahan layar", 75.0);
        brightness.icon = shell::shellDataFile("brightness.svg");
        shell::IslandSlots slots;
        slots.primary = &brightness;
        view.setSlots(slots);
        view.setActivity(brightness, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"20_osd_hud_muted.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandActivity muted = levelHud("Volume", 0.0);
        muted.subtitle = "Muted";
        muted.icon = shell::shellDataFile("audio-volume-muted-symbolic.svg");
        shell::IslandSlots slots;
        slots.primary = &muted;
        view.setSlots(slots);
        view.setActivity(muted, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});

    // 15: DND replaces the unread pill with the crescent moon.
    scenes.push_back({"15_collapsed_idle_dnd.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &clockActivity;
        view.setSlots(slots);
        view.setActivity(clockActivity, false);
        view.setIdleBadge(0, true);
        view.setExpanded(false, false);
    }});

    // 16: two file operations with their own semantic colour and icon
    // (copy violet, delete red).
    scenes.push_back({"16_collapsed_fileops_variants.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &copy;
        slots.secondary = &remove;
        view.setSlots(slots);
        view.setActivity(copy, false);
        view.setExpanded(false, false);
    }});

    // 17-18: the download card and the failed file-operation card.
    scenes.push_back({"17_card_download.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        slots.secondary = &downloadCard;
        view.setSlots(slots);
        view.setActivity(downloadCard, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"18_card_fileops_error.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &media;
        slots.overflow = {&fileOpsError};
        view.setSlots(slots);
        view.setActivity(fileOpsError, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});

    // 20: the Ringkasan tab with Now Playing and the live-task strip.
    hubScene("20_idle_hub_ringkasan_live_tasks.png", shell::IdleHubTab::Ringkasan, true);

    // 21-22: the violet file-operation card and the completed download card.
    scenes.push_back({"21_card_fileops.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &fileOpsCard;
        view.setSlots(slots);
        view.setActivity(fileOpsCard, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});
    scenes.push_back({"22_card_download_complete.png", [&](SnapshotView &view) {
        view.setClockText(clock);
        shell::IslandSlots slots;
        slots.primary = &downloadComplete;
        view.setSlots(slots);
        view.setActivity(downloadComplete, false);
        view.setExpansion(shell::IslandExpansion::Card);
        view.setExpanded(true, false);
    }});

    for (const Scene &scene : scenes)
        renderScene(scene);
    std::printf("%zu scenes, %d failures\n", scenes.size(), failures);
    return failures == 0 ? 0 : 1;
}
