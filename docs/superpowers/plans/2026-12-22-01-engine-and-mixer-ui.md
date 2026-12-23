# hdspmixer-ng Plan 1: Engine, Service and Mixer UI

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A background service that owns the card's mixer, and a fast, good-looking Qt app with mixer view, matrix view and channel names, usable on a simulated card and on the real HDSP 9652.

**Architecture:** A pure C++ `core` library holds all mixer rules. `hdspmixerd` runs one event-loop thread that owns the state, turns it into gains, and writes only changed crosspoints through a `CardBackend` (ALSA or simulated). `hdspmixer-ng` is a Qt Quick client on a Unix socket that applies edits locally first, then sends them.

**Tech Stack:** C++20, CMake + Ninja, Qt 6.10 (Core, Network, Gui, Quick, QuickControls2, Test), ALSA (libasound).

**Spec:** `docs/superpowers/specs/2026-12-22-hdspmixer-ng-design.md`

**Plan series** (each written when the previous one lands):
1. This plan.
2. Main/Speaker B/Phones roles, dim, mono, talkback; snapshots, groups, undo, layouts, free routing mode; default presets, file save/load, old preset import; multi-card switching, loopback, meter preferences, clock status.
3. MIDI learn, soft takeover, feedback, mapping editor.
4. OSC, generated parameter reference, packaging.

## Global Constraints

- C++20; Qt >= 6.6 (needed for `font.features`); licence GPL-2.0-or-later, SPDX line in every source file.
- `core` links neither Qt nor ALSA.
- One thread owns mixer state. No mutexes or worker threads touch it.
- Automated tests never open a real card. Only `--card alsa` does, and it is never the default in tests.
- MIDI/OSC/socket in to backend write: under 5 ms, 99th percentile.
- The UI never waits for the service before a control moves.
- Never cause a level jump the user did not ask for.
- Hardware gain: 0 off, 32768 = 0 dB, 65535 max. Playback source offset: 26 (9652, Digiface, Multiface, RPM), 16 (9632), 64 (HDSPe).
- Reference source, read-only, never modify: `hdspmixer/src` in a checkout of alsa-tools ("ORIG" below).
- Channel numbers are 1-based in paths and UI, 0-based in C++.
- Prerequisite, needs the user's sudo: `sudo apt install cmake ninja-build qt6-base-dev qt6-declarative-dev qml6-module-qttest`
- Build and test: `cmake -B build -G Ninja && cmake --build build && QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure`

## Verified facts about the test card (read-only probe, 2026-12-22)

- `Mixer` read-back works: put source and destination in values 0 and 1, read the gain from value 2. All 52x26 gains read in 1.4 ms.
- `GET_PEAK_RMS` takes about 0.4 ms and works while another program has the card open.
- The stock `hdspmixer` is often running at the same time and does not lock the card, so writes from both would interleave.

## Review Focus

1. **Stock `hdspmixer` running when the service starts:** say so in the UI and keep working; write nothing until the user changes something. (Tasks 6, 11)
2. **Sample rate moves between 48 and 96 kHz while running:** 14-channel layout appears, each rate keeps its own mix, going back restores the first one. (Task 6)
3. **Card index changes after reboot or a USB device is added:** state still finds the card. (Task 6)
4. **State file truncated or corrupt:** keep it as `.bad`, adopt the card's gains, never load zeros into the card. (Task 6)
5. **Service dies in mid-drag:** UI shows disconnected, reconnects, takes the service's values, and does not replay stale moves. (Task 8)

## File Structure

```
CMakeLists.txt
src/core/    gain.{h,cpp} layout.{h,cpp} param.{h,cpp} mixer.{h,cpp}
src/card/    backend.h sim_card.{h,cpp} alsa_card.{h,cpp} gain_writer.{h,cpp}
src/ipc/     frame.{h,cpp} messages.{h,cpp}
src/service/ store.{h,cpp} engine.{h,cpp} server.{h,cpp} main.cpp
src/client/  mixer_client.{h,cpp} strip_model.{h,cpp} meter_store.{h,cpp}
src/app/     main.cpp meter_item.{h,cpp} matrix_item.{h,cpp}
             qml/{Main,MixerView,MatrixView,Strip,Fader,PanControl,ToggleButton,NameField,StatusBar}.qml qml/Theme.qml
data/        hdspmixerd.service
tests/       tst_*.cpp, qml/tst_*.qml, bench_latency.cpp
tools/       probe.cpp
```

