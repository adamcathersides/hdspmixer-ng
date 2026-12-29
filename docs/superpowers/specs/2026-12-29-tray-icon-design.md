# System tray icon

Asked for in issue #33: reach the mixer quickly, bring its window back, open its settings.

## What it does

- Setting **System tray icon** (View). Off by default; then nothing changes.
- On: an icon in the tray. A click shows the window, or hides it if it is in front.
- Menu: Show / Hide mixer, Mini window, Settings, Quit.
- Closing the window hides it. Only Quit ends the program. The service is separate either way.
- Starting the program again brings the hidden window back instead of opening another.
- No tray on the desktop (GNOME without an extension): the switch is disabled and closing quits.
  If the tray goes away for good while the window is hidden, the window comes back.

Not part of it: starting hidden at login, mixer functions in the menu.

## Approaches

1. `Qt.labs.platform`: tried first. With KDE's platform plugin it makes a menu of Qt Widgets, and Qt then
   ends a program that is no `QApplication`.
2. `QSystemTrayIcon`: makes Qt Widgets a requirement and the program a `QApplication`.
3. **StatusNotifierItem and com.canonical.dbusmenu over D-Bus (chosen).** The most code, but the same on all
   desktops, and no new package.

## Parts

- `Tray` (C++): whether the desktop has a tray, kept up to date; the icon and its menu.
- `Background` (C++): while on, the program does not end with its window, and another start of it
  is passed on to this one through a socket, with the desktop's activation token.
- `Main.qml`: `inTray`, `sleep()`, `wake()`, `quit()`, and the entries of the menu.
