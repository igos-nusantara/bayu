# Bayu Dynamic Island — Pitaloka Modern

Design system for Bayu's Dynamic Island (a top-centre shell overlay in the Bayu Linux
compositor, built with Skia), following the **Pitaloka** design system.
This document drives mockups for a modern redesign that fixes three issues:
1. the placeholder blue circle in file-operation cards,
2. the clock and date disappearing whenever a task is running,
3. missing light/dark theme support.

Everything here is Pitaloka tokens plus the island's measured geometry. Do not invent new
palette hexes.

---

## 1. Visual theme and atmosphere

- **Mood:** calm, precise, native desktop utility. A frosted-glass pill that docks flush into
  the 32 px top panel and springs down into a wide, short card with soft shoulders and large
  rounded bottom corners. Quiet surfaces, one clear accent, crisp typographic hierarchy.
- **Both themes are first-class.** Light is cool-neutral and airy (`#F5F6FA` window,
  `#FFFFFF` cards, `#17191D` text). Dark is deep neutral charcoal (`#1B1B1D` window,
  `#2C2C2E` cards, `#F2F2F5` text). The island shell itself follows the theme:
  - Light shell: frosted white `rgba(250,250,252,0.95)` with a subtle light glass blur.
  - Dark shell: frosted ink `rgba(14,16,26,0.88)` with a subtle dark glass blur.
- **Density:** compact control density. 4 px base spacing scale. Comfortable inner padding
  (16 px horizontal, 14 px vertical) inside cards. No decorative gradients; glass + hairline
  borders + tonal steps do the separation.
- **Imagery:** only the Pitaloka icon tiles and system symbolic icons. No photography.

## 2. Color palette and roles

All values are the Pitaloka semantic tokens (`pitaloka-web.css`).

### Light theme (`data-theme="light"`)

| Token | Hex | Role |
|---|---|---|
| `--pit-bg-window` | `#F5F6FA` | Desktop / window backdrop |
| `--pit-bg-sidebar` | `#F7F8FA` | Secondary surface |
| `--pit-bg-card` | `#FFFFFF` | Island glass base, cards, buttons |
| `--pit-bg-field` | `#EFF0F3` | Inputs, icon buttons, quiet chips |
| `--pit-bg-hover` | `#E9EAEE` | Hover |
| `--pit-bg-selected` | `#E2E4E9` | Selected / pressed |
| `--pit-text-primary` | `#17191D` | Titles, values, primary ink |
| `--pit-text-secondary` | `#6B7280` | Subtitles, metadata |
| `--pit-text-tertiary` | `#9BA1AC` | Eyebrows, placeholders |
| `--pit-text-on-accent` | `#FFFFFF` | Ink on accent / tiles |
| `--pit-border` | `#E1E4E9` | Hairline borders, control stroke |
| `--pit-divider` | `#ECEEF1` | Column dividers |
| `--pit-track-off` | `#D6D8DE` | Progress track |
| `--pit-accent` | `#3385FF` | Progress fill, active state, primary action |
| `--pit-accent-hover` | `#2B73E6` | Primary action hover |
| `--pit-accent-soft` | `#E8F1FF` | Focus tint, soft highlight |
| `--pit-success` | `#2FB457` | Completed, battery healthy |
| `--pit-warning` | `#F0A030` | Warning |
| `--pit-danger` | `#E8453C` | Error, cancel/destructive |
| `--pit-caution-text` | `#C2501E` | Low-battery / caution text |

### Dark theme (`data-theme="dark"`)

