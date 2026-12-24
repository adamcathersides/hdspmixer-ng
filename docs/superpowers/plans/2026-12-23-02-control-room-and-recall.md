# hdspmixer-ng Plan 2: Control Room and Recall

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Main, Speaker B, Phones and talkback roles with dim and mono; undo/redo; eight snapshots; fader, mute and solo groups; themes and meter settings.

**Architecture:** Roles and monitor switches live in `core::Mixer`, because they shape the gains. History and group arithmetic are pure `core` classes that the `Engine` drives. The service stays the only owner of state; the client learns the new state through protocol version 3 and a foldable panel at the right of the window shows it.

**Tech Stack:** As Plan 1: C++20, CMake + Ninja, Qt 6.6+, ALSA.

**Spec:** `docs/superpowers/specs/2026-12-22-hdspmixer-ng-design.md`

**Plan series, revised:** 1 done. 2 this plan. 3 MIDI. 4 OSC and parameter reference. 5 parity and hardening: layout presets, hidden channels, free routing mode, default presets, file save/load, old preset import, several cards, loopback, clock status, sleep, saving off the mixer thread, a lock per card. 6 packaging and docs.

## Global Constraints

- C++20; Qt >= 6.6; GPL-2.0-or-later, SPDX line in every source file.
- `core` links neither Qt nor ALSA.
- One thread owns mixer state. No mutexes or worker threads touch it.
- Automated tests never open a real card and never open a window on a desktop: `QT_QPA_PLATFORM=offscreen`, simulated card, temporary sockets and config folders. Never start, stop or signal a running `hdspmixerd`, `hdspmixer-ng` or `hdspmixer` that the test did not start.
- MIDI/OSC/socket in to backend write: under 5 ms, 99th percentile.
- The UI never waits for the service before the control that is being moved moves.
- Never cause a level jump the user did not ask for.
- Channel numbers are 1-based in paths, JSON and UI, 0-based in C++.
- Anything stored that outlives a layout (roles, groups) names channels by `"<row>/<channel id>"`, as names do. An entry whose channel the present layout lacks is kept in the file and has no effect.
- UI text: sentence case, plain words, `qsTr`. Colours and sizes from `Theme`. Every control works by keyboard and has an accessible name.
- Files, comments, tests and commits hold no personal data: no user or host names, no home paths.
- Work in the worktree and its own `build/`. Build and test: `cmake -B build -G Ninja && cmake --build build && ctest --test-dir build -j8 --output-on-failure`

## Review Focus

1. **Sample rate changes while dim is on:** Main stays dimmed at the new rate; it must never come up 20 dB louder. (Task 4)
2. **The window dies or loses focus while Talk is held:** talkback ends. (Tasks 6, 8)
3. **A restart puts the saved mix back** after another mixer changed the card's levels; "Read from card" was dropped at the user's request. (Task 11)
4. **A grouped fader is pulled to off and back up in one drag:** the others return to their own levels. (Task 5)
5. **Undo after someone else, or a snapshot, changed the same control:** steps are undone in order and give exactly the earlier values, linked strips included. (Tasks 3, 5)

## File Structure

```
src/core/     param, mixer (extended); history.{h,cpp} groups.{h,cpp} (new)
src/service/  engine.{h,cpp} (extended); snapshots.{h,cpp} (new)
src/ipc/      messages.{h,cpp} (version 3)
src/client/   mixer_client.{h,cpp}, strip_model.{h,cpp} (extended); snapshot_model.{h,cpp} (new)
src/app/qml/  ControlPanel, MonitorSection, SnapshotList, SnapshotRow, GroupGrid, RoleBadge (new); Main, Strip, StripMenu (extended)
tests/        tst_history.cpp tst_groups.cpp (new), others extended
```

---

### Task 1: Faster QML tests

**Files:** Split `tests/qml/tst_strip.qml` (116 s of a 116 s suite) and `tests/qml/tst_matrix.qml` (57 s); shared helpers go to `tests/qml/` files that do not start with `tst_`.

- [ ] **Step 1:** Count the test functions and data rows that `tst_qml -input <file>` reports now, per file.
- [ ] **Step 2:** Split by topic so that no file takes over 35 s. Do not change, drop or weaken a test. CMake finds the files by itself.
- [ ] **Step 3:** Run the suite with `-j8`. Expected: all pass; the total of functions is the same as before, apart from each new file's `initTestCase` and `cleanupTestCase`; wall time under 50 s.
- [ ] **Step 4:** Commit `tests: split the slow QML tests`.