---

### Task 1: Build skeleton and gain law

**Files:** Create `CMakeLists.txt`, `COPYING`, `.gitignore`, `README.md`, `src/core/gain.{h,cpp}`; Test `tests/tst_gain.cpp`

**Interfaces, produces** (namespace `hdsp`, all levels linear, 1.0 = 0 dB):
```cpp
inline constexpr double kMaxLevel = 2.0;
double posToLevel(double pos);      // fader position 0..1, send faders
double levelToPos(double level);    // inverse
double posToOutput(double pos);     // output faders: top = 1.0
double outputToPos(double level);
double levelToDb(double level);     // -infinity for 0
double dbToLevel(double db);
int crosspoint(double level, double output, double side); // hardware value 0..65535
```

- [ ] **Step 1: Write failing tests.** Curve from ORIG `HDSPMixerFader::posToInt`: `y = (e^(3x)-1)/(e^3-1)`, times 2 for sends, times 1 for outputs.
```cpp
QCOMPARE(posToLevel(0), 0.0);  QCOMPARE(posToLevel(1), 2.0);
QVERIFY(qAbs(posToLevel(860.0/1096) - 1.0) < 0.002);         // original's 0 dB detent
for (int p = 0; p <= 1096; ++p)                               // golden parity, +-2 counts
    QVERIFY(qAbs(crosspoint(posToLevel(p/1096.0), 1.0, 1.0) - origPosToInt(p)) <= 2);
QVERIFY(qAbs(levelToPos(posToLevel(0.37)) - 0.37) < 1e-9);
QVERIFY(qIsInf(levelToDb(0)));  QCOMPARE(levelToDb(1), 0.0);
QCOMPARE(crosspoint(1, 1, 1), 32768);  QCOMPARE(crosspoint(2, 1, 1), 65535);
QCOMPARE(crosspoint(2, 1, .5), 32768); QCOMPARE(crosspoint(1, .5, .5), 8192);
QCOMPARE(crosspoint(-1, 1, 1), 0);     QCOMPARE(crosspoint(NAN, 1, 1), 0);
```
`origPosToInt` is copied into the test file from ORIG, special cases included; skip p = 860, which it snaps to exactly 32768.
- [ ] **Step 2:** Build and run. Expected: fails to compile, `gain.h` missing.
- [ ] **Step 3: Implement.** `crosspoint = min(65535, lround(level*output*side*32768))`; negative or non-finite gives 0.
- [ ] **Step 4:** `ctest -R tst_gain`. Expected: PASS.
- [ ] **Step 5:** Commit `core: gain law with parity tests`.

### Task 2: Card layouts

**Files:** Create `src/core/layout.{h,cpp}`; Test `tests/tst_layout.cpp`

**Interfaces, produces:**
```cpp
enum class CardType { Multiface, Digiface, Rpm, H9652, H9632, Madi, Aes, RayDat, Aio };
enum class Speed { Single, Double, Quad };
struct Channel { int hw; int meter; std::string id; std::string name; }; // id: stable across speeds, e.g. "adat1.3"
struct OutputPair { int hwLeft; int hwRight; };
struct Layout { std::vector<Channel> inputs, playbacks, outputs; std::vector<OutputPair> pairs; int playbackOffset; };
struct Expansion { bool in = false, out = false; };        // 9632 analog boards
std::optional<Layout> layoutFor(CardType, Speed, Expansion = {}); // nullopt if card lacks that speed
std::optional<CardType> cardTypeFromLongName(std::string_view);
```

