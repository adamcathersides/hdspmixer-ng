# Card page: design

Status: approved, 2026-12-28. Items marked **(call)** are design choices rather than
requirements; they are open to correction.

## Intent

Everything that `hdspconf` does for the card, in this mixer: the clock, its state, SPDIF,
and the analog levels of the 9632. Then nobody needs the other program.

## Goals

1. A page *Card* beside the settings, with every control that `hdspconf` has for the card.
2. The clock in the bar at the bottom, and a warning there if sync with an outside clock is lost.
3. What is changed here is set again when the service starts.

## Non-goals

- HDSPe cards. `hdspconf` has none of them, and their controls differ. Later.
- More than one card.
- Uploading firmware (`hdsploader`).

## Anti-goals

- Loud surprises, and interrupted audio without a question before.
- Overriding what another program has set, if it was never changed here.

## What there is

Names are those of ALSA's controls, which the driver `snd-hdsp` has.

| Part | Control | Cards |
|---|---|---|
| Clock source | `Sample Clock Source` | all |
| Preferred sync | `Preferred Sync Reference` | all |
| State of the inputs | `Word Clock`, `SPDIF`, `ADAT`, `ADAT Sync` ` Lock Status` | those it has |
| Present reference and rate | `AutoSync Reference`, `External Rate`, `System Clock Mode`, `System Sample Rate`, `SPDIF Sample Rate` | all |
| SPDIF input | `IEC958 Input Connector` | all |
| SPDIF output | `IEC958 Output also on ADAT1`, `Professional Bit`, `Emphasis Bit`, `Non-audio Bit` | all |
| Extension board | `Analog Extension Board` | 9652, 9632 |
| Levels | `AD Gain`, `DA Gain`, `Phones Gain`, `XLR Breakout Cable` | 9632 |

## Behaviour

- The service owns the card, so it reads and sets these, and tells every window.
- The card says which controls and which values it has. The page shows those and no others.
- Changes by `hdspconf` or `alsamixer` are shown as well. States without an event are read
  once a second, and only while a window wants them or the clock comes from outside. **(call)**
- A change of the clock source asks first. So does a higher output or phones level.
- If the card refuses a value, the page shows the present one and says so.
- Not in undo, snapshots, MIDI or OSC.
- The bar warns only if the clock comes from outside and its reference is not in sync. **(call)**
- The service keeps the values that were set here, by the card's identity, and sets them
  after it has opened the card and before it restores the mix. A value set elsewhere later
  stays until the next start. The page has *Forget*, which ends that for all. **(call)**
- An older service without this makes the page say that it needs a restart.

## Approaches

| Approach | Trade-off |
|---|---|
| **The service sets ALSA's controls by name (chosen)** | One owner of the card, works with the window closed, and is easy to simulate. The protocol grows. |
| The window opens the card itself | Less to write, but a second owner, and nothing is restored without a window. |
| A button that starts `hdspconf` | No work, but it is another program, and remembers nothing. |

## Tests

The simulated card has these controls, with faults: refused values, lost sync, a card that
goes away. The real card is only read, until Adam agrees to a change with the speakers off.

## Documentation

Part of the same pull request, so that nothing is promised before it is there:

- `README.md` says at the top that the card is set up in this program, and that `hdspconf` is
  no longer needed for the HDSP cards. It says as clearly that HDSPe cards are not included.
- The site gets a page on the card's settings, and *Coming from hdspmixer* says which function
  of `hdspconf` is where. *Clock status* leaves *Known limits*.
