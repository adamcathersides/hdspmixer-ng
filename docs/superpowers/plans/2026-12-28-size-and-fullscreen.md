# Size and Fullscreen Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Traditional, Scaled and Zoom sizes, and a fullscreen window.

**Architecture:** Everything in `Main.qml` stands on one `stage` item, which is the window's
size divided by the zoom, and is drawn that much larger. `Theme.zoom` tells the few parts that
measure in the window's or the screen's pixels. At a zoom of 1 nothing differs.

**Tech Stack:** C++20, Qt 6.8 Quick, Qt Test.

**Spec:** `docs/superpowers/specs/2026-12-28-view-modes-design.md`

## Global Constraints

- Traditional is the default and looks exactly as before.
- Zoom is 50-300 %, in steps of 10 % by key.
- No private functions of Qt. Qt 6.8 and later.
- Full builds and tests run on the laptop, never against the real card.

## Review Focus

- A drag at another zoom follows the pointer one to one.
- A menu at the window's edge stays inside at 300 %.
- 64 channels in a small window: 50 % and scroll bars, not less.
- Esc with a menu, a text field or the settings open closes that, not fullscreen.
- A window file with nonsense for size or zoom gives Traditional.

### Task 1: The settings

**Files:** `src/app/look.{h,cpp}`, `src/app/window_memory.{h,cpp}`; test `tests/tst_app.cpp`

**Produces:** `Look.sizing` ("traditional", "scaled", "zoom"), `Look.zoom` (int, 50..300,
default 100), `WindowMemory.fullscreen` (bool).

- [ ] Tests: defaults; kept in the file; nonsense gives the defaults. Fail, implement, pass, commit.

### Task 2: The stage

**Files:** `Main.qml`, `Theme.qml`, `MixerView.qml`, `DragArea.qml`, `MatrixCells.qml`,
`PopupMenu.qml`, `OutputMenu.qml`, `meter_item`, `matrix_item`; test `tests/qml/tst_zoom.qml`

**Produces:** `Theme.zoom` (real), `MixerView.fitWidth`/`fitHeight` (what shows all channels
without scrolling), `Main.zoom`, item `stage`, `MeterItem.zoom`, `MatrixItem.zoom`.

- [ ] Tests: zoom 1 by default; scaled has `maxScrollX === 0 && maxScrollY === 0` for windows
  of 900 x 600 and 2400 x 1400; fold a row and the zoom does not shrink; a fader follows the
  pointer at 200 %; a menu stays in the window; MADI at 640 x 400 is 0.5. Fail, implement, pass, commit.

### Task 3: Keys, settings page and fullscreen

**Files:** `Main.qml`, `SettingsPage.qml`; test `tests/qml/tst_zoom.qml`

- [ ] Tests: Z, Ctrl+Plus, Ctrl+Minus, Ctrl+0, F11; Esc closes the settings first and then
  leaves fullscreen; the former size comes back. Fail, implement, pass, commit.

### Task 4: Pictures and documentation

- [ ] Pictures of main and of this at Traditional are the same. Look at 50, 116 and 300 %.
- [ ] `mixing/window.mdx`, `reference/shortcuts.mdx`, `reference/settings.mdx`, help page. Commit.