- [ ] **Step 1: Write failing tests.**
  - Channel counts for every type and speed, as a data table taken from ORIG `HDSPMixerCard::adjustSettings`. For 9652: 26/26/26 single, 14/14/14 double, `nullopt` quad.
  - 9652 double: input hw = `1,3,5,...,23,24,25`; pair hwLeft = `0,2,8,10,16,18,24`; meters = `0,1,2,3,8,9,10,11,16,17,18,19,24,25`.
  - 9652 single names: `ADAT1 1` ... `ADAT3 8`, `SPDIF L`, `SPDIF R`; id `adat1.3` exists in both speeds.
  - For every layout: `pairs.size()*2 == outputs.size()`, no hw or meter index is negative, ids are unique within a row.
  - Every name prefix in ORIG `hdspmixer.cxx` `main` maps to its type; `"RME Hammerfall DSP"` alone gives `nullopt` (firmware not loaded).
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement** by porting the tables in ORIG `channelmap.cxx` and labels in `HDSPMixerSelector.cxx`. Comment any place ORIG looks wrong; do not silently change it.
- [ ] **Step 4:** `ctest -R tst_layout`. Expected: PASS.
- [ ] **Step 5:** Commit `core: card layouts`.

### Task 3: Mixer model

**Files:** Create `src/core/param.{h,cpp}`, `src/core/mixer.{h,cpp}`; Test `tests/tst_mixer.cpp`

**Interfaces, consumes** Tasks 1 and 2. **Produces:**
```cpp
enum class Row { Input, Playback, Output };
enum class Kind { SendLevel, SendPan, Mute, Solo, Link, OutputLevel, MuteMaster, SoloMaster };
struct ParamId { Kind kind; Row row{}; int ch = 0; int pair = 0; auto operator<=>(const ParamId&) const = default; };
std::string toPath(const ParamId&);
std::optional<ParamId> fromPath(std::string_view);
struct Change { ParamId id; double value; };
struct GainWrite { int src, dst, value; auto operator<=>(const GainWrite&) const = default; };

class Mixer {
public:
    explicit Mixer(Layout);
    const Layout& layout() const;
    std::optional<double> get(const ParamId&) const;            // nullopt: no such control
    std::vector<Change> set(const ParamId&, double value);      // everything that changed, clamped; empty if none
    std::vector<Change> setCell(Row, int ch, int outCh, double gain); // matrix edit
    double cell(Row, int ch, int outCh) const;                  // level * pan side, before mute and output level
    bool audible(Row, int ch) const;
    std::vector<GainWrite> gains() const;                       // every crosspoint, hardware numbering
    void adopt(const std::function<int(int src, int dst)>& read);
    std::vector<Change> all() const;
};
```
Paths: `/input/3/send/2/level`, `/playback/3/send/2/pan`, `/input/3/mute|solo|link`, `/output/5/level`, `/master/mute|solo`. Send number is the output pair. Booleans are 0 or 1. Pan 0 = left, 1 = right.

Defaults: sends 0, pan 0 for odd strips and 1 for even strips, outputs 1.0, `MuteMaster` and `SoloMaster` 1.