### Task 2: Roles and monitor switches in the mixer

**Files:** Modify `src/core/param.{h,cpp}`, `src/core/mixer.{h,cpp}`; Test `tests/tst_mixer.cpp`

**Interfaces, produces:**
```cpp
enum class Kind { SendLevel, SendPan, Mute, Solo, Link, OutputLevel, MuteMaster, SoloMaster,
                  Dim, DimLevel, Mono, SpeakerB, Talkback, TalkbackLevel,
                  FaderGroup, MuteGroup, SoloGroup };
bool isMixControl(Kind);   // the first eight: what a saved mix or snapshot holds
struct Change { ParamId id; double value; double before = 0.0; }; // before: set by Mixer, never sent
struct Roles {             // output pairs and an input, -1 for none
    int main = -1, speakerB = -1;
    std::array<int, 4> phones{ -1, -1, -1, -1 };
    int talkInput = -1;
    bool operator==(const Roles &) const = default;
};
const Roles &Mixer::roles() const;
bool Mixer::setRoles(const Roles &); // out-of-range and duplicate pairs become -1, the first in declaration order wins; true if changed
```
Paths: `/master/dim`, `/master/dimLevel`, `/master/mono`, `/master/speakerB`, `/talkback/on`, `/talkback/level`, `/group/fader/1`..`4`, `/group/mute/1`..`4`, `/group/solo/1`..`4` (group number in `ch`). Levels are linear, 0..1. Defaults: dimLevel 0.1, talkback level 1, groups 1, the other switches 0. They exist without strips, and `all()` lists them after the old controls.

Rules for `gains()`, for a source with send level `L`, pan `P` to a pair, output levels `Ol`, `Or`:
- Main: silent while Speaker B is on and has a pair. Mono: both sides get `L * 0.5` instead of `L*(1-P)` and `L*P`. Dim, or Talkback on: output levels times `dimLevel`, once, not twice.
- Speaker B's pair, if it has the role: silent unless the SpeakerB switch is on; then Main's sends with B's own output levels, and Main's mono and dim. Without a Main pair the role and the switch do nothing.
- Phones: normal. While Talkback is on, the talk input's gain on each side is the larger of its own and `talkbackLevel * output level`, whatever its mute and other strips' solo say.
- Without a Main pair, dim, mono and the switch to B do nothing.
- `adopt` turns Dim, Mono, SpeakerB and Talkback off, and drops the Speaker B role unless B's pair is all zero at the card. Other roles, levels and groups stay. So `gains()` gives what the card plays.

- [ ] **Step 1: Write failing tests**, one per rule above, with a 9652 at single speed, Main pair 0, B pair 1, Phones pair 12, talk input 25. Among them:
```cpp
// source 0: level 1, pan 0 to Main; source 1: level 1, pan 1; outputs 1
QCOMPARE(gain(src0, mainL), 32768);  // plain
// mono:      src0 -> mainL 16384, mainR 16384; a centred source keeps its gains
// dim:       src0 -> mainL 3277; dim and talkback together also 3277
// speakerB:  src0 -> mainL 0, bL 32768; with b output 0.5: 16384
// B off:     every gain to pair 1 is 0 even if sends to it are not
// talkback:  input 25, muted -> phones L and R 32768; its Main gain unchanged by talkback apart from dim
// no roles:  gains() equal to those of Plan 1 for a random mix (all switches on)
// adopt:     with every switch on, adopt(read) then gains() == read, B playing and B silent
```
  Also: `toPath`/`fromPath` round trips for every new control, `/group/fader/5` and `/talkback/1` rejected; `before` holds the old value for `set`, `setCell`, `restore`, link changes and partners.
- [ ] **Step 2:** `ctest -R tst_mixer`. Expected: does not compile.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Whole suite. Expected: PASS; saved mixes still hold only mix controls (`toJson` in `engine.cpp` must skip the others).
- [ ] **Step 5:** Commit `core: roles, dim, mono, speaker switch and talkback`.

### Task 3: History and group arithmetic

**Files:** Create `src/core/history.{h,cpp}`, `src/core/groups.{h,cpp}`; Test `tests/tst_history.cpp`, `tests/tst_groups.cpp`