| Token | Hex | Role |
|---|---|---|
| `--pit-bg-window` | `#1B1B1D` | Desktop / window backdrop |
| `--pit-bg-sidebar` | `#222224` | Secondary surface |
| `--pit-bg-card` | `#2C2C2E` | Island glass base, cards |
| `--pit-bg-field` | `#3A3A3C` | Inputs, icon buttons, quiet chips |
| `--pit-bg-hover` | `#3A3A3C` | Hover |
| `--pit-bg-selected` | `#3F3F43` | Selected / pressed |
| `--pit-text-primary` | `#F2F2F5` | Titles, values, primary ink |
| `--pit-text-secondary` | `#9D9DA5` | Subtitles, metadata |
| `--pit-text-tertiary` | `#76767C` | Eyebrows, placeholders |
| `--pit-text-on-accent` | `#FFFFFF` | Ink on accent / tiles |
| `--pit-border` | `#3A3A3C` | Hairline borders, control stroke |
| `--pit-divider` | `#343436` | Column dividers |
| `--pit-track-off` | `#4A4A4E` | Progress track |
| `--pit-accent` | `#0A84FF` | Progress fill, active state, primary action |
| `--pit-accent-hover` | `#2B95FF` | Primary action hover |
| `--pit-accent-soft` | `#15345C` | Focus tint, soft highlight |
| `--pit-success` | `#2FB457` | Completed, battery healthy |
| `--pit-warning` | `#F0A030` | Warning |
| `--pit-danger` | `#FF453A` | Error, cancel/destructive |
| `--pit-caution-text` | `#FF9F6A` | Low-battery / caution text |

### Icon tile palette (same in both themes, white glyph)

| Tile | Hex | Typical activity |
|---|---|---|
| blue | `#2D7CF6` | Default / system activity |
| indigo | `#5B5BE6` | Agent control |
| cyan | `#17B8CE` | Downloads |
| green | `#2FB457` | Completed, copy success |
| orange | `#F0893A` | Moving / transfer |
| red | `#F0555E` | Error, recording, delete |
| pink | `#D858C8` | Media / creative |
| purple | `#7B61FF` | Timer / focus |
| gray | `#7A818C` | Neutral / idle |

## 3. Typography

- **UI font:** `Inter`, fallback `system-ui, sans-serif` (`--pit-font-ui`).
- **Mono / numerals:** `JetBrains Mono`, fallback `ui-monospace, monospace`
  (`--pit-font-mono`). Use **tabular numerals** (`font-variant-numeric: tabular-nums`) for
  the clock, date, timer, progress percent and byte counters.
- **Scale:**
  - Eyebrow / overline: 11 px, weight 600, uppercase, letter-spacing 0.06em, text-tertiary.
  - Card title: 16–17 px, weight 600–700, text-primary, single line, elide.
  - Card subtitle / metadata: 12–13 px, weight 400–500, text-secondary.
  - Percent / progress value: 13 px, weight 600, tabular numerals, text-primary.
  - Action pill label: 13 px, weight 500–600.
  - Collapsed pill title: 13 px, weight 600, text-primary.
  - Clock chip in collapsed pill: 13 px, weight 600, tabular numerals, text-primary; date
    12 px, weight 500, text-secondary.
  - Clock chip in compact/expanded card: 12 px, weight 500, tabular numerals, text-secondary.
- **Font-size setting:** the shell's Appearance font size (`9` pt default) scales hub text from
  0.85× to 1.15×; keep layout robust to ±15% text growth.

## 4. Component stylings

### Shape & geometry (measured from `island_style.h`)

| Part | Value |
|---|---|
| Dock panel height | 32 px |
| Collapsed pill height | 26 px, fully round (`999px`) |
| Collapsed pill width | min 140 px, max 360 px, elastic |
| Expanded card | 640 × 136 px (may grow to fit content) |
| Expanded top corners (shoulders) | 14 px |
| Expanded bottom corners | 24 px |
| Compact card width | 300 px |
| Idle hub | 670 × 240 px, 3 columns 32% / 38% / 30%, 14 px gaps |
| Quick status drawer | 360 px wide, stacked rows |
| Content padding | 16 px horizontal, 14 px vertical |
| Action pill height | 26 px, horizontal padding 12 px, gap 8 px |
| Progress track height | 4 px, rounded |
| Tile radius | 7 px (Pitaloka `--pit-radius-tile`) |
| Control radius | 8 px |
| Card radius | 12 px |