- [ ] **Step 1: Write failing tests** (9652 single speed unless stated).
```cpp
// routing: playback 1 to pair 1 at unity
m.set({SendLevel, Playback, 0, 0}, 1.0);
QCOMPARE(gain(m, 26, 0), 32768); QCOMPARE(gain(m, 26, 1), 0);
m.set({SendPan, Playback, 0, 0}, 0.5);
QCOMPARE(gain(m, 26, 0), 16384); QCOMPARE(gain(m, 26, 1), 16384);
m.set({OutputLevel, Output, 1}, 0.5);
QCOMPARE(gain(m, 26, 1), 8192);
```
  - Paths round-trip for every parameter in `all()`; `fromPath` rejects `/input/0/mute`, `/input/x/mute`, `/input/1/send/2`, `""`.
  - `set` on input 99 returns empty; level 5.0 clamps to 2.0; NaN is ignored; setting the current value returns empty.
  - Silence rule, all 32 combinations, compared with ORIG `setMixer`: silent when `(muteMaster && mute && !(solo && soloMaster)) || (soloMaster && anySolo && !solo)`.
  - Link on strips 3 and 4: level, mute and solo follow; pan mirrors (`1 - pan`); both changes are returned. Turning link on copies the odd strip's levels to the even strip. Link set on an even strip acts on its pair.
  - `setCell`: with L = 1.0, setting R = 1.0 gives level 2.0, pan 0.5 and both gains 32768. Setting a cell to 0 leaves the other side unchanged. A cell is limited to `2.0 - other side`.
  - `setCell(…, 0)` on the only active side keeps the previous pan.
  - `adopt` then `gains()` reproduces the source within 1 count, for this pattern: `(7,0)=326 (7,1)=326 (26,0)=352 (26,6)=29323 (26,24)=32768 (27,1)=352 (27,7)=29323 (27,25)=32768`.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.** Adopt per source and pair: `level = (l+r)/32768`, `pan = r/(l+r)`, default pan if both are 0, outputs 1.0, no mutes, solos or links.
- [ ] **Step 4:** `ctest -R tst_mixer`. Expected: PASS.
- [ ] **Step 5:** Commit `core: mixer model`.

### Task 4: Card interface, simulator, change-only writer

**Files:** Create `src/card/backend.h`, `sim_card.{h,cpp}`, `gain_writer.{h,cpp}`; Test `tests/tst_card.cpp`

**Interfaces, produces:**
```cpp
struct Meters { std::vector<float> peak, rms; std::vector<uint8_t> over; }; // linear 0..1; inputs, playbacks, outputs in layout order
class CardBackend : public QObject { Q_OBJECT
public:
    virtual QString identity() const = 0;   // stable key, never the card index
    virtual QString displayName() const = 0;
    virtual CardType type() const = 0;
    virtual Speed speed() const = 0;
    virtual Expansion expansion() const = 0;
    virtual std::optional<int> readGain(int src, int dst) = 0;
    virtual bool writeGain(int src, int dst, int value) = 0;
    virtual bool readMeters(const Layout&, Meters&) = 0;
signals: void speedChanged(); void lost(); void found();
};
class SimCard : public CardBackend {        // plus test hooks
public: int writeCount() const; void resetWriteCount(); void setSpeed(Speed); void setPresent(bool); void failWrites(bool);
};
class GainWriter { public:
    explicit GainWriter(CardBackend&);
    void seed(const std::vector<GainWrite>& atCard);         // what the card already holds
    int flush(const std::vector<GainWrite>& wanted);         // number written
};
```

- [ ] **Step 1: Write failing tests.** Seed then flush the same list: 0 writes. Change one gain: 1 write. A failed write is retried by the next flush. Flush with nothing seeded writes everything. Simulated meters: 78 values at single speed, playback 1 has signal, an output's level follows the gains routed to it, all within 0..1.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.** The simulator generates slowly moving, music-like levels on 10 inputs and 8 playbacks so the UI looks alive, and mixes them into output meters with its own gain table.
- [ ] **Step 4:** `ctest -R tst_card`. Expected: PASS.
- [ ] **Step 5:** Commit `card: backend interface, simulator, writer`.

### Task 5: ALSA backend

**Files:** Create `src/card/alsa_card.{h,cpp}`, `tools/probe.cpp`; Test `tests/tst_alsa_convert.cpp`

**Interfaces, consumes** `CardBackend`. **Produces:**
```cpp
class AlsaCard : public CardBackend { public:
    static std::unique_ptr<AlsaCard> openFirst(QString* error);
};
float peakToLinear(uint32_t raw);   // ((raw >> 8) & 0x7fffff) / 8388607
int   overCount(uint32_t raw);      // raw & 0xf
float rmsToLinear(uint64_t raw);    // sqrt(raw / (1125899638407184.0 * 8191.0))
```