**Interfaces, consumes** `Change::before`. **Produces:**
```cpp
class History {
public:
    static constexpr size_t kMaxSteps = 200;
    // One user action. It joins the newest step if that came from the same origin and
    // has the same edit number; or if both edit numbers are 0, the first control is the
    // same and less than 1000 ms have passed since that step last grew. Clears redo.
    void add(const std::vector<Change> &, int origin, int64_t edit, int64_t nowMs);
    // The value a control had before the step that such an action would join; nullopt if none.
    std::optional<double> before(const ParamId &first, const ParamId &control, int origin, int64_t edit, int64_t nowMs) const;
    std::vector<Change> undo(); // values to store, in no special order; empty if none
    std::vector<Change> redo();
    bool canUndo() const; bool canRedo() const;
    void clear();
};
enum class GroupKind { Fader, Mute, Solo };
struct Strip { Row row; int ch; auto operator<=>(const Strip &) const = default; };
struct Groups { std::array<std::array<std::set<Strip>, 4>, 3> members; }; // by GroupKind, number
// What else to set when a user sets id to value: ids and values for Mixer::set.
// base gives a control's value at the start of the gesture.
std::vector<Change> followers(const Mixer &, const Groups &, const ParamId &id, double value,
                              const std::function<double(const ParamId &)> &base);
```
Joining keeps the first `before` and the latest value of each control; controls that are back where they began leave the step, and an empty step is removed. Only mix controls are recorded.

Followers: `SendLevel` moves the other input and playback members' sends to the same pair, `OutputLevel` the other output members; each to `base(member) * value / base(id)`; nothing follows if `base(id)` is 0. `Mute` and `Solo` give every member the same value; outputs have neither. A group whose switch is 0 does nothing. A strip in several groups moves each other strip once. A linked partner of the moved strip is not a follower. Pan, link and matrix edits have no followers.

- [ ] **Step 1: Write failing tests** for every sentence above, among them: 300 adds leave 200 steps; drag 1 -> 0.2 -> 1 with one edit number leaves no step; 999 ms joins and 1000 ms does not; another origin does not join; undo then redo gives the exact doubles; members at 1.0 and 0.25, first pulled to 0 then 0.5 in one gesture gives 0 then 0.125.
- [ ] **Step 2:** Run. Expected: does not compile.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `ctest -R 'tst_history|tst_groups'`. Expected: PASS.
- [ ] **Step 5:** Commit `core: undo history and groups`.

### Task 4: Roles and monitor state in the service

**Files:** Modify `src/service/engine.{h,cpp}`, `src/service/store.cpp`; Test `tests/tst_engine.cpp`

**Interfaces, produces:**
```cpp
enum class Role { None, Main, SpeakerB, Phones1, Phones2, Phones3, Phones4 };
void Engine::setRole(int pair, Role);      // takes the role from its present pair, and the pair's present role
void Engine::setTalkInput(int input);      // -1 for none
signals: void rolesChanged();              // read them from mixer().roles()
```
File, all optional: `"roles":{"main":"output/adat1.1","speakerB":...,"phones1":...,"talkInput":"input/spdif.l"}` (a pair goes by its left channel) and `"monitor":{"<path>":value}` for Dim, DimLevel, Mono, SpeakerB, TalkbackLevel and group switches that are not at their default. `Store` rejects a file whose new members have the wrong types, as for the others.

- [ ] **Step 1: Write failing tests:** roles and monitor switches come back after a restart, Talkback never does; with dim on, a change from 48 to 96 kHz writes no gain to a Main output that is above its dimmed value, including while the change is in progress (check every write of the simulated card); a role whose channel 96 kHz lacks is back at 48 kHz; `readFromCard` with dim, mono and B on writes nothing to the card and turns them off, and says so to clients through `reset`; a file of Plan 1 loads unchanged; starting with a Plan 1 file writes no gain; wrong types in `roles` or `monitor` make the file `.bad`; a stock mixer running at start still means that nothing is written.
- [ ] **Step 2:** Run. Expected: does not compile.
- [ ] **Step 3:** Implement. Carry monitor values into every new `Mixer`, before anything can be flushed. If adoption dropped the Speaker B role, save that.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `service: roles and monitor switches`.

### Task 5: Undo, groups and snapshots in the service

**Files:** Modify `src/service/engine.{h,cpp}`, `src/service/store.cpp`; Create `src/service/snapshots.{h,cpp}`; Test `tests/tst_engine.cpp`

