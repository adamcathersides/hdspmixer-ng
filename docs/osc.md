---
layout: default
title: OSC
description: Remote control from a phone or tablet
---

# OSC

For apps on a phone or tablet, such as TouchOSC and Open Stage Control. OSC is off until
you switch it on in the settings and choose a network. The service listens on that network
only, at port 8000 unless you change it.

**OSC has no password.** Only devices that you allow can change something, but another
device can pretend to be one of them. Use it on a network that you trust.

Move something in the app, and its device asks for access in the settings. Enter the port
that the app receives on, often 9000, and its faders follow the mixer.

| Address | Value |
|---|---|
| `/input/<n>/send/<pair>/level`, `/playback/...` | 0 to 1; 0.785 is 0 dB, 1 is +6 dB |
| `/input/<n>/send/<pair>/pan`, `/playback/...` | 0 left, 0.5 centre, 1 right |
| `/input/<n>/mute`, `solo` or `link`, `/playback/...` | 0 or 1 |
| `/output/<n>/level` | 0 to 1; 1 is 0 dB |
| `/output/<n>/link` | 0 or 1 |
| `/master/mute`, `solo`, `dim`, `mono` or `speakerB` | 0 or 1 |
| `/master/dimLevel`, `/talkback/level` | 0 to 1; 1 is 0 dB |
| `/talkback/on` | 0 or 1 |
| `/group/mute/<n>` | 0 or 1; 1 mutes the group |
| `/group/fader/<n>`, `/group/solo/<n>` | 0 or 1; 1 is linked |

Add `/db` to a level's address to give it in dB; -144 is off. For `<pair>`, `main` and
`phones1` to `phones4` work as well as the number. An address without a value asks for the
present one. `/subscribe`, with an address or `/` for all, sends changes to the app until
it is silent for 30 seconds; `/ping` keeps it alive.

Talkback over OSC ends if the app sends nothing for 5 seconds.
