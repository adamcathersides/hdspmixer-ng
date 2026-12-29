# View modes: design

Status: the five parts were approved on 2026-12-28. Items marked **(call)** are design
choices rather than requirements; they are open to correction.

## Intent

The window has one size of everything. Large screens, small windows and a look from across
the room need others. Presumed use: see all channels at once, and read them from a distance.

## Goals

1. **Size.** *Traditional* is the default and stays as it is, pixel for pixel. *Scaled*
   zooms all of the window so that all channels and rows are visible without scrolling.
2. **Fullscreen**, without a border, in any size and view.
3. **Hidden channels.** What is not used can be hidden, and what is left gets the room.
4. **Meter bridge.** A view with large meters and names only.
5. **Mini window.** The control room by itself.
6. **Manual zoom.**

## Non-goals

- Keeping the mini window above others: Wayland leaves that to the desktop.
- Different zooms for parts of the window.
- A vectorscope. It needs the audio itself, and so PipeWire, which is not to be a dependency.

## Anti-goals

- A level that changes because the view did. Drags end when the size changes. **(call)**
- A hidden channel that is heard, and nothing says so.

## Behaviour

**Size.** Settings get a part *View*: *Size: Traditional | Scaled | Zoom*, and a switch
*Fullscreen*. `Z` switches between Traditional and Scaled. Scaled stays within 50-300 %;
below that the window scrolls. The mixer's zoom is that of the matrix, too, which may
scroll. Menus, tips and text fields have the same zoom. Folding a row makes the rest larger.

**Zoom.** `Ctrl` `+` and `Ctrl` `-` go in steps of 10 %, within 50-300 %, and select *Zoom*.
From Scaled they begin at its present zoom. `Ctrl` `0` is Traditional. **(call)**

**Fullscreen.** `F11`. `Esc` leaves it if there is nothing else for it to close or cancel.
The window then has its former size, or is maximized again. Size and fullscreen are
remembered.

**Hidden channels.** The menu of a strip has *Hide*. It hides the pair, because strips are
laid out in pairs, and only in its row. **(call)** The matrix hides them as well. The title
of the row says how many are hidden; a click on that shows them, dimmed, until the next
click, and their menu has *Show*. If a hidden channel is soloed, the count has the solo's
colour. **(call)** If the selected output
is hidden, the mix from before is selected: a right-click selects an output, so its menu is
always that of the selected one. **(call)** Each row keeps at least
one pair. Hidden channels are kept in the window's file by the channel's own id, so that
they are right at every sample rate. The service knows nothing of it: MIDI, OSC, groups and
snapshots act on them as before.

**Meter bridge.** A third view, *Meters*, beside Mixer and Matrix, with the key `V`.
**(call)** The three rows, each with meters as tall as there is room, names, and marks for
over. Mute shows as in the mixer. Nothing in it changes a level. Hidden channels and folded
rows are those of the mixer.

**Mini window.** `N`, or a button in the head of the control room. **(call)** The same
window becomes as small as the control room: monitor buttons, Talk, the level of Main, and
snapshots. The same key or button leads back to the former size. Not in fullscreen: that
ends first. It is not remembered; the window starts in full. **(call)**

## Approaches

| Approach | Trade-off |
|---|---|
| **Draw all of the window through one zoom (chosen)** | One place, and Traditional is a zoom of 1. Menus and the meters' own drawing need care to stay sharp. |
| Multiply every size by a factor from the theme | Sharp by itself, but touches nearly every file, and each new size can forget it. |
| Qt's scale factor for the program | No work, but only changes at a restart. |

## Constraints

- Traditional is checked by comparing pictures with those of before.
- Strips have whole pixels today. At other zooms, lines and meters have to be sharp still.
- Qt 6.8 and later, on Wayland and X11.

## Order

Each is a pull request of its own: size, zoom and fullscreen; the card page, which has its
own design; hidden channels; meter bridge; mini window.