**Interfaces, consumes** Tasks 3 and 4. **Produces:**
```cpp
// set, setCell and restoreSend get a last parameter: qint64 edit = 0
void Engine::undo(); void Engine::redo();
bool Engine::canUndo() const; bool Engine::canRedo() const;
void Engine::setGroupMember(GroupKind, int group, Row, int ch, bool member); // a linked partner goes along
const Groups &Engine::groups() const;      // of the present layout
struct SnapshotInfo { QString name; bool filled; };          // filled: has a mix for the present speed
std::array<SnapshotInfo, 8> Engine::snapshots() const;
int Engine::activeSnapshot() const;        // last stored or recalled, -1 for none
bool Engine::snapshotModified() const;     // a mix control has changed since
void Engine::storeSnapshot(int); void Engine::recallSnapshot(int);
void Engine::renameSnapshot(int, const QString &); void Engine::clearSnapshot(int);
signals: void historyChanged(); void groupsChanged(); void snapshotsChanged();
```
A snapshot holds the mix controls of one or more speeds; storing replaces only the present speed's. Recall does nothing if there is none for the present speed. It leaves names, roles, groups and monitor switches alone, sets exact values without linking or groups, writes only changed crosspoints, and is one undo step. Default name `Snapshot 1`..`8`; names go through `cleanName`; clearing restores the default name. History is cleared by a new layout and by adoption. Undo and redo emit `changed` with origin 0, so that whoever asked is told, too.
File, optional: `"groups":{"fader":[["input/adat1.1"],[],[],[]],"mute":[...],"solo":[...]}`, `"snapshots":[{"name":"Tracking","speeds":{"single":{"<path>":value}}}, ...]` (8 entries, `{}` for an unused one).

- [ ] **Step 1: Write failing tests:** every sentence above; group drag through off and back with one edit number; undo of a group move returns all members at once; undo after a recall, then again for the edit before it; recall with dim on keeps Main dimmed; recall of a mix with solos and links gives `all()` equal to the stored one; snapshots and groups survive a restart, a rate change and channels missing at the other rate; modified goes on with a fader and not with dim; history and groups are untouched when nothing changed.
- [ ] **Step 2:** Run. Expected: does not compile.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Whole suite and `build/bench_latency`. Expected: PASS; p99 under 1 ms with two full fader groups active.
- [ ] **Step 5:** Commit `service: undo, groups and snapshots`.

### Task 6: Protocol version 3

**Files:** Modify `src/ipc/messages.{h,cpp}`, `src/service/server.{h,cpp}`; Test `tests/tst_server.cpp`

**Interfaces, produces:** `kProtocolVersion = 3`. `Numbers` gets `qint64 e = 0`, sent with `set`, `cell` and `restore` if not 0. New requests, all with `n` and `g`:
```json
{"t":"role","pair":1,"role":"main"}            {"t":"talkInput","ch":26}   (0 for none)
{"t":"group","kind":"fader","group":1,"row":"input","ch":3,"on":true}
{"t":"snapshot","slot":1,"do":"store"}         do: store, recall, clear, or rename with "name"
{"t":"undo"}                                   {"t":"redo"}
```
Roles: `none`, `main`, `speakerB`, `phones1`..`phones4`. The state message gets `roles`, `groups`, `snapshots`, `history`; each is also an event of its own, sent to everyone when it changes, with the same body:
```json
{"t":"roles","main":1,"speakerB":0,"phones":[13,0,0,0],"talkInput":26}
{"t":"groups","fader":[[["input",3]],[],[],[]],"mute":[...],"solo":[...]}
{"t":"snapshots","slots":[{"name":"Tracking","filled":true}, ...],"active":1,"modified":false}
{"t":"history","undo":true,"redo":false}
```
C++ types: `SetRole`, `SetTalkInput`, `SetGroupMember`, `SnapshotAction`, `Undo`, `Redo`; events `RolesEvent`, `GroupsEvent`, `SnapshotsEvent`, `HistoryEvent`.

Talkback is held by clients: it is on while at least one client that set it on is connected and has not set it off. A client that disconnects, however it does, lets go.

- [ ] **Step 1: Write failing tests:** round trip of every message; each malformed field gives an error and leaves the state alone; a wrong `g` is acknowledged and ignored; two clients see each other's roles, groups, snapshots and history; two holders of talkback, one is killed, the other lets go; a version 2 client is refused with the version; the state of a card without strips.
- [ ] **Step 2:** Run. Expected: does not compile.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `ipc: protocol version 3`.