- [ ] **Step 1: Write failing tests** for the three conversions: `peakToLinear(0x7fffff00) == 1`, `overCount(0x7fffff03) == 3`, zero gives 0, `rmsToLinear` never exceeds 1.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.**
  - Keep one control handle and one hwdep handle open. Watch the control descriptor with `QSocketNotifier`; never use `snd_async` signal handlers.
  - Look controls up by name, not number. Speed from `System Sample Rate`: over 96000 quad, over 48000 double. Re-read it on any control event, and every 500 ms because that value can change without an event.
  - `identity()` = long name up to `" at 0x"`, plus the PCI path from `/sys/class/sound/cardN/device`.
  - `ENODEV` emits `lost()`; retry every 2 s, then `found()`. `EACCES` returns an error naming the `audio` group.
  - HDSPe cards use `SNDRV_HDSPM_IOCTL_GET_PEAK_RMS`.
- [ ] **Step 4:** `tools/probe.cpp` prints identity, speed, non-zero gains and meters, using a read-only control handle. Run `build/probe`. Expected with an HDSP 9652: `RME Hammerfall HDSP 9652`, Single, and a gain list with no errors. It must contain no write call.
- [ ] **Step 5:** `ctest -R tst_alsa_convert`. Expected: PASS. Commit `card: ALSA backend and read-only probe`.

### Task 6: Saved state and engine

**Files:** Create `src/service/store.{h,cpp}`, `src/service/engine.{h,cpp}`; Test `tests/tst_engine.cpp`

**Interfaces, consumes** Tasks 3 and 4. **Produces:**
```cpp
class Store { public:
    explicit Store(QString dir);                         // default $XDG_CONFIG_HOME/hdspmixer-ng
    std::optional<QJsonObject> load(const QString& cardIdentity, QString* warning);
    bool save(const QString& cardIdentity, const QJsonObject&); // QSaveFile
};
class Engine : public QObject { Q_OBJECT public:
    Engine(CardBackend&, Store&, std::function<bool()> otherMixerRunning);
    void start();
    const Mixer& mixer() const;
    void set(const ParamId&, double, int origin);
    void setCell(Row, int ch, int outCh, double, int origin);
    void setName(Row, int ch, const QString&, int origin);  // empty restores the original
    QString name(Row, int ch) const;
    void readFromCard();                                    // discard state, adopt the card's gains
    bool cardPresent() const;
    QStringList warnings() const;
signals:
    void changed(const std::vector<Change>&, int origin);
    void nameChanged(Row, int ch, QString, int origin);
    void reset();                                           // layout or whole state replaced
    void statusChanged();
};
```
File: `{"version":1,"names":{"<row>/<channel id>":"Vox"},"speeds":{"single":{"<path>":value}}}`. Paths at their default value are omitted.

- [ ] **Step 1: Write failing tests.**
  - First start, no file: adopts gains and makes 0 writes.
  - Saved state equal to the card: 0 writes. Saved state differing in one gain: 1 write.
  - 100 `set` calls on one fader in one event-loop pass: 1 write, holding the last value.
  - Solo on one strip writes only gains that change.
  - Saves 500 ms after the last change, and at shutdown.
  - Review Focus 1: `otherMixerRunning` true gives a warning containing `hdspmixer` and 0 writes at start **even when saved state differs**; the engine adopts the card instead.
  - Review Focus 2: single to double emits `reset()`, layout has 14 inputs, double's first use adopts; back to single restores every earlier value.
  - Review Focus 3: same identity with a different display name loads the same state.
  - Review Focus 4: for a truncated file, `[]`, and `version: 99`: file renamed to `.bad`, warning set, gains adopted, 0 writes.
  - Card lost then found: state kept, then the full state is re-sent (a re-initialised card has lost its gains).
  - Names: 64-character limit, newlines stripped, Unicode kept, name `adat1.3` survives a speed change.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.** Gains flush from a zero-length single-shot timer so one pass coalesces. The default `otherMixerRunning` looks for a process whose `/proc/*/comm` is `hdspmixer`.
- [ ] **Step 4:** `ctest -R tst_engine`. Expected: PASS.
- [ ] **Step 5:** Commit `service: engine and saved state`.

