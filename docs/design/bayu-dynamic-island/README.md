# Bayu Dynamic Island

A design proposal for a floating, animated pill that shows live activity —
Bayu's take on Apple's Dynamic Island (iPhone), adapted to the desktop.
Status: **implemented** on `feat/dynamic-island` (PR #204): the component,
the Settings > Desktop toggle, Escape-to-collapse and the twelve-language
catalogs are in. Mockups and screenshots follow once the direction is
agreed.

## What it is

The status bar is always there; the island is not. It appears near the top
centre of the screen only when something is happening — an Android app
starting, a download running, a recording in progress — shows it as a small
pill, expands into a card on hover or click, and disappears when the activity
ends. One place, one activity at a time, no new surfaces to learn.

```
collapsed:        ( ⚡ Android starting… )

expanded:   ┌──────────────────────────────────┐
            │ ⚡  Android starting…        ✕   │
            │     Downloading image  62%       │
            │     ▓▓▓▓▓▓▓▓▓░░░░░░░░░░          │
            │     [ Open ]   [ Stop ]          │
            └──────────────────────────────────┘
```

## Goals

1. Give live activity — progress, status, quick controls — a single, calm
   place to live, instead of scattering it across toasts, the bar and menus.
2. Reuse what the shell already has: StatusNotifierItem extensions, the
   glass backdrop, `ui::Animation`, the theme's light/dark detection.
3. Be extensible: any app can push an activity over D-Bus; Lapis Manager is
   the reference exporter (Android images, Android app launches).

## Non-goals (v1)

- Not a replacement for the status bar, notifications or the control centre.
- No always-on ambient display; the island is hidden when idle.
- No custom theming beyond an accent colour and a density.

## v2 redesign: a universal activity hub

v1 showed one activity. v2 turns the island into a **universal, extensible
system hub**: any Bayu service or app presents live state through one shared
architecture, visual language and spring engine. Everything stays pure C++20
on the existing Skia / EGL + GLESv2 stack — no external UI or animation
libraries; `island_spring.h` is the only motion engine.

### Activity architecture

Every activity is an `IslandActivity` carrying:

- `id` — the provider's own string; the same id updates in place.
- `category` — a semantic tier (below); `priority` orders within and across.
- `wants_frame_callback()` — true while the activity needs continuous frames
  (a visualizer, an animated equalizer, a live countdown). The island ticks
  the compositor's frame callbacks **only** when an active activity wants
  them, so an idle or static island costs nothing.

**Categories**, highest first (the priority tiers):

| Category | For | Example |
|---|---|---|
| `CriticalAlert` | things that must not be missed | low battery, privacy alert |
| `TransientHUD` | brief feedback that auto-collapses | volume change, Wi-Fi connected |
| `ActiveCallRecording` | ongoing call / recording | screen recording, agent control |
| `LiveProgress` | progress that completes | download, PackageKit update |
| `Media` | Now Playing | MPRIS music |
| `Idle` | nothing | — |

Each activity supplies a **compact view** (leading + trailing slots flanking
the notch) and an **expanded view** (a rich interactive card). When two
activities run at once the island can enter **Split mode**: a primary pill
plus a secondary circular bubble.

### State machine

| State | Shown when | Shape |
|---|---|---|
| Hidden / Idle | no activity | nothing (or a minimal anchor) |
| Compact | one activity, at rest | pill, ~180–260 × 36 |
| Split | two concurrent activities | primary pill + secondary bubble |
| Transient alert | a brief event fires | auto-expanding toast, collapses after a timeout |
| Expanded | hover / click / trigger | rich card, ~420–720 × 120–180, sized by the activity |

Every transition between states is driven by `island_spring.h` and stays
**interruptible mid-flight** — a new target re-anchors the spring, it never
snaps.

### Shared visual language (Skia glassmorphism)

One cohesive shell for all activities:

- **Morphing notch geometry**: a single continuous `SkPath` anchored at the
  top centre with a concave inverted-U cutout around the notch, smooth cubic
  bézier fillets (`cubicTo`). Outer corner radius 18–28 px; width, height and
  radius interpolate through the spring on every state and activity change.
- **Dark glassmorphism**: clip to the container path, backdrop blur
  (`SkImageFilters::Blur`, σ 18–24) where the render pass supports it, then a
  deep translucent dark tint (`SkColorSetARGB(200, 14, 16, 26)`).
- **Luminous border**: a 1.0–1.5 px stroke along the container path with a
  linear gradient — cyan `#5CE1E6` → violet `#9B6BFF` → magenta `#E066FF` at
  ~40 % alpha. Activities tint the accent subtly (emerald for charging,
  amber/red for low battery or privacy).
- **Elevation shadow**: a soft outer drop shadow (`SkImageFilters::DropShadowOnly`,
  dy 14, σ 22, `rgba(0,0,0,0.55)`).
- **Typography**: a clean hierarchy — a tracked uppercase 10 px eyebrow, a
  bold 15–16 px title, a muted 13 px subtitle, and HarfBuzz `tnum` tabular
  numerals for every timer, percentage and metric.

### Built-in system activities

| Activity | Source | Compact | Expanded / alert |
|---|---|---|---|
| Media (reference rich) | MPRIS | mini album art + 4-bar equalizer | 3-column card: art + `NOW PLAYING` eyebrow + title + artist + gradient scrubber (elapsed / −remaining, interactive seek) · multi-layer sine-wave visualizer · previous / glowing gradient-ring play-pause / next + micro-actions |
| Volume HUD | PipeWire | — | transient spring volume bar, gradient fill, mute icon, sink switcher |
| Battery | UPower | — | transient: charging pulse (emerald), % + time-to-full/empty; low-battery amber/red |
| Connectivity | NetworkManager / BlueZ | transient / compact | Wi-Fi / Bluetooth connected (device icon + battery %) |
| Background progress | PackageKit, `org.bayu.Downloads` | circular progress ring | linear bar + status label |
| Live activities & privacy | `org.bayu.Island` | — | notifications / quick alerts (icon, title, body, actions), timers / stopwatch (live tabular countdown), privacy indicators (camera / mic / screen-share dot + quick-stop) |

### Interaction

- Hover or click to expand; `Escape` or a click outside collapses.
- The scroll wheel over the island cycles between stacked active activities
  (or adjusts volume while the Audio HUD is focused).
- All transitions are spring-driven and interruptible.
- The Wayland input region (`wl_region`) is recomputed to the animated
  bounding box, so clicks outside the island pass through cleanly.

### Testing

- Activity manager: priority arbitration, stacking, timeout expiry.
- `SkPath` notch geometry bounds across Compact, Split and Expanded.
- `island_spring.h`: convergence and mid-flight target interruption.
- D-Bus payload parsing: MPRIS time, UPower %, PackageKit progress, generic
  `org.bayu.Island` activity.
- Runtime: zero unnecessary redraws when idle or paused; seamless
  glassmorphism and a continuous notch border on GLESv2, no clipping artifacts.

## Behaviour

### States

| State | Shown when | Shape |
|---|---|---|
| Hidden | no activity | — |
| Collapsed | an activity is active | pill, icon + one line of text |
| Expanded | hover or click on the pill | card: title, subtitle, progress, up to 3 actions |
| Morphing | collapsed ↔ expanded | spring-driven, ~200 ms to settle (see [Animation and motion](#animation-and-motion)) |

### One activity at a time

Like Apple's island, only one activity owns it. Priority: recording > agent
control > Android app launch > download progress > informational. The rest
wait in a queue and take over when the current one ends.

### Interaction

- Hover or click the pill → expand.
- Click an action → run it (`Open`, `Stop`, …) and keep the island if the
  activity continues.
- Escape, a click outside, or ~6 s without the pointer over it → collapse.
- The collapsed pill's click expands; the expanded card's ✕ ends the
  activity (or hides it until the next update, for external activities).

The island is a `Notification`-role window with a `Normal` focus policy, so
it can take the keyboard: clicking it activates it and Escape (a window
shortcut) collapses the expanded card. The ~6 s timer collapses it on its
own too, so Escape is never the only way back.

### Placement

Top centre of the primary output, below the status bar in the Dock layout;
in the Panel layout (bar at the bottom) it stays top centre, so the position
is the same in both layouts. The island floats: it reserves no work area,
like the panel's floating state (`kFloatingBottom = 16`).

## Triggers (v1)

| Activity | Source | Signal |
|---|---|---|
| Now playing (media) | any MPRIS player | `ControlCenterServices::media()` |
| Android app launch | lapis / `ApplicationLauncher` | task windows, `org.bayu.AppRuntime` |
| Android image download | Lapis Manager / Bayu Store | D-Bus `org.bayu.Downloads` |
| Screen recording | `ScreenCapture` | `setRecording` |
| Agent control | computer control | `setAgentControl` |
| Any app's activity | any exporter | D-Bus `org.bayu.Island` |

## Data model

An activity carries:

- `id` — the exporter's own string; updates with the same id replace in place.
- `kind` — `status`, `progress` or `toggle`.
- `icon` — a standard icon name.
- `title`, `subtitle` — translatable strings.
- `progress` — 0–100 for `kind = progress` (clamped, like the tray card's).
- `accent` — `#RRGGBB`, optional; falls back to the theme accent.
- `density` — `compact` or `comfortable`, the same property the tray summary
  card reads (`x-bayu-tray-density`).
- `actions` — up to 3 `{ label, icon, actionId }`.

### D-Bus API — `org.bayu.Island` at `/Island`

Following the shell's conventions (`org.bayu.Osd` at `/Osd`,
`org.bayu.Launcher` at `/Launcher`, `org.bayu.Dock` at `/Dock`):

- `Show(activity)` — show or raise the island with this activity.
- `Update(activity)` — update it in place (same id).
- `Hide(id)` — remove it; the next queued activity takes over.
- `SetEnabled(enabled)` — the Settings > Desktop toggle: turn the island on
  or off. It writes `Shell/Island`, so the choice survives the session.
- Property `Active` — the current activity; `Expanded` — whether it is open;
  `Enabled` — whether the island is on.

The tray summary card's `x-bayu-*` properties (accent, density, series) are
a possible later bridge: tray items that carry summary data could appear in
the island without a new exporter. v1 does not depend on it.

### Downloads — `org.bayu.Downloads` at `/org/bayu/Downloads`

Downloads from any app (the store, the installer, a browser) and the system
update download are mirrored as `LiveProgress` activities by
`shell/downloads/downloads_monitor.{h,cpp}`:

- `Create(properties: a{sv}) -> id` — start a download. Properties: `name`,
  `subtitle`, `icon`, `bytesDone`, `bytesTotal`, `progress` (0–100, used
  when `bytesTotal` is 0).
- `Update(id, properties)` — merge progress into the running download.
- `Finish(id, canceled, error)` — end it: a completed card shows *Download
  complete* for 3 s, a canceled one hides at once, and a failed one stays as
  a red `CriticalAlert` until closed.
- Signal `CancelRequested(id)` — the user pressed Cancel; the downloader
  should stop its transfer and call `Finish` with `canceled = true`.

While running, the card shows the amount ("48,2 MB dari 120 MB" through the
system locale) when the total is known, or the reported percentage/subtitle
otherwise. A download of at least 10 MB peeks the island open once after
1,2 s; the Cancel action shows *Canceling...* until `Finish` arrives.

## Visual design

- **Shape**: a pill, fully rounded when collapsed (`height / 2`), 12–16 px
  radius when expanded (`kFloatingRadius = 12` is the precedent).
- **Surface**: a dark, near-opaque pill in both themes — Apple's Dynamic
  Island is a black cutout — with light content over it. A glass blur
  (`render/glass.h`) keeps a subtle depth.
- **Ink**: light over the dark pill — a white title, a dimmer subtitle and
  percent, and light action pills with dark ink by the contrast rule. The
  activity's accent carries through its icon.
- **Sizes**: collapsed 36 px high; expanded 360 px wide (`compact`: 300),
  matching the tray card's `SummaryMetrics`.
- **Motion**: spring-driven, see [Animation and motion](#animation-and-motion).

## Animation and motion

**Spring physics, not keyframes.** One damped spring drives the whole morph
between collapsed and expanded — the same model `ui::Scroller` already uses
for its coast (semi-implicit Euler):

```
x'' = -ω² (x - target) - 2ζω x'
```

- The spring's value is the expansion progress, 0 (collapsed pill) to 1
  (expanded card). Width, height and radius are interpolated from that one
  progress, so the whole shape morphs as a single cohesive object — the
  Apple-island feel — rather than three dimensions drifting apart.
- ω from a frequency of ~3 Hz, damping ζ ≈ 0.75: a gentle spring, ~0.3 s to
  settle with a soft overshoot — calm and alive, not a snappy pop.
- Semi-implicit Euler stepped by the real frame delta (`FrameClient::tick`'s
  CLOCK_MONOTONIC time): stable and frame-rate independent. The delta is
  clamped (≤ 1/30 s) so a dropped frame cannot explode the spring, and
  split into substeps of ≤ 1/120 s so the integrator stays inside its
  stability region at 30, 60 and 144 Hz alike.
- Rest criterion: |x − target| < 0.5 px and |v| < 2 px/s → snap to the
  target and stop ticking.

**The content moves with it.** The icon and the title glide between the
collapsed and expanded arrangements; the expanded-only rows (subtitle,
progress, actions, close) crossfade in on the same progress, so nothing
pops. The progress track fades in with the card.

**Entrance and exit.** The island does not appear or vanish instantly: on
show it fades and scales up from a small, hidden state (presence 0 → 1),
and on hide it fades and scales back down (presence 1 → 0) before the
window closes. That is a second, short eased animation (`ui::Animation`,
OutCubic, ~300 ms), orthogonal to the morph.

**Why it stays light:**

- O(1) state — one position and one velocity for the morph, a handful of
  flops per frame, no allocation while animating.
- Driven by `FrameClient`: it ticks only on rendered frames, and only while
  the spring moves. At rest it stops ticking — zero CPU, no wakeups while
  the island is idle or settled.
- The island is a small surface: damage-based repaint touches only the
  pill's pixels, not the screen.
- Layout caches the text measurements, so a morph tick repositions without
  re-measuring.

**What moves:**

| Transition | Motion |
|---|---|
| collapsed → expanded | the progress spring; width, height and radius interpolate together; the expanded-only rows crossfade in on the same progress |
| expanded → collapsed | the same spring reversed; the content crossfades out |
| activity swap | the content crossfades in place; the pill springs to the new content's width |
| show | fade + scale up (presence 0 → 1), ~300 ms |
| hide | fade + scale down (presence 1 → 0), then the window closes |
| reduced motion | every transition snaps to its target, nothing animates |

**Tuning constants** live in `island_spring.h` (pure, unit-tested):
`kFrequencyHz`, `kDamping`, `kSettleDistance`, `kSettleVelocity`,
`kMaxDeltaSeconds`, `kMaxSubstepSeconds`.

## Implementation plan (bayu-compositor)

A new component under `src/shell/island/`:

| File | Role |
|---|---|
| `island.h/.cpp` | the `Component`: owns the view, the activity queue, the `org.bayu.Island` service |
| `island_view.h/.cpp` | the `ShellWindow` surface: pill/card painting, the spring morph, hover and click |
| `island_activity.h` | the activity model and its D-Bus parsing (pure, unit-testable) |
| `island_spring.h` | the damped-spring integrator (pure `step(dt)`, unit-testable without a scene; the scroller's model, lifted out) |
| `island_style.h` | pure geometry and colour logic, like `summary_style.h` |

Integration:

- `CompositorShell::addComponent(std::make_unique<shell::Island>(...))` in
  `core/compositor_shell.cpp`, like every other shell component.
- Placement from `Shell::outputs()` and the work area.
- Internal triggers hook the existing signals: `StatusBarWindow::setRecording`
  and `setAgentControl` already exist; the island subscribes to them.
- A "Dynamic Island" toggle in Settings > Desktop (the `settings` component),
  on by default.

## Testing

- Unit tests for the pure logic: activity parsing, priority, geometry, the
  percent clamp — the pattern `summary_style.h`'s tests already use.
- Unit tests for the spring integrator: it settles from any start offset,
  the overshoot stays within the tuned ζ, and the result is frame-rate
  independent (the same rest position stepped at 30, 60 and 144 Hz).
- A headless view test per activity kind against a fake exporter, like the
  tray card's view test.
- Pixel tests under `tests/shell/`.
- Manual verification on a running IGOS 2026.1 session (`STAGE=out/stage
  JOBS=4 ./build.sh`, install, screenshot) before the PR, as with the tray
  summary card.

## Rollout

- On by default; the Settings > Desktop toggle turns it off.
- Translated into the shell's twelve languages via the component's
  `update-translations` target.
- No new runtime dependencies: D-Bus and the existing toolkit.

## Open questions

1. **Panel layout position**: top centre in both layouts (proposed, for
   consistency) or above the panel?
2. **Overlap**: should the island hide while the launcher or control centre
   is open, or float above them (proposed)?
3. **Multi-output**: decided — v1 places the island on the primary output
   only (implemented: `place()` uses `Shell::output({})`, the primary one).
4. **Naming**: "Island" in code, "Dynamic Island" in docs and marketing
   (proposed).