### Task 7: Client

**Files:** Modify `src/client/mixer_client.{h,cpp}`, `src/client/strip_model.{h,cpp}`; Create `src/client/snapshot_model.{h,cpp}`; Test `tests/tst_client.cpp`

**Interfaces, produces** for QML on `Mixer`:
- Properties: `dim`, `mono`, `speakerB`, `talkback` (bool), `dimLevel`, `talkbackLevel`; `mainPair`, `speakerBPair`, `talkInput` (-1 for none), `phonesPairs` (list of 4); `canUndo`, `canRedo`; `groupSwitches` (list of 12 bools: fader, mute, solo); `snapshots` (`SnapshotModel *` with roles `name`, `filled`, `active`, `modified`, always 8 rows). Setting switches goes through `set(path, v)` as before.
- Invokables: `setRole(int pair, const QString &role)`, `setTalkInput(int ch)`, `setGroupMember(const QString &kind, int group, int row, int ch, bool)`, `storeSnapshot(int)`, `recallSnapshot(int)`, `renameSnapshot(int, const QString &)`, `clearSnapshot(int)`, `undo()`, `redo()`.
- `StripModel` roles: `role` ("", "main", "speakerB", "phones1".., for outputs; "talk" for the talk input), `faderGroups`, `muteGroups`, `soloGroups` (bit masks).

Each `beginEdit`..`endEdit` is one edit number, counted from 1; an edit outside of that has number 0, and pair or matrix edits that send several requests at once share one number. Monitor switches show at once, as faders do. Group followers, snapshots, undo and roles are not predicted: the service's answer shows them.

- [ ] **Step 1: Write failing tests** against a real server with a simulated card: every property and invokable; the drag of a grouped fader moves the others and never moves back the one being held; undo during someone else's drag; undo right after an edit gives the value before the edit although the edit is still unacknowledged; a lost connection clears `talkback`, and does not send it again.
- [ ] **Step 2:** Run. Expected: does not compile.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `client: control room, snapshots, groups and undo`.

### Task 8: Control panel with roles and monitor section

**Files:** Create `src/app/qml/{ControlPanel,MonitorSection,RoleBadge}.qml`; Modify `Main.qml`, `Strip.qml`, `StripMenu.qml`, `window_memory.{h,cpp}`, `CMakeLists.txt`; Test `tests/qml/tst_control_panel.qml`, `tests/tst_app.cpp`

- Panel at the right of both views, 220 px wide; `C` or its header folds it; the window remembers that. Below 1100 px window width it starts folded.
- Monitor section: Dim, Mono, Speaker B (shown if it has a pair), Talk (shown if there is a talk input), and the dim and talk levels as editable dB fields. Without a Main pair, one line instead: "Right-click an output and choose Main to use dim, mono and talkback."
- Talk is on while held: pointer, touch, Space on the focused button, or the `T` key. It ends on release, on cancel, when the window loses focus, and when the button is hidden or disabled. Key repeat does nothing.
- Shortcuts: `D` dim, `O` mono, `B` Speaker B. Not while text is edited.
- Strip menu: outputs get "Use as" with None, Main, Speaker B, Phones 1-4, and a check mark at the present one; inputs get "Use as talkback mic" with a check mark. Under "Speaker B" a second line: "Plays the Main mix when switched on, otherwise silent".
- Strips with a role show a small badge: Main, B, Ph 1..4, Talk. While dim, mono or B is on, that shows at Main's strip, too, so that a quiet Main is explained with the panel folded.

- [ ] **Step 1: Write failing QML tests** for each line above.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement in the look of the existing controls; look at pictures from `build/screenshot` (offscreen, simulated card) at 1920x1080 and 1280x720 and correct what is off.
- [ ] **Step 4:** Whole suite. Expected: PASS. Frame time with all meters moving stays under 8 ms at 1920x1080.
- [ ] **Step 5:** Commit `app: control panel with roles, dim, mono and talkback`.

### Task 9: Snapshots, undo and groups in the window

**Files:** Create `src/app/qml/{SnapshotList,SnapshotRow,GroupGrid}.qml`; Modify `ControlPanel.qml`, `StripMenu.qml`, `Main.qml`, `CMakeLists.txt`; Test `tests/qml/tst_snapshots.qml`, `tests/qml/tst_groups.qml`