### Task 7: Socket protocol and service

**Files:** Create `src/ipc/frame.{h,cpp}`, `src/ipc/messages.{h,cpp}`, `src/service/server.{h,cpp}`, `src/service/main.cpp`, `data/hdspmixerd.service`; Test `tests/tst_server.cpp`, `tests/bench_latency.cpp`

**Interfaces, consumes** `Engine`. **Produces:** socket `$XDG_RUNTIME_DIR/hdspmixer-ng.sock`, user-only access. Frame = `u8 type`, `u32 little-endian length`, payload; maximum 1 MiB. Type 1 is JSON, type 2 is meters: `float32 peak[n]`, `float32 rms[n]`, `u8 over[n]`.

| Direction | JSON |
|---|---|
| to service | `{"t":"hello","v":2}` · `{"t":"set","p":path,"v":x}` · `{"t":"cell","row":"input","ch":1,"out":1,"v":x}` · `{"t":"restore","row":"input","ch":5,"pair":1,"level":x,"pan":x,"partnerPan":x}` · `{"t":"name","row":"input","ch":1,"v":"Vox"}` · `{"t":"meters","on":true}` · `{"t":"readCard"}` |
| from service | `{"t":"state","v":2,"g":1,"card":{…},"layout":{…},"names":{…},"values":{path:x},"warnings":[…]}` · `{"t":"changed","c":[[path,x],…]}` · `{"t":"name",…}` · `{"t":"status",…}` · `{"t":"error","m":text}` |

Every request that changes something (`set`, `cell`, `restore`, `name`, `readCard`) also has:

- `"n"`, optional: a number that counts up from 1. `state`, `changed` and `name` from the service carry `"ack"`, the highest `n` it has processed from that client, or 0. A value for a control that the client has set in a request with a higher number is out of date.
- `"g"`, required: that of the state it is based on. `g` goes up whenever the speed or the expansion differ from the last state sent, but not for "Read from card". A request with another `g` is acknowledged and otherwise ignored, without an error: the same path is another channel then, and the new state is already on its way. The client forgets all its edits when `g` changes.

`restore` puts back the level and pan of a send in one step, and those of a linked partner: `partnerPan` is there if the strips were linked. If that has changed since, nothing happens. The answer is a `changed` with the present values.

Echo rule: a change goes to every client, except that the sender is not told about a value it set itself **unless the stored value differs** (clamped) or a different parameter changed as a result (link).

- [ ] **Step 1: Write failing tests** with a real `QLocalSocket` and `SimCard`: hello returns state with 26 inputs; client A's set reaches B and not A; a clamped set does reach A; a linked change reaches A for the partner strip only; one byte at a time still parses; bad JSON gets an error and the connection stays open; an oversized length closes only that client; a client that stops reading has its meters dropped, not queued (`bytesToWrite` over 256 KiB); meters are polled only while a client wants them; a leftover socket file is replaced, but a second running service exits with code 3.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.** Options: `--card alsa|sim` (default `alsa`), `--socket PATH`, `--config DIR`. Meter timer 16 ms. Unit: `Type=simple`, `Restart=on-failure`, `ExecStart=@CMAKE_INSTALL_FULL_BINDIR@/hdspmixerd`, `WantedBy=default.target`. SIGTERM saves and exits 0.
- [ ] **Step 4:** `ctest -R tst_server`. Expected: PASS.
- [ ] **Step 5:** `bench_latency`: 10,000 sets at 1 kHz with meters on, timed from socket write to `SimCard::writeGain`. Expected: prints p50, p99 and max; exits non-zero if p99 >= 5 ms.
- [ ] **Step 6:** Commit `service: socket server`.

### Task 8: Client library

**Files:** Create `src/client/mixer_client.{h,cpp}`, `strip_model.{h,cpp}`, `meter_store.{h,cpp}`; Test `tests/tst_client.cpp`