### Island shell (glass)

- Frosted backdrop blur (sigma ≈ 20 px, saturation 2.4) plus a tinted glass layer:
  - Light: `rgba(250,250,252,0.95)` tint, subtle white border `rgba(255,255,255,0.7)` 1 px.
  - Dark: `rgba(14,16,26,0.88)` tint, subtle border `rgba(255,255,255,0.10)` 1 px.
- Soft drop shadow below the expanded card only; the collapsed pill sits flush in the panel.
- No cyan/violet gradient in either theme. One hairline divider `--pit-divider` where the
  idle hub splits its three columns.

### Activity icon tile (fixes the big blue circle)

- **Never draw a plain colored circle.** Every activity renders its icon inside a Pitaloka
  icon tile: rounded square, radius 7 px, white glyph, tile color by activity.
- Collapsed pill: 20 px tile (or 18 px glyph area), followed by 8 px gap and the title.
- Expanded card hero: 48 px tile (`kExpandedIconSize`), radius 10–12 px, followed by 12 px
  gap to the text column. Glyph ≈ 24 px, white, optically centred.
- File-operation mapping (from `operationIcon()`):
  - Copy → `edit-copy` icon, blue tile `#2D7CF6` (or cyan `#17B8CE`).
  - Move → `edit-cut` icon, orange tile `#F0893A`.
  - Delete / Trash → `edit-delete` / `user-trash`, red tile `#F0555E`.
  - Link → `insert-link`, cyan `#17B8CE`.
  - Rename → `edit-rename`, indigo `#5B5BE6`.
  - Compress / Extract → `package-x-generic`, purple `#7B61FF`.
  - New folder → `folder-new`, gray `#7A818C` or blue.
  - Default / unknown → `folder` or generic activity glyph, blue `#2D7CF6`.
- Error activities (e.g. copy failed): red tile `#F0555E` with an alert glyph, plus
  `activity.error` text in `--pit-danger`.
- Recording: red tile with record dot. Agent control: indigo tile with sparkle/robot glyph.
  Media: album art if available, else pink tile with note glyph.

### Clock + date chip (fixes disappearing clock)

The clock and date must remain visible in **every** state, not only when idle.

- Format: Indonesian locale pattern `ddd d MMM  HH:mm` (e.g. `Rab 30 Des  12:41`), with
  tabular numerals. In the chip the date (`Rab, 30 Des`) and time (`12:41`) may be split into
  two lines or one line with a dot separator.
- **Idle collapsed pill:** clock + date is the primary content, centred:
  `[clock glyph] Rab 30 Des · 12:41`, plus a small notification badge (red count pill,
  `--pit-danger`, white tabular digits) and a Do-Not-Disturb moon glyph when active. Width
  stays in the 140–360 px band.
- **Active collapsed pill:** layout is
  `[activity tile 20px] [activity title, elided] | [clock+date chip]`.
  The clock+date chip is pinned to the trailing edge and never elided; the activity title
  shrinks/elides instead. The chip uses a quiet tonal surface (`--pit-bg-field` at 70% opacity
  or transparent with a 1 px divider before it) and is not a separate expandable bubble.
  Example: `[copy tile] Menyalin "ign26-bayu-beta6.iso" ke "arissupriy"  12:41`.
  On narrow widths show `12:41` and keep the date on the expanded/compact card.
- **Split state (primary + secondary + overflow):** the clock chip sits at the far right after
  the `+N` overflow cluster. Secondary bubble text remains the secondary activity title.
- **Expanded card (Card):** the eyebrow row keeps the activity state; the clock+date chip
  sits at the top-right of the card header, left of the 26 px close button, in 12 px
  text-secondary tabular numerals (`Rab 30 Des · 12:41`).