- Undo and Redo buttons in the header; `Ctrl+Z`, `Ctrl+Shift+Z`. While text is edited these belong to the text. Undo during a drag first ends the drag.
- Snapshots: 8 rows with number and name. Click recalls a filled one; `Ctrl+1`..`8` as well. The active one is marked, with "edited" if modified. Right-click: Store, Recall, Rename, Clear. Click on an empty one stores there. Store on a filled one, and Clear, ask in the row itself: "Replace Tracking?" with Replace and Cancel.
- Groups: a grid, three rows (Faders, Mutes, Solos) by four, each button switching its group on or off; those without members are dim. Hovering or focusing one highlights its strips.
- Strip menu: "Fader group", and for inputs and playbacks "Mute group" and "Solo group", each with 1-4 and check marks. A linked pair is one member.

- [ ] **Step 1: Write failing QML tests** for each line above.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement; look at pictures as in Task 8, with long names too.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `app: snapshots, undo and groups`.

### Task 12: Meters as the user likes them (after Task 9)

**Files:** Create `src/app/look.{h,cpp}`, `src/app/qml/SettingsPage.qml`; Modify `src/app/meter_ballistics.h`, `src/app/meter_item.{h,cpp}`, `src/client/meter_store.{h,cpp}`, `src/app/main.cpp`, `src/app/qml/{Main,Strip}.qml`, `CMakeLists.txt`; Test `tests/tst_app.cpp`, `tests/tst_client.cpp`, `tests/qml/tst_settings.qml`

**Interfaces, produces:** the QML object `Look`, one per window, saved in `window.ini` with the other window settings; unknown or damaged values become the default:

| Property | Values | Default |
|---|---|---|
| `meterShows` | `both` (RMS bar, peak line), `peak` (peak bar), `rms` (RMS bar only) | `both` |
| `meterRange` | 40, 60, 90 dB | 60 |
| `meterFall` | `slow` 8.3, `medium` 15, `fast` 23.7 dB/s, as the original | `fast` |
| `meterHold` | 0, 1.5, 5 s, -1 until clicked | 1.5 |
| `meterRmsPlus3` | bool; adds 3.01 dB to RMS, at most 0 dB | false |
| `meterSegments` | bool | false |
| `overSamples` | 1..15 full-scale samples in a row, as the card counts them | 1 |
| `overHold` | `click` (until clicked), or 3 s | `click` |

- Segments: the bar in steps with dark gaps of 1 device pixel or more, a whole number of device pixels each, so that all are equally high; the peak line lights one segment. The colours at a level are the same as without segments. The matrix has no meters.
- A click on a meter or its over light clears the held peaks and overs of all; a tooltip says so.
- Settings page: opened by a button in the header and `Ctrl+,`, closed by Escape; over the panel's side, so that the meters stay visible and change at once. It has a "Meters" part now and is made to take "Theme" in Task 13. A "Back to defaults" button for the part.
- An idle meter still paints nothing, and changing a setting repaints each meter once.

- [ ] **Step 1: Write failing tests** for every row of the table and every line, among them: fall times per second at 30 and 144 frames per second; +3 dB makes a full-scale sine's RMS read 0 dB; over at 2 of 3 samples stays dark; segment edges on whole device pixels at scale 1, 1.25 and 2; settings survive a restart; damaged `window.ini`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement; look at pictures with segments, at three heights.
- [ ] **Step 4:** Whole suite. Expected: PASS. Frame time with all meters moving and segments on stays under 8 ms at 1920x1080.
- [ ] **Step 5:** Commit `app: meter settings and segmented meters`.

### Task 13: Themes (after Task 12)

**Files:** Modify `src/app/qml/Theme.qml`, `src/app/look.{h,cpp}`, `src/app/meter_item.{h,cpp}`, `src/app/matrix_item.{h,cpp}`, `SettingsPage.qml`, `Fader.qml` and every QML file with a literal colour; Create `src/app/qml/themes/*.qml`; Test `tests/tst_app.cpp`, `tests/qml/tst_themes.qml`