**Interfaces, consumes** the protocol. **Produces** for QML:
```cpp
class MixerClient : public QObject { // properties:
    // connected, cardPresent, cardName, warnings, selectedPair (rw), pairNames, inputs, playbacks, outputs (StripModel*), meters (MeterStore*)
    Q_INVOKABLE void set(const QString& path, double v);
    Q_INVOKABLE void beginEdit(const QString& path);
    Q_INVOKABLE void endEdit(const QString& path);
    Q_INVOKABLE void setCell(int row, int ch, int outCh, double gain);
    Q_INVOKABLE double cell(int row, int ch, int outCh) const;
    Q_INVOKABLE void rename(int row, int ch, const QString&);
    Q_INVOKABLE void readFromCard();
    signals: void cellsChanged();
};
// StripModel roles: name, originalName, path, level, pos, db, pan, muted, soloed, linked, audible, meterIndex
// level, pos, db and pan follow selectedPair for inputs and playbacks
class MeterStore : public QObject { public: float peak(int) const, rms(int) const; bool over(int) const; Q_INVOKABLE void clearOvers(); signals: void updated(); };
```

- [ ] **Step 1: Write failing tests** against an in-process server.
  - `set` updates the model before the call returns, with no event loop.
  - Between `beginEdit` and `endEdit`, remote changes to that path are held back; the newest is applied at `endEdit` only if it arrived after the last local edit.
  - Changing `selectedPair` updates every level role in one `dataChanged` per model.
  - 60 sets in one event-loop pass send one frame, holding the last value.
  - Review Focus 5: kill the service in mid-edit: `connected` false, sets are ignored, reconnect within 1 s of its return, values equal the service's, and nothing is replayed.
  - `selectedPair` is limited to valid pairs when the layout shrinks to 14 channels.
- [ ] **Step 2:** Run. Expected: fails to compile.
- [ ] **Step 3: Implement.** The client keeps its own `core::Mixer`, so link, audibility and cell maths are the same code as the service. Reconnect every 500 ms.
- [ ] **Step 4:** `ctest -R tst_client`. Expected: PASS.
- [ ] **Step 5:** Commit `client: optimistic client library`.

### Task 9: Mixer view

**Files:** Create `src/app/main.cpp`, `meter_item.{h,cpp}`, `qml/{Theme,Main,MixerView,Strip,Fader,PanControl,ToggleButton,NameField}.qml`; Test `tests/qml/tst_fader.qml`, `tst_strip.qml`

**Interfaces, consumes** `MixerClient` as context singleton `Mixer`. **Produces** `MeterItem { index; source; rangeDb }`, `Fader { position; defaultPosition; signals edited(real), editStarted(), editFinished() }`, singleton `Theme`.

`Theme` values: background `#0E0F11`, surface `#16181B`, raised `#1E2125`, line `#2A2E33`, text `#E6E8EB`, dim text `#8A9099`, accent `#7AB8FF`, mute `#E5533D`, solo `#F2C14E`, meter `#4CC38A` / `#E6C34A` above -12 dB / `#E5533D` above -3 dB. Strip width 56, spacing unit 4, corner radius 4, state transitions 120 ms. System UI font with `font.features: { "tnum": 1 }`.

- [ ] **Step 1: Write failing QML tests.** Dragging the handle 50 px moves it 50 px. Pressing the track away from the handle does **not** jump; it starts a relative drag. Shift scales movement by 0.1. Double-click goes to 0 dB. Wheel steps 0.5 dB, 0.1 with Shift. Typing `-6` in the readout and Enter gives -6.0 dB; `abc` leaves it unchanged; `-inf` gives off. Name edit commits on Enter and cancels on Escape. A 64-character name elides, with the full name and original in the tooltip.
- [ ] **Step 2:** Run. Expected: FAIL, components missing.
- [ ] **Step 3: Implement.**
  - Handle position is bound to the pointer locally; no `Behavior` or animation on it.
  - `MeterItem` is a `QQuickItem` using scene-graph rectangles, no `QPainter`: RMS bar, peak line, 1.5 s peak hold, over light until clicked. Decay is computed from elapsed time, so it looks the same at any refresh rate. Range 60 dB.
  - Three rows, each a horizontal `ListView` with `reuseItems`, scrolling together. Rows collapse from their headers. Below 1000 px height, faders shrink to no less than 90 px, then the view scrolls.
  - Clicking an output selects its pair: the pair gets the accent, other outputs dim, and the header reads "Mix to <name>".
  - Silenced strips (`audible` false) dim their meter and fader.
  - Keys: 1, 2, 3 toggle rows, M mixer, X matrix, arrows move focus and level. Every control has an accessible name.