- **Compact card (300 px, focused secondary activity):** the clock+date chip is the top-right
  element of the header row, the eyebrow reads `AKTIVITAS LAIN`, and both remain visible;
  body shows the activity title/subtitle and its progress if any.
- **Idle hub:** the clock and date are already the first column; keep the big time + date
  header there.

### Progress row (expanded card)

- Header row: 48 px activity tile, then the activity eyebrow (`SEDANG BERJALAN` / `IN PROGRESS`,
  11 px uppercase text-tertiary), with the clock+date chip and the 26 px close button pinned at
  the right.
- Title row: the activity title (16–17 px semibold text-primary) spans the full content width
  beneath the header row, so a long title like
  `Menyalin “ign26-bayu-beta6.iso” ke “arissupriy”` is not elided.
- Subtitle line: `812,6 MB dari 1,3 GB` (12–13 px text-secondary, tabular numerals) with
  percent (`62%`, 13 px semibold, tabular) aligned to the right of the track or on its own
  right edge.
- Progress track: 4 px tall, rounded 2 px, `--pit-track-off` background, `--pit-accent`
  fill with a rounded cap. Animated fill.
- Action row: 26 px pills. Default action pill uses `--pit-bg-field` surface with
  text-primary label and a hairline border; Cancel is a secondary pill (not a filled white
  pill on dark); destructive label uses `--pit-danger`. Hover `--pit-bg-hover`, pressed
  `--pit-bg-selected`, focus ring 2 px `--pit-accent` offset 2 px. Icon optional, 14 px.

### Media card (expanded)

- Left: 48 px album art (rounded 10 px) or pink icon tile fallback.
- Middle: eyebrow `NOW PLAYING`, title 16 px semibold, artist 12 px text-secondary, and a
  4 px scrubber with elapsed/total time in tabular numerals.
- Right: 36 px previous / 44 px play-pause / 36 px next circular controls on `--pit-bg-field`
  with text-primary glyphs, hover `--pit-bg-hover`.

### Level HUD (volume / brightness / keyboard backlight / microphone)

- Compact progress card: tile with the matching symbolic icon
  (`audio-volume-high-symbolic`, `display-brightness-symbolic`, etc.), title `Volume`,
  subtitle level or `Muted`, 4 px progress track, and a draggable knob-less track.
  Auto-hides after 1.5 s. Same light/dark shell.

### Idle hub (expanded, no task)

- Three columns separated by hairline dividers:
  1. Calendar (32%): month header with chevrons, weekday row, 6-week date grid, today as a
     filled accent circle with white text; notifications badge.
  2. Notifications (38%): eyebrow `NOTIFIKASI` + "hapus semua" ghost action; up to 3 rows
     with 28 px icon tile, title 13 px semibold, time 11 px text-tertiary, body 12 px
     text-secondary; empty state copy.
  3. Quick controls (30%): two-column quick toggle grid (Wi-Fi, Bluetooth, Do Not Disturb,
     Night Light, etc.) as 28 px icon tiles with 11 px labels; active toggles use
     `--pit-accent` tint (`--pit-accent-soft` background, accent glyph). Timer quick action
     starts the 25-minute focus timer.

### Quick status drawer

- 360 px wide stacked list of overflow activities: 28 px icon tile, title 13 px semibold,
  subtitle 12 px text-secondary, percent right-aligned tabular. Row height 44 px, hairline
  divider between rows.

### Interaction states (every interactive element)

- Default, hover (`--pit-bg-hover`), pressed (`--pit-bg-selected`), focus-visible
  (`outline: 2px solid var(--pit-accent); outline-offset: 2px`), disabled
  (`--pit-bg-field` background, `--pit-text-tertiary` label, no pointer).

## 5. Layout principles