**Interfaces, produces:** `Look.theme`: `dark` (default, exactly today's look), `light`, `contrast`, `classic`, `solarizedDark`, `solarizedLight`. Each theme is one file with the same set of named values; `Theme` hands out those of the chosen one.

- All colours of the window, of the meters and of the matrix come from the theme; no literal colour is left outside of `themes/`. A test checks the sources for that, and that each theme has every value.
- Solarized uses the published palette: base03 `#002b36`, base02 `#073642`, base01 `#586e75`, base00 `#657b83`, base0 `#839496`, base1 `#93a1a1`, base2 `#eee8d5`, base3 `#fdf6e3`, yellow `#b58900`, orange `#cb4b16`, red `#dc322f`, magenta `#d33682`, violet `#6c71c4`, blue `#268bd2`, cyan `#2aa198`, green `#859900`.
- Classic keeps the new layout. Its colours, fader caps, buttons and meter colours follow the original hdspmixer; look at the pixmaps in a checkout of alsa-tools, `hdspmixer/pixmaps/*.xpm`, read only. Draw everything anew; copy no image. Choosing Classic also switches `meterSegments` on, and choosing another theme afterwards switches it off again, unless the user has set it since.
- Text has a contrast of at least 4.5:1 against what it is on, in contrast 7:1; mute, solo, over and selected states can be told apart in every theme, and not by colour alone where the mixer shows them now with a letter or shape.
- The settings page shows the six as small previews; a click changes the window at once, keyboard too. Switching never moves, resets or rebuilds a strip, and does not touch the mix.

- [ ] **Step 1: Write failing tests** for each line; contrast is computed from the theme values.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement; look at pictures of all six themes, mixer, matrix, panel and settings, and correct what is off. `dark` must be pixel for pixel as before. Extend `screenshot` with a theme option.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `app: themes`.

### Task 14: Every card of the original (independent of the others)

The user's requirement: compatible with all cards that the original hdspmixer supports.

**Files:** Create `tests/tst_compat.cpp`; Modify `tests/tst_layout.cpp`, `src/core/layout.cpp` and `src/card/alsa_card.cpp` only where something is wrong, `CMakeLists.txt`

- For each type (Multiface, Digiface, RPM, 9652, 9632 with each expansion board state, MADI and MADIface, AES32 and HDSPe AES, RayDAT, AIO) and each speed the card has: compare with the original's source what the service would do. Which name is recognised; the number of inputs, playbacks and outputs; the hardware number of each source and destination, the playback offset; the meter of each; which speed goes with which clock source and sample rate, autosync included; which mixer element, interface and ioctl is used.
- The expected numbers stand in the test as literal data taken from the original's tables, not computed by our code.
- One test per type and speed runs the engine on the simulated card: one send per source and destination goes to exactly the crosspoint that the original writes.
- Where the kernel's driver (`sound/pci/rme9652/hdsp.c`, `hdspm.c`) contradicts the original, say so; follow the driver only if the original cannot work there.
- The report lists for every card what is proven by comparison, what differs on purpose and why, and what only a real card can show.

- [ ] **Step 1:** Write the tests. **Step 2:** Run; each failure is a finding: fix our side, or explain. **Step 3:** Whole suite. Expected: PASS. **Step 4:** Commit `tests: every card and speed against the original hdspmixer`.

### Task 15: Packages and releases (independent of the others)

The user's request: packages for the package systems of Fedora, Ubuntu, Debian and Arch, built by a GitHub pipeline that releases them on GitHub. The repository is private for now, so releases are too.

**Files:** Create `debian/`, `packaging/fedora/hdspmixer-ng.spec`, `packaging/arch/PKGBUILD`, `packaging/build.sh`, `.github/workflows/packages.yml`, `packaging/README.md`; Modify `CMakeLists.txt` only if installing needs it

- Targets: the current stable Fedora, the Ubuntu LTS and Debian stable that have Qt 6.6 or newer, and Arch. A release whose Qt is too old (Ubuntu 24.04 has 6.4) is named in `packaging/README.md` as unsupported.
- One `.deb` for Debian and Ubuntu (the user's decision): built on Debian stable, checked on both.
- Native packages, made with each system's own tools (`dpkg-buildpackage`, `rpmbuild`, `makepkg`), with dependencies found by those tools where they can, and the QML modules, which they cannot find, listed by hand.
- A package installs both programs, the menu entry, icon, licences and the systemd user unit. It does not enable or start anything, needs no systemd to run, and does not conflict with `alsa-tools-gui`.
- `packaging/build.sh TARGET` builds one target in a container, on any machine with Docker, and puts the package in `dist/`. The workflow calls the same script, so that both do the same.
- The version has one source, `CMakeLists.txt`. A tag `vX.Y.Z` that does not match fails the workflow.
- Workflow: on a pull request and by hand it builds, runs the tests and keeps the packages as artifacts; on a tag `v*` it also creates a GitHub release with the packages and `SHA256SUMS`. Least permissions (`contents: read`; `write` only in the release job), actions pinned by commit, no secrets apart from the `GITHUB_TOKEN`.
- Proof for each target: install the built package in a fresh container of that system that has no build tools, check that no library or QML module is missing by starting the service with the simulated card and taking the window's picture offscreen, then remove the package and check that nothing is left.

- [ ] **Step 1:** `build.sh` with the install check, one target at a time. **Step 2:** The workflow. **Step 3:** Commit `packaging: deb, rpm and Arch packages, released by GitHub Actions`.

### Task 16: Offer to start at login (after Tasks 9 and 13 are merged)

The user's request: where systemd is available, ask whether to install the service. The packages install the unit file; they cannot ask (dnf and pacman have no questions, and a package manager runs as root, while this is a service of each user), so the window asks.

**Files:** Create `src/app/login_start.{h,cpp}`, `src/app/qml/LoginQuestion.qml`; Modify `SettingsPage.qml`, `Main.qml`, `main.cpp`, `CMakeLists.txt`; Test `tests/tst_app.cpp`, `tests/qml/tst_settings.qml`

- Available: a systemd user manager answers and knows `hdspmixerd.service`. Otherwise neither question nor setting is shown, and all works as before.
- Asked once per user, in the window and not in its way, when it is connected to a real card: "Start the mixer when you log in?" with "Your mix is then back before you open this window." and the buttons "Start at login" and "Not now". Not asked with the simulated card, nor if the unit is enabled already. The answer is saved in `window.ini`.
- Settings page: a switch "Start at login" that shows the real state, read again each time that the page opens.
- Yes runs `systemctl --user enable hdspmixerd.service`, no or off runs `disable`; without `--now`, never as root, never blocking the window, and never stopping or restarting the running service. A failure is shown in words, and the switch goes back.
- Tests use a stand-in for `systemctl`; none may reach the real one.

- [ ] **Step 1:** Failing tests for each line. **Step 2:** Implement. **Step 3:** Whole suite, pictures. **Step 4:** Commit `app: offer to start at login`.

### Task 10: Documentation (last)

**Files:** Modify `README.md`

- [ ] **Step 1:** Describe in the README's plain style what is new, the shortcuts, what Speaker B does to its outputs, that snapshots belong to a sample rate range, and that after an update the service has to be stopped once. Update "State of the project" and "Still to come". Claim nothing as tested on a card that was not.
- [ ] **Step 2:** Commit `docs: control room, snapshots, groups and undo`.

### Task 11: Remove "Read from card" (after Task 7, before Task 8)

The user's decision: the old hdspmixer and this one are never meant to run together, so "Read from card" goes, and nothing takes its place.

**Files:** Modify `src/service/engine.{h,cpp}`, `src/service/server.{h,cpp}`, `src/ipc/messages.{h,cpp}`, `src/client/mixer_client.{h,cpp}`, `src/app/qml/{StatusBar,Main}.qml`, `README.md`; Test: the matching ones

- `Engine::readFromCard`, the request `readCard`, `Mixer.readFromCard()`, the button and its question go, with everything that served only them and their tests.
- The warnings stay, without a button. While the old mixer runs: "The old hdspmixer is running. Close it: the two overwrite each other's levels." After it has changed levels and ended: "The old hdspmixer has changed levels on the card. Restart the mixer service to put your mix back."
- A restart then does put the saved mix back, also if the service had started beside the old mixer. Nothing is restored by itself while the service runs, and an edit made meanwhile writes only what it changes, as now.
- Adoption at a first start and at a first visit to a sample rate stays as it is.
- The README says the same, briefly, and how to restart the service.

- [ ] **Step 1: Write or change tests** for the lines above, on the simulated card, checking every write; the saved mix stays intact in each case.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Whole suite. Expected: PASS.
- [ ] **Step 5:** Commit `remove "Read from card"`.

After the final review the controller tries the new version on the real card, with the user's agreement: gains before and after the switch must be identical, with no writes.