- [ ] **Step 4:** Run the QML tests. Expected: PASS.
- [ ] **Step 5:** Start `hdspmixerd --card sim` and the app, capture 1280x720, 1920x1080 and 3440x1440, and inspect each: no clipped text, no overlap, scrolling where needed. Fix what is wrong.
- [ ] **Step 6:** Commit `app: mixer view`.

### Task 10: Matrix view

**Files:** Create `src/app/matrix_item.{h,cpp}`, `qml/MatrixView.qml`; Test `tests/tst_matrix_item.cpp`, `tests/qml/tst_matrix.qml`

**Interfaces, consumes** `Mixer.cell`, `setCell`, `cellsChanged`. **Produces** `MatrixItem { cellSize; hoverRow; hoverColumn; signals cellPressed(int,int) }`

- [ ] **Step 1: Write failing tests.** Cell under a point is right at the edges and with scroll offsets. Click toggles 0 dB and off. Vertical drag changes dB and does not toggle. Wheel steps 0.5 dB. Typing a number on the focused cell sets dB. A click that would exceed the pair limit sets the most allowed and shows it. Headers stay visible when scrolled. Inputs then playbacks are rows, with a divider.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3: Implement.** One scene-graph geometry node for all cells, brightness by level; dB text only for non-zero cells. Crosshair highlights the hovered row and column headers. Silenced sources are drawn hatched, not empty.
- [ ] **Step 4:** Run both. Expected: PASS.
- [ ] **Step 5:** Time a full 52x26 update with `QSG_RENDER_TIMING=1`. Expected: under 8 ms per frame. Capture and inspect screenshots as in Task 9.
- [ ] **Step 6:** Commit `app: matrix view`.

### Task 11: App shell and milestone

**Files:** Create `qml/StatusBar.qml`, `data/hdspmixer-ng.desktop`; Modify `src/app/main.cpp`, `qml/Main.qml`, `README.md`; Test `tests/tst_app_launch.cpp`

- [ ] **Step 1: Write failing tests.** With no service running the app starts one and connects within 2 s. Closing the window leaves the service running. `--sim` uses a separate socket and config directory and never touches the real service. A warning from the service is visible in the status bar.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3: Implement.** Start order: connect; else `systemctl --user start hdspmixerd`; else launch `hdspmixerd` detached. Status bar: card, sample rate, connection, warnings, and "Read from card". For the stock mixer the text is: "The old hdspmixer is also running. Close it so the two don't overwrite each other." Window size, view and hidden rows are remembered.
- [ ] **Step 4:** Run the full suite and `bench_latency`. Expected: all PASS.
- [ ] **Step 5:** Commit `app: shell`. **Stop and show the user** `hdspmixer-ng --sim`. Apply their look-and-feel changes before Task 12.

### Task 12: First run on the real card (with the user)

Audio levels are at stake, so each step needs the user present and their yes.

- [ ] **Step 1:** Save the current gains: `build/probe > ~/hdspmixer-before.txt`. Ask the user to close the old mixer.
- [ ] **Step 2:** Start the service on the card, change nothing, and run the probe again. Expected: identical gains.
- [ ] **Step 3:** The user moves one fader of their choice. Expected: they hear it, and only that source's gains differ in the probe.
- [ ] **Step 4:** Close the app and reopen it: same mix. Restart the service: same mix, no audible change.
- [ ] **Step 5:** Record results in `README.md`, commit `docs: hardware check on HDSP 9652`, and write Plan 2.