- Base unit 4 px; use 4 / 8 / 12 / 16 / 24 / 32 px steps.
- Collapsed pill: single horizontal row, vertically centred, 16 px horizontal pad (12 px when
  both primary and clock chip are present), gaps 8–10 px.
- Expanded card: three-zone vertical stack — header row (48 px tile + eyebrow, right-aligned
  clock chip and close), full-width title row, and footer (subtitle+percent row, progress
  track, actions row). All aligned to a 16 px content inset.
- Idle hub: explicit three-column grid with 14 px gaps and 1 px dividers; text never wraps
  outside its column.
- Prevent clipping: long titles elide to the right; clock chip and close button have fixed
  widths and are never overlapped by the title.
- Contrast: AA minimum (4.5:1 body text, 3:1 large text and UI controls) in both themes.
- Spacing and radii in mockups should be drawn at 1× logical pixels, then shown at 2× for
  legibility on the board if needed.

## 6. Stitch generation notes

- Atmosphere keywords: Pitaloka, cool-neutral light, charcoal dark, frosted glass,
  hairline borders, rounded pill, soft shoulders, tabular numerals, icon tiles, restrained
  accent, modern desktop OS, Bayu Linux.
- Canonical colors to use by name: Pitaloka Window, Pitaloka Card, Pitaloka Field,
  Pitaloka Text Primary, Pitaloka Text Secondary, Pitaloka Border, Pitaloka Accent,
  Pitaloka Accent Soft, Pitaloka Danger, Pitaloka Success, Pitaloka Warning, Tile Blue,
  Tile Orange, Tile Red, Tile Purple, Tile Cyan, Tile Green, Tile Gray.
- Screens to generate (Canvas nodes, desktop size ≥ 1440 × 884):
  1. **`screens/light-states.html`** — Light theme board on a `#F5F6FA` desktop backdrop with
     a subtle top panel and soft window silhouettes. Show the Dynamic Island states stacked
     with captions, each rendered as the real glass pill/card:
     - Idle collapsed pill with clock+date + notification badge.
     - Active collapsed pill: file copy title + clock+date chip.
     - Expanded file-copy card (640 × 136): blue copy icon tile (no plain circle), eyebrow,
       title, "812,6 MB dari 1,3 GB", 62% progress bar, Cancel pill, top-right clock+date chip
       and close button.
     - Compact card (300 px) for a secondary activity with clock+date chip.
     - Expanded media card (Now Playing).
     - Idle hub (670 × 240) with calendar, notifications, quick controls.
     - Quick status drawer (360 px).
  2. **`screens/dark-states.html`** — The same board and the same seven states in Pitaloka
     dark theme (`#1B1B1D` backdrop, `#2C2C2E` card surfaces, `#F2F2F5` text, `#0A84FF`
     accent).
  3. **`screens/light-fixes.html`** — Light theme, "before → after" board for the three
     fixes with clear labels: (a) blue circle → icon tile, (b) clock missing while task
     running → clock+date chip persisted in collapsed/compact/expanded, (c) dark-only →
     light theme support. Use the same island visuals as screen 1.
  4. **`screens/dark-fixes.html`** — Dark theme version of screen 3.
- Keep all text in Indonesian, matching the real UI strings:
  `SEDANG BERJALAN`, `Menyalin “ign26-bayu-beta6.iso” ke “arissupriy”`,
  `812,6 MB dari 1,3 GB`, `62%`, `Batal`, `Rab 30 Des`, `12:41`, `SEKARANG DIPUTAR`,
  `BERIKUTNYA`, `Volume`, `Kecerahan Layar`, `NOTIFIKASI`, `Semua bersih`.
  (Use `Rab 30 Des · 12:41` for the clock chip.)
- Do not draw the old plain blue circle anywhere except inside a clearly labelled "before"
  example on the fixes boards.
- Use Inter for UI text and tabular numerals for every clock, percent and byte counter.
  Include only decorative desktop context behind the island; the island states must be the
  visual focus, crisp and readable.
